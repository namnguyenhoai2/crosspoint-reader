import { findStudyItems, readQuiz, splitQuizImage } from './format.js';

const letters = 'ABCD';

export function quizPreviewText(markdown) {
  return markdown.trim().split(/\r?\n(?:[ \t]*\r?\n)+/).map((paragraph) => paragraph.split(/\r?\n/)
    .map((line) => line.replace(/^#+ /, '').trim()).join(' ')).join('\n');
}

export function quizFields(item) {
  const lines = item.block[0].replace(/\r\n/g, '\n').split('\n').slice(1, -1);
  const explanationStart = lines.findIndex((line) => line.trim() === '<cp-explanation>');
  const explanationEnd = lines.findIndex((line) => line.trim() === '</cp-explanation>');
  if (explanationStart >= 0 && (explanationEnd < explanationStart || lines.slice(explanationEnd + 1).some((line) => line.trim()))) return null;
  const question = splitQuizImage(lines.slice(0, explanationStart < 0 ? undefined : explanationStart).join('\n'));
  const explanation = splitQuizImage(explanationStart < 0 ? '' : lines.slice(explanationStart + 1, explanationEnd).join('\n'));
  if ([question, explanation].some(({ text }) => /^[\t ]*!\[/m.test(text))) return null;
  const front = question.text.split('\n');
  const firstChoice = front.findIndex((line) => /^- [A-D]\. /.test(line));
  if (firstChoice < 0) return null;
  const choices = front.slice(firstChoice).filter((line) => line.trim());
  if (choices.length !== 4 || choices.some((line, index) => !line.startsWith(`- ${letters[index]}. `))) return null;
  const fields = {
    question: front.slice(0, firstChoice).join('\n').trim(),
    questionImage: question.path,
    answer: item.answer ?? '',
    explanation: explanation.text.trim(),
    explanationImage: explanation.path,
  };
  choices.forEach((line, index) => { fields[letters[index]] = line.slice(5).trim(); });
  return fields;
}

export function replaceQuiz(fileText, index, draft) {
  const item = findStudyItems(fileText, 'quiz')[index];
  const previous = item && quizFields(item);
  if (!previous) throw new Error('Edit this question in Markdown.');
  const fields = Object.fromEntries(Object.entries(draft).map(([key, value]) => [key, value.trim()]));
  if (Object.keys(previous).every((key) => fields[key] === previous[key])) return fileText;
  if (!/^[A-D]$/.test(fields.answer)) throw new Error('Select the correct answer.');
  const options = [...letters].map((letter) => fields[letter]);
  if (!(fields.question || fields.questionImage) || options.some((value) => !value || /[\r\n]/.test(value))) {
    throw new Error('Enter question text or an image, and four single-line choices.');
  }
  if ([fields.question, fields.explanation].some((value) => /^\s*<\/?cp-/m.test(value)) || /^- [A-D]\. /m.test(fields.question)) {
    throw new Error('Enter question text and explanation without CrossPoint tags or answer lines.');
  }
  for (const side of ['question', 'explanation']) {
    const path = fields[`${side}Image`];
    if (/^[\t ]*!\[/m.test(fields[side])) throw new Error('Use the JPEG fields to add quiz images.');
    if (path && (!/\.jpe?g$/i.test(path) || /[\\:\r\n]/.test(path) ||
        path.split('/').some((part) => !part || part === '.' || part === '..'))) {
      throw new Error('Enter a book-relative JPEG path.');
    }
  }
  const { block } = item;
  const newline = block[0].includes('\r\n') ? '\r\n' : '\n';
  const opening = block[0].split(/\r?\n/, 1)[0];
  const answer = `answer="${fields.answer}"`;
  const header = /\sanswer="[^"]*"/.test(opening) ? opening.replace(/\sanswer="[^"]*"/, () => ` ${answer}`)
    : opening.replace(/>\s*$/, () => ` ${answer}>`);
  const choices = options.map((option, index) => `- ${letters[index]}. ${option}`);
  const saved = readQuiz(item);
  const face = (side) => {
    const path = fields[`${side}Image`];
    if (!path) return fields[side];
    const savedAlt = path === previous[`${side}Image`] ? saved[`${side}Alt`] : '';
    const alt = savedAlt || path.split('/').at(-1).replace(/\]\(/g, '] (');
    return [fields[side], `![${alt}](${path})`].filter(Boolean).join('\n\n');
  };
  const back = face('explanation');
  const explanation = back ? ['', '<cp-explanation>', '', back, '', '</cp-explanation>'] : [];
  const updated = [header, '', face('question'), '', ...choices, ...explanation, '</cp-quiz>'].join('\n').replace(/\r?\n/g, newline);
  return fileText.slice(0, block.index) + updated + fileText.slice(block.index + block[0].length);
}
