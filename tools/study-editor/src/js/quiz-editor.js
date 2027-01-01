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

export function quizFieldErrors(fields) {
  const errors = new Map();
  if (!(fields.question.trim() || fields.questionImage.trim())) errors.set('question', 'Enter question text or choose an image.');
  for (const letter of letters) {
    if (!fields[letter].trim() || /[\r\n]/.test(fields[letter].trim())) {
      errors.set(letter, `Enter four single-line choices. Check choice ${letter}.`);
    }
  }
  if (!/^[A-D]$/.test(fields.answer.trim())) errors.set('answer', 'Select the correct answer.');
  for (const side of ['question', 'explanation']) {
    const path = fields[`${side}Image`].trim();
    if (/^\s*<\/?cp-/m.test(fields[side]) || (side === 'question' && /^- [A-D]\. /m.test(fields[side]))) {
      errors.set(side, 'Remove CrossPoint tags or answer lines from the text.');
    }
    if (/^[\t ]*!\[/m.test(fields[side])) errors.set(side, 'Use the image picker to add quiz images.');
    if (path && (!/\.jpe?g$/i.test(path) || /[\\:\r\n]/.test(path) ||
        path.split('/').some((part) => !part || part === '.' || part === '..'))) {
      errors.set(`${side}Image`, 'Choose a JPEG image from the book.');
    }
  }
  return errors;
}

export function replaceQuiz(fileText, index, draft) {
  const item = findStudyItems(fileText, 'quiz')[index];
  const previous = item && quizFields(item);
  if (!previous) throw new Error('Edit this question in Markdown.');
  const fields = Object.fromEntries(Object.entries(draft).map(([key, value]) => [key, value.trim()]));
  if (Object.keys(previous).every((key) => fields[key] === previous[key])) return fileText;
  const [error] = quizFieldErrors(fields).values();
  if (error) throw new Error(error);
  const options = [...letters].map((letter) => fields[letter]);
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
