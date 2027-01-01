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
  constructor({ directory, files = [] } = {}) {
    this.directory = directory;
    this.name = directory?.name ?? (files[0]?.webkitRelativePath.split('/')[0] || 'Temporary library');
    this.files = new Map(files.map((file) => [file.webkitRelativePath.split('/').slice(1).join('/'), file]));
  }

  async books() {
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
    let directory = this.directory;
    for (const part of parts) directory = await directory.getDirectoryHandle(part, { create });
    return directory.getFileHandle(file, { create });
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

  async write(path, text) {
    pathParts(path);
    if (!this.directory) {
      this.files.set(path, new Blob([text], { type: 'text/markdown' }));
      return;
    }
    const handle = await this.fileHandle(path, true);
    const writable = await handle.createWritable();
    try {
      await writable.write(text);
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

  async create(id, title, deck) {
    const index = newIndex(id, title.trim(), deck);
    const exists = this.directory
      ? await optionalHandle(() => this.directory.getDirectoryHandle(id))
      : [...this.files.keys()].some((path) => path.startsWith(`${id}/`));
    if (exists) throw new Error('This folder already exists.');
    await this.write(`${id}/chapters/main.md`, deck ? '' : '# Chapter 1\n');
    if (!deck) await this.write(`${id}/chapters/flashcards.md`, '');
    await this.write(`${id}/index.md`, index);
  }

  async image(book, path) {
    if (!/\.jpe?g$/i.test(path)) return null;
    const file = await this.file(`${book}/${path}`);
    return file && file.size <= maxBytes ? file.slice(0, file.size, 'image/jpeg') : null;
  }
}
