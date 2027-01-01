import { findStudyItems } from './format.js';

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
  const front = lines.slice(0, explanationStart < 0 ? undefined : explanationStart);
  const firstChoice = front.findIndex((line) => /^- [A-D]\. /.test(line));
  if (firstChoice < 0) return null;
  const choices = front.slice(firstChoice).filter((line) => line.trim());
  if (choices.length !== 4 || choices.some((line, index) => !line.startsWith(`- ${letters[index]}. `))) return null;
  const fields = {
    question: front.slice(0, firstChoice).join('\n').trim(),
    answer: item.answer ?? '',
    explanation: explanationStart < 0 ? '' : lines.slice(explanationStart + 1, explanationEnd).join('\n').trim(),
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
  if (!fields.question || options.some((value) => !value || /[\r\n]/.test(value))) {
    throw new Error('Enter a question and four single-line choices.');
  }
  if ([fields.question, fields.explanation].some((value) => /^\s*<\/?cp-/m.test(value)) || /^- [A-D]\. /m.test(fields.question)) {
    throw new Error('Enter question text and explanation without CrossPoint tags or answer lines.');
  }
  const { block } = item;
  const newline = block[0].includes('\r\n') ? '\r\n' : '\n';
  const opening = block[0].split(/\r?\n/, 1)[0];
  const answer = `answer="${fields.answer}"`;
  const header = /\sanswer="[^"]*"/.test(opening) ? opening.replace(/\sanswer="[^"]*"/, () => ` ${answer}`)
    : opening.replace(/>\s*$/, () => ` ${answer}>`);
  const choices = options.map((option, index) => `- ${letters[index]}. ${option}`);
  const explanation = fields.explanation ? ['', '<cp-explanation>', '', fields.explanation, '', '</cp-explanation>'] : [];
  const updated = [header, '', fields.question, '', ...choices, ...explanation, '</cp-quiz>'].join('\n').replace(/\r?\n/g, newline);
  return fileText.slice(0, block.index) + updated + fileText.slice(block.index + block[0].length);
}
