import assert from 'node:assert/strict';
import * as fs from 'node:fs/promises';
import test from 'node:test';
import { appendChapter, appendStudyItem, chapterContentPath, editIndexChapter, editIndexTitle, findCards, findStudyItems, newIndex, parseCsv, planImport, readIndex, readIndexKind, readQuiz, removeIndexChapter, removeStudyItem, suggestBookId, suggestChapterId } from './src/js/format.js';
import { cardFields, replaceCard } from './src/js/card-editor.js';
import { quizFields, quizPreviewText, replaceQuiz } from './src/js/quiz-editor.js';
import { Library } from './src/js/library.js';
import { formatMarkdownSelection } from './src/js/markdown-edit.js';
import { markdownHighlightTokens } from './src/js/markdown-highlight.js';
import { readingBlocks, readingInlineTokens } from './src/js/reading-markdown.js';

test('reading toolbar wraps or unwraps inline selections and positions the caret for new text', () => {
  assert.deepEqual(formatMarkdownSelection('Apple and pear', 0, 5, 'bold'), {
    start: 0, end: 5, text: '**Apple**', selectionStart: 2, selectionEnd: 7,
  });
  assert.deepEqual(formatMarkdownSelection('**Apple**', 2, 7, 'bold'), {
    start: 0, end: 9, text: 'Apple', selectionStart: 0, selectionEnd: 5,
  });
  assert.deepEqual(formatMarkdownSelection('**Apple**', 0, 9, 'bold'), {
    start: 0, end: 9, text: 'Apple', selectionStart: 0, selectionEnd: 5,
  });
  assert.deepEqual(formatMarkdownSelection('Apple', 5, 5, 'bold'), {
    start: 5, end: 5, text: '****', selectionStart: 7, selectionEnd: 7,
  });
  assert.equal(formatMarkdownSelection('A\n\nB', 0, 4, 'italic').text, '*A*\n\n*B*');
  assert.equal(formatMarkdownSelection('`code`', 1, 5, 'code').text, 'code');
  assert.equal(formatMarkdownSelection('a`b', 0, 3, 'code').text, '``a`b``');
});

test('reading toolbar edits only the selected lines and keeps list indentation', () => {
  const source = 'Intro\n  Apple\n  Pear\nOutro';
  const start = source.indexOf('Apple');
  const end = source.indexOf('Outro');
  const numbered = formatMarkdownSelection(source, start, end, 'ordered');
  assert.equal(source.slice(0, numbered.start) + numbered.text + source.slice(numbered.end),
    'Intro\n  1. Apple\n  2. Pear\nOutro');
  assert.equal(formatMarkdownSelection(numbered.text, 0, numbered.text.length, 'ordered').text, '  Apple\n  Pear');
  assert.equal(formatMarkdownSelection('# Main', 4, 4, 'heading-2').text, '## Main');
  assert.equal(formatMarkdownSelection('## Main', 5, 5, 'heading-6').text, '###### Main');
  assert.equal(formatMarkdownSelection('###### Main', 9, 9, 'heading-6').text, 'Main');
  assert.equal(formatMarkdownSelection('Apple', 0, 0, 'bullet').selectionStart, 2);
  assert.equal(formatMarkdownSelection('Apple\nPear', 0, 10, 'quote').text, '> Apple\n> Pear');
});

test('reading Markdown keeps source line mapping and only interprets comments and tags outside code', () => {
  const source = [
    '<cp-section id="sample">',
    '# Heading',
    '+ Apple',
    '    1) Pear',
    '> Quote',
    '- - -',
    'Before <!-- hidden --> after',
    '```html',
    '<!-- literal -->',
    '<cp-pagebreak />',
    '``',
    '````',
    '    <u>indented code</u>',
    '<cp-pagebreak />',
    '<cp-card id="hidden">',
    'Card content',
    '</cp-card>',
    '</cp-section>',
    'Read `<!-- inline -->`.',
  ].join('\r\n');
  assert.deepEqual(readingBlocks(source), [
    { type: 'heading', line: 1, text: 'Heading' },
    { type: 'list', line: 2, text: 'Apple', marker: '•', depth: 0 },
    { type: 'list', line: 3, text: 'Pear', marker: '1)', depth: 2 },
    { type: 'quote', line: 4, text: 'Quote', depth: 1 },
    { type: 'rule', line: 5 },
    { type: 'text', line: 6, text: 'Before  after' },
    { type: 'code', line: 8, text: '<!-- literal -->' },
    { type: 'code', line: 9, text: '<cp-pagebreak />' },
    { type: 'code', line: 10, text: '``' },
    { type: 'code', line: 12, text: '<u>indented code</u>' },
    { type: 'break', line: 13 },
    { type: 'text', line: 18, text: 'Read `<!-- inline -->`.' },
  ]);
});

test('reading inline styles and raw highlighting distinguish literal markup', () => {
  assert.deepEqual(readingInlineTokens('**Bold `**literal**` and <u>underline</u>** ~~strike~~ \\*plain\\* snake_case_name'), [
    { type: 'strong', text: 'Bold `**literal**` and <u>underline</u>' },
    { text: ' ' },
    { type: 's', text: 'strike' },
    { text: ' ' },
    { text: '*' },
    { text: 'plain' },
    { text: '*' },
    { text: ' snake_case_name' },
  ]);
  assert.deepEqual(readingInlineTokens('<u>underline</u> `<!-- literal -->`'), [
    { type: 'u', text: 'underline' },
    { text: ' ' },
    { type: 'code', text: '<!-- literal -->' },
  ]);
  const source = 'snake_case_name\n~~strike~~ <u>underline</u>\n---\n    indented\n```md\ncode\n````\n# Heading';
  const tokens = markdownHighlightTokens(source);
  assert.equal(tokens.map(({ text }) => text).join(''), source);
  assert.deepEqual(tokens.filter(({ type }) => type && type !== 'syntax').map(({ type }) => type),
    ['emphasis', 'emphasis', 'rule', 'code', 'code', 'heading']);
});

test('Markdown highlighting preserves source and distinguishes CrossStudy tags from code', () => {
  const source = [
    '<!-- crossstudy-book version=1 id=shapes kind=interactive -->',
    '# English Shapes',
    '<cp-chapter id="basic" title="Basic > Shapes" src="chapters/read.md" />',
    '- **Circle** and `square`',
    '![Circle](images/circle.jpg)',
    '[Chapter](chapters/read.md)',
    '```md',
    '<cp-chapter id="example" />',
    '```',
    '<!-- A comment',
    '# still a comment -->',
    '<img src=x onerror=alert(1)>',
    '',
  ].join('\n');
  const tokens = markdownHighlightTokens(source);
  assert.equal(tokens.map(({ text }) => text).join(''), source);
  for (const [type, text] of [
    ['header', '<!-- crossstudy-book '],
    ['heading', '# English Shapes'],
    ['tag', '<cp-chapter '],
    ['attribute', 'src='],
    ['value', '"chapters/read.md"'],
    ['list', '-'],
    ['syntax', '**'],
    ['emphasis', 'Circle'],
    ['image', '![Circle](images/circle.jpg)'],
    ['syntax', '['],
    ['link', 'Chapter'],
    ['value', 'chapters/read.md'],
  ]) assert.ok(tokens.some((token) => token.type === type && token.text === text), `Missing ${type} token`);
  assert.ok(tokens.some(({ type, text }) => type === 'code' && text.includes('id="example"')));
  assert.ok(tokens.some(({ type, text }) => type === 'comment' && text.includes('# still a comment')));
  assert.ok(tokens.some(({ type, text }) => !type && text.includes('<img src=x onerror=alert(1)>')));
});

test('book kinds are explicit for new books and default to interactive for legacy indexes', () => {
  const interactive = newIndex('sample', 'Sample', 'interactive');
  assert.match(interactive, /^<!-- crossstudy-book version=1 id=sample kind=interactive -->/);
  const legacy = interactive.replace(' kind=interactive', '');
  assert.deepEqual(readIndex(legacy), readIndex(interactive));
  assert.equal(readIndexKind(legacy), 'interactive');
  const oldHeader = interactive.replace('crossstudy-book', 'crosspoint-book');
  assert.equal(readIndexKind(oldHeader), undefined);
  assert.throws(() => readIndex(oldHeader), /invalid CrossStudy header/);
  assert.equal(readIndexKind(newIndex('cards', 'Cards', 'flashcards')), 'flashcards');
  for (const invalid of ['', 'quzi']) {
    const index = interactive.replace('kind=interactive', `kind=${invalid}`);
    assert.equal(readIndexKind(index), undefined);
    assert.throws(() => readIndex(index), /invalid CrossStudy header/);
  }

  const quiz = '<!-- crossstudy-book version=1 id=quiz kind=quiz -->\n' +
    '<cp-chapter id="main" title="Main" quiz="quiz.md" />\n';
  assert.equal(readIndex(quiz).kind, 'quiz');
  assert.throws(() => readIndex(quiz.replace('quiz="quiz.md"', 'src="read.md"')), /invalid chapter/);
  assert.throws(() => readIndex(quiz.replace('quiz="quiz.md"', 'quiz="quiz.md" flashcards="cards.md"')),
    /invalid chapter/);
});

test('individually added folders with the same name read and write their own books', async () => {
  function folder(name, files = {}, subfolders = {}) {
    const missing = () => new DOMException('Missing file or folder.', 'NotFoundError');
    return {
      name,
      async getDirectoryHandle(child) {
        if (!Object.hasOwn(subfolders, child)) throw missing();
        return subfolders[child];
      },
      async getFileHandle(file) {
        if (!Object.hasOwn(files, file)) throw missing();
        return {
          async getFile() { return new Blob([files[file]]); },
          async createWritable() {
            let value;
            return {
              async write(data) { value = data; },
              async close() { files[file] = value; },
            };
          },
        };
      },
    };
  }
  const createBook = (title) => new Library({
    singleBook: true,
    directory: folder('shapes', { 'index.md': newIndex('shapes', title, 'flashcards') }, {
      chapters: folder('chapters', { 'main.md': title }),
    }),
  });
  const first = createBook('First');
  const second = createBook('Second');
  assert.deepEqual(await first.books(), ['shapes']);
  assert.equal(readIndex(await second.read('shapes/index.md')).title, 'Second');
  await first.save('shapes', 'chapters/main.md', 'Updated', 'First');
  assert.equal(await first.read('shapes/chapters/main.md'), 'Updated');
  assert.equal(await second.read('shapes/chapters/main.md'), 'Second');
  assert.equal(await first.read('other/index.md'), null);
  assert.deepEqual(await new Library({ directory: folder('empty'), singleBook: true }).books(), []);
});

test('static library opens selected files and creates and edits a deck without an API', async () => {
  const image = new File([new Uint8Array([255, 216, 255])], 'apple.jpg');
  Object.defineProperty(image, 'webkitRelativePath', { value: 'Study/sample/images/apple.jpg' });
  const library = new Library({ files: [image] });
  assert.equal(library.name, 'Study');
  assert.equal((await library.image('sample', 'images/apple.jpg')).type, 'image/jpeg');
  assert.equal(await library.image('sample', 'missing.jpg'), null);
  await assert.rejects(library.image('sample', '../outside.jpg'), /Invalid library path/);
  await library.create('deck', 'New deck', 'flashcards');
  assert.deepEqual(await library.books(), ['deck']);
  assert.equal(readIndex(await library.read('deck/index.md')).deck, true);
  const chapter = 'chapters/main.md';
  await library.save('deck', chapter, 'New card content', '');
  assert.equal(await library.read(`deck/${chapter}`), 'New card content');
  await assert.rejects(library.save('deck', chapter, 'Overwrite', ''), /changed on disk/);
  await assert.rejects(library.create('deck', 'Duplicate', 'flashcards'), /already exists/);
});

test('creating a standalone quiz writes a quiz-only chapter and an empty question file', async () => {
  const library = new Library();
  const title = 'Đố vui trái cây';
  const id = suggestBookId(title);
  assert.equal(id, 'do-vui-trai-cay');
  await library.create(id, title, 'quiz');
  const index = readIndex(await library.read(`${id}/index.md`));
  assert.equal(index.kind, 'quiz');
  assert.deepEqual(index.chapters, [{ id: 'main', title, quiz: 'chapters/quiz.md' }]);
  assert.equal(await library.read(`${id}/chapters/quiz.md`), '');
  assert.equal(await library.read(`${id}/chapters/main.md`), null);
});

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

test('opens a sample book and adds a chapter in the static library', async () => {
  const sample = new URL('../../examples/interactive-book/', import.meta.url);
  const selected = async (relative) => {
    const file = new File([await fs.readFile(new URL(relative, sample))], relative.split('/').at(-1));
    Object.defineProperty(file, 'webkitRelativePath', { value: `Study/sample/${relative}` });
    return file;
  };
  const library = new Library({ files: await Promise.all([
    selected('index.md'), selected('images/shared/apple.jpg'),
  ]) });
  assert.deepEqual(await library.books(), ['sample']);
  const index = await library.read('sample/index.md');
  await library.save('sample', 'index.md', appendChapter(index, 'extra', 'Extra chapter'), index);
  const chapter = readIndex(await library.read('sample/index.md')).chapters.at(-1);
  assert.equal(chapter.id, 'extra');
  await library.save('sample', chapter.src, '# Extra chapter\n', null);
  assert.equal(await library.read(`sample/${chapter.src}`), '# Extra chapter\n');
  assert.equal((await library.image('sample', 'images/shared/apple.jpg')).size,
    (await fs.stat(new URL('images/shared/apple.jpg', sample))).size);
});

test('reads questions and explanations from the sample interactive book', async () => {
  const index = await fs.readFile(new URL('../../examples/interactive-book/index.md', import.meta.url), 'utf8');
  assert.deepEqual(findStudyItems(index), []);
  assert.deepEqual(findStudyItems('```markdown\n<cp-card id="example">\n</cp-card>\n```'), []);
  const source = await fs.readFile(new URL('../../examples/interactive-book/chapters/common-fruits/quiz.md', import.meta.url), 'utf8');
  const quizzes = findStudyItems(source, 'quiz');
  assert.ok(quizzes.length > 1);
  assert.deepEqual(findStudyItems(source, 'card'), []);
  const quiz = readQuiz(quizzes[0]);
  assert.equal(quiz.question, 'What does Linh peel after her meal?');
  assert.deepEqual(quiz.choices, ['Pear', 'Orange', 'Peach', 'Lemon']);
  assert.equal(quiz.correct, 1);
  assert.match(quiz.explanation, /She buys an orange/);
  assert.match(quizPreviewText(quiz.explanation), /meal\.\n\*Cô mua/);
  assert.equal(quizPreviewText('A single\r\nwrapped line.\r\n \r\n*Next paragraph.*'), 'A single wrapped line.\n*Next paragraph.*');
});

test('editing a single card preserves the rest of a CRLF file and keeps image and example positions', async () => {
  const sample = await fs.readFile(new URL('../../examples/interactive-book/chapters/common-fruits/flashcards.md', import.meta.url), 'utf8');
  const file = sample.replace(/\r?\n/g, '\r\n');
  const [item] = findCards(file);
  const fields = cardFields(item);
  assert.equal(fields.frontImage, 'images/shared/apple.jpg');
  assert.match(fields.backExample, /I slice an apple/);
  assert.equal(replaceCard(file, 0, fields), file);
  const saved = replaceCard(file, 0, { ...fields, frontText: 'Green apple', backExample: 'New example.', pos: 'noun' });
  const [changed] = findCards(saved);
  assert.equal(cardFields(changed).frontText, 'Green apple');
  assert.equal(cardFields(changed).pos, 'noun');
  assert.match(changed.block[0], /Green apple\r\n!\[Táo\]/);
  assert.match(changed.block[0], /<cp-example>\r\n\r\nNew example\.\r\n\r\n<\/cp-example>\r\n<\/cp-back>/);
  assert.equal(saved.slice(changed.block.index + changed.block[0].length), file.slice(item.block.index + item.block[0].length));
});

test('editing index fields preserves chapter IDs, other chapters, and CRLF', async () => {
  const sample = await fs.readFile(new URL('../../examples/interactive-book/index.md', import.meta.url), 'utf8');
  const index = sample.replace(/\r?\n/g, '\r\n');
  const renamed = editIndexTitle(index, 'Fruit vocabulary');
  const edited = editIndexChapter(renamed, 'common-fruits', {
    title: 'At the market', src: 'chapters/common-fruits/new-read.md', quiz: '',
  });
  const parsed = readIndex(edited);
  assert.equal(parsed.title, 'Fruit vocabulary');
  assert.deepEqual(parsed.chapters[0], {
    id: 'common-fruits', title: 'At the market', src: 'chapters/common-fruits/new-read.md',
    flashcards: 'chapters/common-fruits/flashcards.md',
  });
  const secondChapter = '<cp-chapter id="tropical-fruits"';
  assert.equal(edited.slice(edited.indexOf(secondChapter)), index.slice(index.indexOf(secondChapter)));
  assert.ok(!/(?<!\r)\n/.test(edited));
  assert.throws(() => editIndexChapter(edited, 'common-fruits', { src: '../outside.md' }), /invalid chapter declaration/);
});

test('new chapters get unique suggested IDs and only the optional links selected', async () => {
  const sample = await fs.readFile(new URL('../../examples/interactive-book/index.md', import.meta.url), 'utf8');
  const id = suggestChapterId('Đồ ăn sáng', ['do-an-sang', 'do-an-sang-2']);
  assert.equal(id, 'do-an-sang-3');
  assert.equal(suggestChapterId('日本語', []), 'chapter');
  const next = appendChapter(sample, id, 'Đồ ăn sáng', { flashcards: false, quiz: true });
  assert.ok(next.startsWith(sample));
  assert.deepEqual(readIndex(next).chapters.at(-1), {
    id, title: 'Đồ ăn sáng', src: `chapters/${id}/read.md`, quiz: `chapters/${id}/quiz.md`,
  });
});

test('adds a missing chapter link without changing its other links', async () => {
  const sample = await fs.readFile(new URL('../../examples/interactive-book/index.md', import.meta.url), 'utf8');
  const banana = appendChapter(sample, 'banana', 'Banana', { flashcards: false, quiz: true });
  const addedCards = editIndexChapter(banana, 'banana', { flashcards: chapterContentPath('banana', 'flashcards') });
  assert.ok(addedCards.startsWith(sample));
  assert.deepEqual(readIndex(addedCards).chapters.at(-1), {
    id: 'banana', title: 'Banana', src: 'chapters/banana/read.md',
    quiz: 'chapters/banana/quiz.md', flashcards: 'chapters/banana/flashcards.md',
  });
  const readingOnly = appendChapter(sample, 'mango', 'Mango', { flashcards: false });
  const addedQuiz = editIndexChapter(readingOnly, 'mango', { quiz: chapterContentPath('mango', 'quiz') });
  assert.deepEqual(readIndex(addedQuiz).chapters.at(-1), {
    id: 'mango', title: 'Mango', src: 'chapters/mango/read.md', quiz: 'chapters/mango/quiz.md',
  });
});

test('removing a chapter only changes its index line and keeps at least one chapter', async () => {
  const sample = await fs.readFile(new URL('../../examples/interactive-book/index.md', import.meta.url), 'utf8');
  const index = sample.replace(/\r?\n/g, '\r\n');
  const draft = removeIndexChapter(index, 'common-fruits');
  assert.equal(draft, index.replace(/^<cp-chapter id="common-fruits"[^\r\n]*\r\n/m, ''));
  assert.deepEqual(readIndex(draft).chapters.map(({ id }) => id), ['tropical-fruits']);
  assert.throws(() => removeIndexChapter(draft, 'tropical-fruits'), /at least one chapter/);
});

test('interactive chapters may contain only flashcards or quiz, while decks require src', async () => {
  const index = await fs.readFile(new URL('../../examples/interactive-book/index.md', import.meta.url), 'utf8');
  for (const [id, flashcards, quiz] of [['cards-only', true, false], ['quiz-only', false, true], ['cards-and-quiz', true, true]]) {
    const text = appendChapter(index, id, id, { reading: false, flashcards, quiz });
    const chapter = readIndex(text).chapters.at(-1);
    assert.equal(chapter.src, undefined);
    assert.equal(Boolean(chapter.flashcards), flashcards);
    assert.equal(Boolean(chapter.quiz), quiz);
  }
  assert.equal(readIndex(editIndexChapter(index, 'common-fruits', { src: '' })).chapters[0].src, undefined);
  assert.throws(() => appendChapter(index, 'empty', 'Empty', { reading: false, flashcards: false, quiz: false }), /Select Reading/);
  const quizOnly = appendChapter(index, 'quiz-only', 'Quiz', { reading: false, flashcards: false, quiz: true });
  assert.throws(() => editIndexChapter(quizOnly, 'quiz-only', { quiz: '' }), /invalid chapter/);
  assert.throws(() => readIndex(index + '\n<cp-chapter id="empty" title="Empty" />\n'), /invalid chapter/);
  const deck = '<!-- crossstudy-book version=1 id=deck kind=flashcards -->\n<cp-chapter id="main" title="Main" flashcards="cards.md" />\n';
  assert.throws(() => readIndex(deck), /invalid chapter/);
});

test('editing a quiz question keeps its ID, newlines, and other questions', async () => {
  const sample = await fs.readFile(new URL('../../examples/interactive-book/chapters/common-fruits/quiz.md', import.meta.url), 'utf8');
  const text = sample.replace(/\r?\n/g, '\r\n');
  const original = findStudyItems(text, 'quiz')[1];
  const fields = quizFields(original);
  assert.equal(replaceQuiz(text, 1, fields), text);
  const updated = replaceQuiz(text, 1, { ...fields, A: 'A bunch of grapes', answer: 'A', explanation: 'Grapes grow in bunches.' });
  const changed = findStudyItems(updated, 'quiz')[1];
  assert.equal(changed.id, original.id);
  assert.equal(readQuiz(changed).correct, 0);
  assert.equal(readQuiz(changed).choices[0], 'A bunch of grapes');
  assert.equal(updated.slice(0, changed.block.index), text.slice(0, original.block.index));
  assert.equal(updated.slice(changed.block.index + changed.block[0].length), text.slice(original.block.index + original.block[0].length));
  assert.ok(!/(?<!\r)\n/.test(updated));
  assert.throws(() => replaceQuiz(text, 1, { ...fields, A: '' }), /four single-line choices/);
});

test('quiz JPEGs round-trip on both sides, including an image-only question', () => {
  const text = '<cp-quiz id="fruit" answer="">\n\n- A. \n- B. \n- C. \n- D. \n</cp-quiz>';
  const draft = {
    ...quizFields(findStudyItems(text, 'quiz')[0]),
    answer: 'A', A: 'Apple', B: 'Pear', C: 'Plum', D: 'Peach',
    questionImage: 'images/fruit.JPG',
    explanationImage: 'images/apple.jpeg',
  };
  const saved = replaceQuiz(text, 0, draft);
  const item = findStudyItems(saved, 'quiz')[0];
  assert.deepEqual(quizFields(item), draft);
  assert.equal(readQuiz(item).questionImage, draft.questionImage);
  assert.equal(readQuiz(item).explanationImage, draft.explanationImage);
  assert.equal(readQuiz(item).questionAlt, 'fruit.JPG');
  assert.equal(readQuiz(item).explanationAlt, 'apple.jpeg');
  assert.equal(readQuiz(item).question, '');
  assert.equal(readQuiz(item).explanation, '');
  assert.throws(() => replaceQuiz(text, 0, { ...draft, questionImage: '../fruit.jpg' }), /JPEG image from the book/);
  const removed = replaceQuiz(saved, 0, { ...draft, explanationImage: '' });
  assert.ok(!removed.includes('<cp-explanation>'));
});

test('appending a card or quiz preserves the existing file and uses its newlines', () => {
  const card = '<cp-card id="apple">\n<cp-front>\nApple\n</cp-front>\n<cp-back>\nTáo\n</cp-back>\n</cp-card>';
  assert.equal(findCards(appendStudyItem('', card, 'card', 'apple'))[0].id, 'apple');
  const quiz = '<cp-quiz id="fruit" answer="A">\nFruit?\n- A. Apple\n- B. Pear\n- C. Plum\n- D. Peach\n</cp-quiz>';
  const before = '<!-- Notes -->\r\n';
  const after = appendStudyItem(before, quiz, 'quiz', 'fruit');
  assert.ok(after.startsWith(before));
  assert.ok(!/(?<!\r)\n/.test(after));
  assert.equal(findStudyItems(after, 'quiz')[0].id, 'fruit');
  assert.throws(() => appendStudyItem('```\n', card, 'card', 'apple'), /Check the end of the Markdown/);
});

test('deleting a selected study item preserves every byte outside its block', async () => {
  const example = new URL('../../examples/interactive-book/chapters/common-fruits/', import.meta.url);
  for (const [type, file] of [['card', 'flashcards.md'], ['quiz', 'quiz.md']]) {
    const sample = await fs.readFile(new URL(file, example), 'utf8');
    const text = sample.replace(/\r?\n/g, '\r\n');
    const entries = findStudyItems(text, type);
    const { block } = entries[1];
    const expected = text.slice(0, block.index) + text.slice(block.index + block[0].length);
    assert.equal(removeStudyItem(text, type, 1), expected);
    assert.equal(findStudyItems(expected, type).length, entries.length - 1);
    assert.equal(removeStudyItem(block[0], type, 0), '');
  }
});
