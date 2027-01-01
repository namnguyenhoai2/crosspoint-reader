import assert from 'node:assert/strict';
import * as fs from 'node:fs/promises';
import { tmpdir } from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { appendChapter, parseCsv, planImport, readIndex } from './format.js';
import { editorServer } from './server.js';

test('CSV preserves multiline content and updates only the selected card', async () => {
  const sample = await fs.readFile(new URL('../../examples/flashcards/chapters/main.md', import.meta.url), 'utf8');
  const text = sample.replace(/\r?\n/g, '\r\n');
  const { rows } = parseCsv('\uFEFFid,front,back\r\n101,"A, B","Quả táo\r\n""Apple"""\r\nnew,New,Mới', ',');
  assert.deepEqual(rows.map(({ line }) => line), [2, 4]);
  const mapping = { id: 0, front: 1, back: 2 };
  const unchanged = planImport(text, rows.slice(0, 1), mapping, false);
  assert.equal(unchanged.text, text);
  const plan = planImport(text, rows, mapping, true);
  assert.deepEqual(plan.changes.map(({ action }) => action), ['Update', 'Add']);
  assert.match(plan.text, /<cp-card id="101" ipa="[^"]+">\r\n/);
  assert.match(plan.text, /Quả táo\r\n"Apple"/);
  const rest = text.slice(text.indexOf('<cp-card id="102"'));
  assert.ok(plan.text.includes(rest));
});

test('opens a sample book, checks images, saves files, and creates books and decks', async (t) => {
  const root = await fs.mkdtemp(path.join(tmpdir(), 'study-editor-'));
  const server = editorServer(root);
  t.after(async () => {
    await new Promise((resolve) => server.close(resolve));
    await fs.rm(root, { recursive: true, force: true });
  });
  const examples = new URL('../../examples/', import.meta.url);
  await fs.cp(new URL('interactive-book/', examples), path.join(root, 'sample'), { recursive: true });
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const base = `http://127.0.0.1:${server.address().port}`;
  const call = (route, method = 'GET', data) => fetch(base + route, {
    method,
    headers: { Origin: base, 'Content-Type': 'application/json' },
    body: data ? JSON.stringify(data) : undefined,
  });
  assert.deepEqual((await (await call('/api/library')).json()).books, ['sample']);
  const indexRoute = '/api/file?book=sample&path=index.md';
  const { text: index } = await (await call(indexRoute)).json();
  const chapter = readIndex(index).chapters[0];
  const cardsRoute = '/api/file?' + new URLSearchParams({ book: 'sample', path: chapter.flashcards });
  const { text: original } = await (await call(cardsRoute)).json();
  assert.equal((await call('/api/images', 'POST', {
    book: 'sample', images: [{ image: 'images/shared/apple.jpg', line: 2 }],
  })).status, 200);
  assert.equal((await call('/api/images', 'POST', {
    book: 'sample', images: [{ image: 'missing.jpg', line: 3 }],
  })).status, 400);
  const image = await call('/api/image?book=sample&path=images/shared/apple.jpg');
  assert.equal(image.status, 200);
  assert.equal(image.headers.get('content-type'), 'image/jpeg');
  assert.deepEqual(Buffer.from(await image.arrayBuffer()),
    await fs.readFile(path.join(root, 'sample', 'images/shared/apple.jpg')));
  assert.equal((await call('/api/image?book=sample&path=missing.jpg')).status, 404);
  assert.equal((await call('/api/image?book=sample&path=../outside.jpg')).status, 400);
  const { text } = planImport(original, [{ line: 2, values: ['new', 'New', 'Mới'] }],
    { id: 0, front: 1, back: 2 }, false);
  assert.equal((await call(cardsRoute, 'PUT', { original, text })).status, 200);
  assert.equal(await fs.readFile(path.join(root, 'sample', chapter.flashcards), 'utf8'), text);
  assert.equal((await call(cardsRoute, 'PUT', { original, text })).status, 409);
  assert.equal((await call(indexRoute, 'PUT', { original: index, text: appendChapter(index, 'more', 'Mở rộng') })).status, 200);
  const newPage = '/api/file?book=sample&path=chapters/more/read.md';
  assert.equal((await call(newPage, 'PUT', { original: null, text: '# Mở rộng\n' })).status, 200);
  assert.equal((await call('/api/file?book=sample&path=../index.md')).status, 400);
  for (const deck of [true, false]) {
    const id = deck ? 'new-deck' : 'new-book';
    assert.equal((await call('/api/books', 'POST', { id, title: 'Tiếng Việt', deck })).status, 201);
    const read = readIndex(await fs.readFile(path.join(root, id, 'index.md'), 'utf8'));
    assert.equal(read.deck, deck);
    assert.equal(read.title, 'Tiếng Việt');
  }
});

test('starts without a selected library', async (t) => {
  const server = editorServer();
  t.after(() => new Promise((resolve) => server.close(resolve)));
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const base = `http://127.0.0.1:${server.address().port}`;
  assert.deepEqual(await (await fetch(base + '/api/library')).json(), { root: null, books: [] });
  const html = await (await fetch(base)).text();
  assert.match(html, /id="browse"/);
  const response = await fetch(base + '/api/books', {
    method: 'POST',
    headers: { Origin: base, 'Content-Type': 'application/json' },
    body: JSON.stringify({ id: 'test', title: 'Test', deck: false }),
  });
  assert.equal(response.status, 400);
});
