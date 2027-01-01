import { randomUUID } from 'node:crypto';
import { execFile } from 'node:child_process';
import * as fs from 'node:fs';
import { createServer } from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { newIndex, readIndex } from './format.js';

const directory = path.dirname(fileURLToPath(import.meta.url));
const maxBytes = 16 * 1024 * 1024;
const runFile = promisify(execFile);
const staticFiles = new Map([
  ['/', ['index.html', 'text/html']],
  ['/style.css', ['style.css', 'text/css']],
  ['/app.js', ['app.js', 'text/javascript']],
  ['/format.js', ['format.js', 'text/javascript']],
]);

function safePath(root, relative) {
  if (typeof relative !== 'string') throw new Error('A path is required.');
  for (const part of relative.split('/')) {
    if (!part || /[<>:"\\|?*\u0000-\u001f]|[. ]$/.test(part) ||
        /^(?:con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])(?:\.|$)/i.test(part)) {
      throw new Error('Invalid path.');
    }
    root = path.join(root, part);
    if (fs.lstatSync(root, { throwIfNoEntry: false })?.isSymbolicLink()) {
      throw new Error('The folder or file is a symbolic link.');
    }
  }
  return root;
}

function fileText(file) {
  const stat = fs.statSync(file, { throwIfNoEntry: false });
  if (!stat) return null;
  if (!stat.isFile() || stat.size > maxBytes) throw new Error('The file is invalid or exceeds 16 MB.');
  return new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(fs.readFileSync(file));
}

async function jsonBody(request) {
  if (request.headers['content-type'] !== 'application/json') throw new Error('The request must use JSON.');
  const chunks = [];
  let bytes = 0;
  for await (const chunk of request) {
    bytes += chunk.length;
    if (bytes > maxBytes) throw new Error('The request exceeds 16 MB.');
    chunks.push(chunk);
  }
  return JSON.parse(Buffer.concat(chunks));
}

function writeFile(file, text) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const temporary = path.join(path.dirname(file), `.study-${randomUUID()}.tmp`);
  fs.writeFileSync(temporary, text, { flag: 'wx' });
  try {
    fs.renameSync(temporary, file);
  } finally {
    fs.rmSync(temporary, { force: true });
  }
}

function libraryPath(library) {
  const root = fs.realpathSync(library);
  if (!fs.statSync(root).isDirectory()) throw new Error('Choose a library folder.');
  return root;
}

async function browseLibrary() {
  const script = fs.readFileSync(path.join(directory, 'choose-library.ps1'), 'utf8');
  const { stdout } = await runFile('powershell.exe', ['-NoProfile', '-NonInteractive', '-STA', '-Command', script],
    { windowsHide: true, encoding: 'utf8' });
  return stdout || null;
}

export function editorServer(library) {
  let root = library ? libraryPath(library) : null;
  let picking = false;
  return createServer(async (request, response) => {
    const host = `127.0.0.1:${response.socket.localPort}`;
    const send = (value, status = 200) => {
      response.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' });
      response.end(JSON.stringify(value));
    };
    if (request.headers.host !== host || (request.method !== 'GET' && request.headers.origin !== `http://${host}`)) {
      return send({ error: 'Only requests from the local editor are accepted.' }, 403);
    }
    try {
      const url = new URL(request.url, `http://${host}`);
      const route = `${request.method} ${url.pathname}`;
      const asset = request.method === 'GET' && staticFiles.get(url.pathname);
      if (asset) {
        response.writeHead(200, {
          'Content-Type': `${asset[1]}; charset=utf-8`,
          'Content-Security-Policy': "default-src 'self'; frame-ancestors 'none'; object-src 'none'",
          'X-Content-Type-Options': 'nosniff',
        });
        return response.end(fs.readFileSync(path.join(directory, asset[0])));
      }
      if (route === 'GET /api/library') {
        if (!root) return send({ root: null, books: [] });
        const books = fs.readdirSync(root, { withFileTypes: true })
          .filter((entry) => entry.isDirectory() && !entry.isSymbolicLink())
          .filter(({ name }) => {
            const index = fs.lstatSync(path.join(root, name, 'index.md'), { throwIfNoEntry: false });
            return index?.isFile();
          }).map(({ name }) => name).sort();
        return send({ root, books });
      }
      if (route === 'POST /api/library/browse') {
        if (process.platform !== 'win32') throw new Error('The folder picker is available on Windows. Pass the library path on the command line on other systems.');
        if (picking) return send({ error: 'The folder picker is already open.' }, 409);
        picking = true;
        try {
          const selected = await browseLibrary();
          if (selected) root = libraryPath(selected);
          return send({ selected: Boolean(selected) });
        } finally {
          picking = false;
        }
      }
      if (!root) throw new Error('Choose a library folder first.');
      if (route === 'POST /api/books') {
        const { id, title, deck } = await jsonBody(request);
        if (typeof id !== 'string' || typeof title !== 'string' || typeof deck !== 'boolean') {
          throw new Error('A book ID, title, and type are required.');
        }
        const index = newIndex(id, title.trim(), deck);
        const book = safePath(root, id);
        if (fs.existsSync(book)) throw new Error('This folder already exists.');
        const staging = fs.mkdtempSync(path.join(root, '.study-'));
        try {
          writeFile(path.join(staging, 'chapters', 'main.md'), deck ? '' : '# Chapter 1\n');
          if (!deck) writeFile(path.join(staging, 'chapters', 'flashcards.md'), '');
          writeFile(path.join(staging, 'index.md'), index);
          fs.renameSync(staging, book);
        } finally {
          fs.rmSync(staging, { recursive: true, force: true });
        }
        return send({ book: id }, 201);
      }
      if (route === 'GET /api/image') {
        const book = url.searchParams.get('book');
        const relative = url.searchParams.get('path');
        if (!book || book.includes('/') || !/\.jpe?g$/i.test(relative ?? '')) {
          throw new Error('Choose a book and a JPEG image.');
        }
        const bookPath = safePath(root, book);
        if (fileText(safePath(bookPath, 'index.md')) === null) return send({ error: 'Book not found.' }, 404);
        const file = safePath(bookPath, relative);
        const stat = fs.statSync(file, { throwIfNoEntry: false });
        if (!stat?.isFile() || stat.size > maxBytes) return send({ error: 'Image unavailable.' }, 404);
        const bytes = fs.readFileSync(file);
        response.writeHead(200, { 'Content-Type': 'image/jpeg', 'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'no-cache' });
        return response.end(bytes);
      }
      if (route === 'POST /api/images') {
        const { book, images } = await jsonBody(request);
        if (!book || book.includes('/') || !Array.isArray(images)) throw new Error('A book and an image list are required.');
        const bookPath = safePath(root, book);
        if (fileText(safePath(bookPath, 'index.md')) === null) throw new Error('Book not found.');
        for (const { image, line } of images) {
          if (!/\.jpe?g$/i.test(image) || /[()\r\n]/.test(image) ||
              !fs.statSync(safePath(bookPath, image), { throwIfNoEntry: false })?.isFile()) {
            throw new Error(`CSV line ${line}: valid JPEG image not found (${image}).`);
          }
        }
        return send({});
      }
      if (route === 'GET /api/file' || route === 'PUT /api/file') {
        const book = url.searchParams.get('book');
        const relative = url.searchParams.get('path');
        if (!book || book.includes('/') || !/\.md$/i.test(relative ?? '')) {
          throw new Error('Choose a book and a valid Markdown file.');
        }
        const change = request.method === 'PUT' ? await jsonBody(request) : null;
        const bookPath = safePath(root, book);
        const index = fileText(safePath(bookPath, 'index.md'));
        if (index === null) throw new Error('The index.md file for this book is missing.');
        const file = safePath(bookPath, relative);
        if (relative !== 'index.md' &&
            !readIndex(index).chapters.some(({ src, flashcards, quiz }) => [src, flashcards, quiz].includes(relative))) {
          throw new Error('This file is not listed in index.md.');
        }
        const current = fileText(file);
        if (!change) return send({ text: current });
        if (typeof change.text !== 'string') throw new Error('File content is required.');
        if (change.original !== current) return send({ error: 'This file changed on disk. Reopen it before saving.' }, 409);
        if (relative === 'index.md') readIndex(change.text);
        if (current !== change.text) writeFile(file, change.text);
        return send({ text: change.text });
      }
      return send({ error: 'Not found.' }, 404);
    } catch (error) {
      return send({ error: error.message }, 400);
    }
  });
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const [, , library, port = '4173'] = process.argv;
  if (!/^\d+$/.test(port) || Number(port) > 65535) {
    console.error('Usage: npm start -- ["library path"] [port]');
    process.exitCode = 1;
  } else {
    try {
      const server = editorServer(library);
      server.on('error', (error) => {
        console.error(error.message);
        process.exitCode = 1;
      });
      server.listen(Number(port), '127.0.0.1', () => console.log(`Study Editor · http://127.0.0.1:${server.address().port}`));
    } catch (error) {
      console.error(error.message);
      process.exitCode = 1;
    }
  }
}
