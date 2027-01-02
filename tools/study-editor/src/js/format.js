const idPattern = /^[A-Za-z0-9_-]{1,32}$/;
const indexHeaderPattern = /^<!-- crossstudy-book version=1 id=([\w-]{1,32})(?: kind=(interactive|flashcards|quiz))? -->$/;
const attributes = (tag) => Object.fromEntries(
  [...tag.matchAll(/ ([\w-]+)="([^"]*)"/g)].map(([, key, value]) => [key, value]),
);

export function readIndexKind(text) {
  const header = text.replace(/^\uFEFF/, '').split(/\r?\n/, 1)[0].match(indexHeaderPattern);
  return header ? header[2] ?? 'interactive' : undefined;
}

export function readIndex(text) {
  const lines = text.replace(/^\uFEFF/, '').split(/\r?\n/);
  const header = lines.shift()?.match(indexHeaderPattern);
  if (!header) throw new Error('index.md: invalid CrossStudy header. Supported kinds are interactive, flashcards, and quiz.');
  const kind = header[2] ?? 'interactive';
  const deck = kind === 'flashcards';
  const chapters = [];
  let title;
  for (const line of lines) {
    if (!line.trim()) continue;
    if (line.startsWith('# ') && !title) {
      title = line.slice(2);
      continue;
    }
    const chapter = attributes(line);
    const paths = [chapter.src, chapter.flashcards, chapter.quiz].filter(Boolean);
    if (!/^<cp-chapter (?:[\w-]+="[^"]*" +)+\/>$/.test(line) ||
        !idPattern.test(chapter.id ?? '') || !chapter.title || !paths.length || (deck && !chapter.src) ||
        (kind === 'quiz' && (!chapter.quiz || chapter.src || chapter.flashcards)) ||
        paths.some((path) => !/\.md$/i.test(path) || /^index\.md$/i.test(path) ||
          path.split('/').some((part) => !part || ['.', '..'].includes(part) || /[\\:]/.test(part))) ||
        new Set(paths).size !== paths.length || chapters.some(({ id }) => id === chapter.id)) {
      throw new Error(`index.md: invalid chapter declaration (${chapter.id ?? line}).`);
    }
    chapters.push(chapter);
  }
  if (!chapters.length) throw new Error('index.md: add at least one chapter.');
  return { id: header[1], kind, deck, title: title ?? header[1], chapters };
}

export function newIndex(id, title, kind = 'interactive') {
  if (!idPattern.test(id) || !title.trim() || /["\r\n]/.test(title)) {
    throw new Error('Enter a valid book title and an ID of 1–32 letters, digits, hyphens, or underscores.');
  }
  if (!['interactive', 'flashcards', 'quiz'].includes(kind)) throw new Error('Select a valid book type.');
  const header = `<!-- crossstudy-book version=1 id=${id} kind=${kind} -->`;
  const chapter = kind === 'interactive'
    ? '<cp-chapter id="main" title="Chapter 1" src="chapters/main.md" flashcards="chapters/flashcards.md" />'
    : `<cp-chapter id="main" title="${title}" ${kind === 'quiz' ? 'quiz="chapters/quiz.md"' : 'src="chapters/main.md"'} />`;
  return `${header}\n\n# ${title}\n\n${chapter}\n`;
}

function titleIdStem(title) {
  return title.toLowerCase().replace(/đ/g, 'd').normalize('NFD').replace(/\p{Mark}/gu, '')
    .replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 32).replace(/-+$/, '');
}

export function suggestBookId(title) {
  return title.trim() ? titleIdStem(title) || 'book' : '';
}

export function suggestChapterId(title, chapterIds) {
  const stem = titleIdStem(title) || 'chapter';
  let id = stem;
  for (let number = 2; chapterIds.includes(id); number++) {
    const suffix = `-${number}`;
    id = `${stem.slice(0, 32 - suffix.length)}${suffix}`;
  }
  return id;
}

export function appendChapter(index, id, title, { reading = true, flashcards = true, quiz = false } = {}) {
  if (!idPattern.test(id) || !title.trim() || /["\r\n]/.test(title)) {
    throw new Error('Enter a valid chapter title and an ID of 1–32 letters, digits, hyphens, or underscores.');
  }
  if (readIndex(index).deck) throw new Error('Add cards directly to the deck file.');
  if (!reading && !flashcards && !quiz) throw new Error('Select Reading, Flashcards, or Quiz.');
  const newline = index.includes('\r\n') ? '\r\n' : '\n';
  const readLink = reading ? ` src="${chapterContentPath(id, 'read')}"` : '';
  const cardLink = flashcards ? ` flashcards="${chapterContentPath(id, 'flashcards')}"` : '';
  const quizLink = quiz ? ` quiz="${chapterContentPath(id, 'quiz')}"` : '';
  const chapter = `<cp-chapter id="${id}" title="${title.trim()}"${readLink}${cardLink}${quizLink} />`;
  const result = index + (index.endsWith('\n') ? '' : newline) + chapter + newline;
  readIndex(result);
  return result;
}

export function chapterContentPath(id, name) {
  return `chapters/${id}/${name}.md`;
}

export function editIndexTitle(text, title) {
  title = title.trim();
  if (!title || /[\r\n]/.test(title)) throw new Error('Enter a book title on one line.');
  const current = readIndex(text);
  if (title === current.title) return text;
  if (/^# .+/m.test(text)) return text.replace(/^# [^\r\n]*/m, () => `# ${title}`);
  return text.replace(/\r?\n/, (lineBreak) => `${lineBreak}${lineBreak}# ${title}${lineBreak}`);
}

export function editIndexChapter(text, id, fields) {
  const chapter = readIndex(text).chapters.find((entry) => entry.id === id);
  if (!chapter) throw new Error('The selected chapter is missing from index.md.');
  const updated = text.replace(/^<cp-chapter [^\r\n]+/gm, (line) => {
    if (attributes(line).id !== id) return line;
    for (const key of ['title', 'src', 'flashcards', 'quiz']) {
      if (!Object.hasOwn(fields, key)) continue;
      const value = fields[key].trim();
      if (/["\r\n]/.test(value)) throw new Error('Chapter fields must be on one line without double quotes.');
      if ((chapter[key] ?? '') === value) continue;
      const pattern = new RegExp(` ${key}="[^"]*"`);
      if (pattern.test(line)) line = line.replace(pattern, () => value ? ` ${key}="${value}"` : '');
      else if (value) line = line.replace(/\s+\/>$/, () => ` ${key}="${value}" />`);
    }
    return line;
  });
  readIndex(updated);
  return updated;
}

export function removeIndexChapter(text, id) {
  const { chapters } = readIndex(text);
  if (!chapters.some((chapter) => chapter.id === id)) throw new Error('The selected chapter is missing from index.md.');
  if (chapters.length === 1) throw new Error('The book must keep at least one chapter.');
  return text.replace(/^<cp-chapter [^\r\n]+(?:\r?\n|$)/gm, (line) => attributes(line).id === id ? '' : line);
}

export function parseCsv(text, delimiter) {
  text = text.replace(/^\uFEFF/, '');
  const rows = [];
  let row = [];
  let field = '';
  let state = 'start';
  let line = 1;
  let rowLine = 1;
  const endField = () => {
    row.push(field);
    field = '';
    state = 'start';
  };
  for (let i = 0; i < text.length; i++) {
    const char = text[i];
    const newline = char === '\n' || char === '\r';
    if (state === 'quoted' && char === '"') {
      if (text[i + 1] === '"') {
        field += '"';
        i++;
      } else {
        state = 'closed';
      }
      continue;
    }
    if (newline) {
      if (char === '\r' && text[i + 1] === '\n') i++;
      if (state === 'quoted') {
        field += '\n';
      } else {
        endField();
        if (row.some((value) => value.trim())) rows.push({ line: rowLine, values: row });
        row = [];
        rowLine = line + 1;
      }
      line++;
    } else if (state === 'quoted') {
      field += char;
    } else if (char === delimiter) {
      endField();
    } else if (state === 'start' && char === '"') {
      state = 'quoted';
    } else {
      if (state === 'closed' || char === '"') throw new Error(`CSV line ${line}: invalid quotation mark.`);
      field += char;
      state = 'plain';
    }
  }
  if (state === 'quoted') throw new Error(`CSV line ${rowLine}: missing closing quotation mark.`);
  endField();
  if (row.some((value) => value.trim())) rows.push({ line: rowLine, values: row });
  const header = rows.shift()?.values.map((value) => value.trim());
  if (!header?.length) throw new Error('The CSV is empty.');
  for (const { line, values } of rows) {
    if (values.length !== header.length) throw new Error(`CSV line ${line}: incorrect number of columns.`);
  }
  return { header, rows };
}

export function findStudyItems(source, type) {
  // Ignore tag examples in comments or fenced Markdown outside cards.
  const blocks = /<!--[\s\S]*?-->|^(`{3,}|~{3,})[^\r\n]*\r?\n[\s\S]*?(?:^\1[\t ]*(?=\r?$)|(?![\s\S]))|^<cp-(card|quiz) ([^\r\n]*)>[^\S\r\n]*\r?\n[\s\S]*?^<\/cp-\2>[^\S\r\n]*(?=\r?$)/gm;
  return [...source.matchAll(blocks)].filter((block) => block[2] && (!type || block[2] === type))
    .map((block) => ({ ...attributes(`<cp-${block[2]} ${block[3]}>`), block }));
}

export function findCards(source) {
  return findStudyItems(source, 'card');
}

export function appendStudyItem(text, block, type, id) {
  const newline = text.includes('\r\n') ? '\r\n' : '\n';
  const gap = text ? (text.endsWith('\n') ? newline : newline.repeat(2)) : '';
  const updated = text + gap + block.replace(/\r?\n/g, newline) + newline;
  if (findStudyItems(updated, type).at(-1)?.id !== id) throw new Error('The new item could not be added. Check the end of the Markdown file.');
  return updated;
}

export function removeStudyItem(text, type, index) {
  const item = findStudyItems(text, type)[index];
  if (!item) throw new Error('The selected item is missing from the file.');
  const { block } = item;
  return text.slice(0, block.index) + text.slice(block.index + block[0].length);
}

const quizImagePattern = /^[\t ]*!\[(.*?)\]\(([^\r\n]+\.jpe?g)\)[\t ]*$/im;

export function splitQuizImage(markdown) {
  const image = markdown.match(quizImagePattern);
  return {
    text: image ? markdown.replace(quizImagePattern, '') : markdown,
    path: image?.[2] ?? '',
    alt: image?.[1] ?? '',
  };
}

export function readQuiz({ block, answer }) {
  const body = block[0].replace(/\r\n/g, '\n').split('\n').slice(1, -1).join('\n');
  const explanation = body.match(/^<cp-explanation>\s*\n([\s\S]*?)^<\/cp-explanation>/m);
  const front = splitQuizImage(explanation ? body.slice(0, explanation.index) : body);
  const back = splitQuizImage(explanation?.[1] ?? '');
  const question = front.text.trim();
  const choices = [...question.matchAll(/^[-*]\s+([A-D])\.\s+(.+)$/gm)];
  return {
    question: question.slice(0, choices[0]?.index ?? question.length).trim(),
    choices: ['A', 'B', 'C', 'D'].map((key) => choices.find((choice) => choice[1] === key)?.[2] ?? ''),
    correct: ['A', 'B', 'C', 'D'].indexOf(answer),
    questionImage: front.path,
    questionAlt: front.alt,
    explanation: back.text.trim(),
    explanationImage: back.path,
    explanationAlt: back.alt,
  };
}

export function planImport(source, rows, mapping, update, makeId) {
  if (mapping.front == null || mapping.back == null) throw new Error('Select the front and back columns.');
  const existing = new Map();
  for (const { id, block } of findCards(source)) {
    if (!idPattern.test(id ?? '') || existing.has(id)) throw new Error(`Invalid or duplicate existing card ID: ${id}.`);
    existing.set(id, block);
  }
  const seen = new Set();
  const changes = rows.map(({ line, values }) => {
    const value = (key) => values[mapping[key]]?.trim();
    const id = value('id') || makeId();
    const front = value('front');
    const back = value('back');
    const example = value('example');
    const ipa = value('ipa');
    const image = value('image');
    if (!idPattern.test(id) || seen.has(id)) throw new Error(`CSV line ${line}: invalid or duplicate ID (${id}).`);
    if (!front || !back) throw new Error(`CSV line ${line}: both sides of the card are required.`);
    if ([front, back, example].some((field) => /^\s*<\/?cp-/m.test(field ?? '')) || /["\r\n]/.test(ipa ?? '')) {
      throw new Error(`CSV line ${line}: the content contains CrossPoint tags or invalid IPA.`);
    }
    seen.add(id);
    const old = existing.get(id);
    if (old && !update) return { line, id, front, back, action: 'Skip' };
    let block = old?.[0] ?? `<cp-card id="${id}">\n<cp-front>\n</cp-front>\n<cp-back>\n</cp-back>\n</cp-card>`;
    if (ipa != null) {
      const end = block.indexOf('\n');
      const tag = block.slice(0, end).trimEnd().replace(/ ipa="[^"]*"/, '');
      block = (ipa ? `${tag.slice(0, -1)} ipa="${ipa}">` : tag) + block.slice(end);
    }
    for (const [tag, field] of Object.entries({ front, back: image ? `${back}\n\n![Image](${image})` : back, example })) {
      if (field == null) continue;
      const pattern = new RegExp(`^<cp-${tag}>[^\\S\\r\\n]*\\r?\\n[\\s\\S]*?^</cp-${tag}>[^\\S\\r\\n]*(?=\\r?$)`, 'm');
      const section = field ? `<cp-${tag}>\n\n${field}\n\n</cp-${tag}>` : '';
      if (pattern.test(block)) block = block.replace(pattern, () => section);
      else if (tag === 'example') {
        if (section) block = block.replace(/^<\/cp-card>/m, () => `${section}\n</cp-card>`);
      } else {
        throw new Error(`CSV line ${line}: could not find both sides of card ${id}.`);
      }
    }
    const newline = (old?.[0] ?? source).includes('\r\n') ? '\r\n' : '\n';
    block = block.replace(/\r?\n/g, newline);
    return { line, id, front, back, image, action: old ? 'Update' : 'Add', offset: old?.index, length: old?.[0].length, block };
  });
  let text = source;
  for (const change of changes.filter(({ offset }) => offset != null).sort((a, b) => b.offset - a.offset)) {
    text = text.slice(0, change.offset) + change.block + text.slice(change.offset + change.length);
  }
  const added = changes.filter(({ action }) => action === 'Add');
  const newline = source.includes('\r\n') ? '\r\n' : '\n';
  if (added.length) text += (text ? (text.endsWith('\n') ? newline : newline.repeat(2)) : '') +
    added.map(({ block }) => block).join(newline.repeat(2)) + newline;
  return { text, changes };
}
