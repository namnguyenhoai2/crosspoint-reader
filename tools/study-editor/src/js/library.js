import { newIndex, readIndex } from './format.js';

const maxBytes = 16 * 1024 * 1024;

function pathParts(relative) {
  const parts = relative.split('/');
  if (parts.some((part) => !part || /[<>:"\\|?*\u0000-\u001f]|[. ]$/.test(part) ||
      /^(?:con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³])(?:\.|$)/i.test(part))) {
    throw new Error('Invalid library path.');
  }
  return parts;
}

async function optionalHandle(operation) {
  try {
    return await operation();
  } catch (error) {
    if (error.name !== 'NotFoundError') throw error;
    return null;
  }
}

export class Library {
  constructor({ directory, files = [], singleBook = false } = {}) {
    this.directory = directory;
    this.singleBook = singleBook;
    this.name = directory?.name ?? (files[0]?.webkitRelativePath.split('/')[0] || 'Temporary library');
    this.files = new Map(files.map((file) => [file.webkitRelativePath.split('/').slice(1).join('/'), file]));
  }

  async books() {
    if (this.singleBook) return await this.file(`${this.name}/index.md`) ? [this.name] : [];
    const names = [];
    if (this.directory) {
      for await (const [name, handle] of this.directory.entries()) {
        if (handle.kind === 'directory' && await optionalHandle(() => handle.getFileHandle('index.md'))) names.push(name);
      }
    } else {
      for (const path of this.files.keys()) {
        const [name, file, rest] = path.split('/');
        if (file === 'index.md' && rest === undefined) names.push(name);
      }
    }
    return names.sort();
  }

  async fileHandle(path, create = false) {
    const parts = pathParts(path);
    const file = parts.pop();
    let directory = this.singleBook ? await this.bookDirectory(parts.shift()) : this.directory;
    for (const part of parts) directory = await directory.getDirectoryHandle(part, { create });
    return directory.getFileHandle(file, { create });
  }

  async bookDirectory(name, options) {
    if (this.singleBook) {
      if (name !== this.name) throw new DOMException('Book folder not found.', 'NotFoundError');
      return this.directory;
    }
    return this.directory.getDirectoryHandle(name, options);
  }

  async file(path) {
    pathParts(path);
    if (!this.directory) return this.files.get(path) ?? null;
    return optionalHandle(async () => (await this.fileHandle(path)).getFile());
  }

  async read(path) {
    const file = await this.file(path);
    if (!file) return null;
    if (file.size > maxBytes) throw new Error('The file exceeds 16 MB.');
    return new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(await file.arrayBuffer());
  }

  async write(path, data) {
    pathParts(path);
    if (!this.directory) {
      this.files.set(path, data instanceof Blob ? data : new Blob([data], { type: 'text/markdown' }));
      return;
    }
    const handle = await this.fileHandle(path, true);
    const writable = await handle.createWritable();
    try {
      await writable.write(data);
      await writable.close();
    } catch (error) {
      await writable.abort().catch(() => {});
      throw error;
    }
  }

  async save(book, path, text, original) {
    if (path === 'index.md') readIndex(text);
    if (await this.read(`${book}/${path}`) !== original) {
      throw new Error('This file changed on disk. Reopen it before saving.');
    }
    if (text !== original) await this.write(`${book}/${path}`, text);
  }

  async bookImages(book) {
    if (!this.directory) {
      const prefix = `${book}/`;
      return [...this.files.keys()].filter((path) => path.startsWith(`${prefix}images/`) && /\.jpe?g$/i.test(path))
        .map((path) => path.slice(prefix.length)).sort();
    }
    const root = await this.bookDirectory(book);
    const images = await optionalHandle(() => root.getDirectoryHandle('images'));
    const paths = [];
    async function collect(directory, parent) {
      for await (const [name, handle] of directory.entries()) {
        const path = `${parent}/${name}`;
        if (handle.kind === 'directory') await collect(handle, path);
        else if (/\.jpe?g$/i.test(name)) paths.push(path);
      }
    }
    if (images) await collect(images, 'images');
    return paths.sort();
  }

  async bookImageNumber(book, images) {
    const saved = Number(await this.read(`${book}/images/.image-sequence`));
    let number = Number.isSafeInteger(saved) && saved > 0 ? saved : 0;
    for await (const [name] of images.entries()) {
      const match = /^(\d+)\.jpe?g$/i.exec(name);
      if (match && Number.isSafeInteger(Number(match[1]))) number = Math.max(number, Number(match[1]));
    }
    return number;
  }

  async addBookImage(book, jpeg) {
    const root = await this.bookDirectory(book);
    const images = await root.getDirectoryHandle('images', { create: true });
    const number = await this.bookImageNumber(book, images);
    if (number >= Number.MAX_SAFE_INTEGER) throw new Error('No image numbers are available.');
    const filename = `${String(number + 1).padStart(4, '0')}.jpg`;
    await this.write(`${book}/images/${filename}`, jpeg);
  }

  async deleteBookImage(book, path) {
    const parts = pathParts(path);
    if (parts.shift() !== 'images' || !/\.jpe?g$/i.test(parts.at(-1) ?? '')) {
      throw new Error('Invalid book image path.');
    }
    const root = await this.bookDirectory(book);
    const images = await root.getDirectoryHandle('images');
    const filename = parts.pop();
    let directory = images;
    for (const part of parts) directory = await directory.getDirectoryHandle(part);
    if (directory === images && /^\d+\.jpe?g$/i.test(filename)) {
      const number = await this.bookImageNumber(book, images);
      await this.write(`${book}/images/.image-sequence`, String(number));
    }
    await directory.removeEntry(filename);
  }

  async create(id, title, kind) {
    const index = newIndex(id, title.trim(), kind);
    const { kind: bookKind, chapters: [chapter] } = readIndex(index);
    const exists = this.directory
      ? await optionalHandle(() => this.directory.getDirectoryHandle(id))
      : [...this.files.keys()].some((path) => path.startsWith(`${id}/`));
    if (exists) throw new Error('This folder already exists.');
    if (chapter.src) await this.write(`${id}/${chapter.src}`, bookKind === 'interactive' ? '# Chapter 1\n' : '');
    if (chapter.flashcards) await this.write(`${id}/${chapter.flashcards}`, '');
    if (chapter.quiz) await this.write(`${id}/${chapter.quiz}`, '');
    await this.write(`${id}/index.md`, index);
  }

  async image(book, path) {
    if (!/\.jpe?g$/i.test(path)) return null;
    const file = await this.file(`${book}/${path}`);
    return file && file.size <= maxBytes ? file.slice(0, file.size, 'image/jpeg') : null;
  }
}
