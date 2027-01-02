import { findCards } from './format.js';

const facePattern = (side) => new RegExp(`^<cp-${side}>[^\\S\\n]*\\n([\\s\\S]*?)^</cp-${side}>`, 'm');
const examplePattern = /^<cp-example>[^\S\n]*\n([\s\S]*?)^<\/cp-example>[^\S\n]*$/m;
const imagePattern = /^[\t ]*!\[([^\]\n]*)\]\(([^()\n]+\.jpe?g)\)[^\S\n]*$/im;

function omitMatch(text, match) {
  return match ? text.slice(0, match.index) + text.slice(match.index + match[0].length) : text;
}

export function cardFields(item) {
  const block = item.block[0].replace(/\r\n/g, '\n');
  const fields = { ipa: item.ipa ?? '', pos: item.pos ?? '' };
  for (const side of ['front', 'back']) {
    const face = block.match(facePattern(side));
    if (!face) return null;
    const example = face[1].match(examplePattern);
    const withoutExample = omitMatch(face[1], example);
    const image = withoutExample.match(imagePattern);
    fields[`${side}Text`] = omitMatch(withoutExample, image).trim();
    fields[`${side}Image`] = image?.[2] ?? '';
    fields[`${side}Alt`] = image?.[1] ?? '';
    fields[`${side}Example`] = example?.[1].trim() ?? '';
  }
  const outsideFaces = block.replace(facePattern('front'), '').replace(facePattern('back'), '');
  fields.backExample ||= outsideFaces.match(examplePattern)?.[1].trim() ?? '';
  return fields;
}

function replaceFace(body, previous, values, side, legacy) {
  const text = `${side}Text`;
  const path = `${side}Image`;
  const alt = `${side}Alt`;
  const example = `${side}Example`;
  const imageLine = values[path] ? `![${values[alt]}](${values[path]})` : '';
  const exampleBlock = values[example] ? `<cp-example>\n\n${values[example]}\n\n</cp-example>` : '';
  const embeddedExample = body.match(examplePattern);
  const image = [...body.matchAll(new RegExp(imagePattern.source, 'gim'))].find((match) =>
    !embeddedExample || match.index < embeddedExample.index || match.index >= embeddedExample.index + embeddedExample[0].length);
  const parts = [
    { match: image, value: imageLine, changed: values[path] !== previous[path] || values[alt] !== previous[alt] },
    { match: embeddedExample, value: legacy ? '' : exampleBlock,
      changed: !legacy && values[example] !== previous[example] },
  ];
  const existing = parts.filter(({ match }) => match).sort((a, b) => a.match.index - b.match.index);
  if (values[text] === previous[text]) {
    for (const { match, value, changed } of existing.reverse()) {
      if (changed) body = body.slice(0, match.index) + value + body.slice(match.index + match[0].length);
    }
    for (const { match, value, changed } of parts) {
      if (!match && changed && value) body = `${body.trimEnd()}\n\n${value}\n\n`;
    }
    return body;
  }

  const lines = values[text].split('\n');
  const inserted = [];
  let offset = 0;
  for (const { match, value, changed } of existing) {
    const prefix = body.slice(offset, match.index).trim();
    const lineCount = prefix ? prefix.split('\n').length : 0;
    inserted.push(...lines.splice(0, lineCount), changed ? value : match[0].trim());
    offset = match.index + match[0].length;
  }
  inserted.push(...lines, ...parts.filter(({ match, changed }) => !match && changed).map(({ value }) => value));
  return `\n${inserted.join('\n').trim()}\n\n`;
}

export function cardFieldErrors(values, requireContent = false) {
  const errors = new Map();
  for (const side of ['front', 'back']) {
    const image = values[`${side}Image`].trim();
    if (requireContent && !values[`${side}Text`].trim() && !image) {
      errors.set(`${side}Text`, `Enter text or choose an image for the ${side} of the card.`);
    }
    for (const suffix of ['Text', 'Example']) {
      const field = side + suffix;
      if (/^\s*<\/?cp-/m.test(values[field])) errors.set(field, 'Use the card fields for CrossPoint tags.');
    }
    if (image && (!/\.jpe?g$/i.test(image) || /[()\r\n]/.test(image))) {
      errors.set(`${side}Image`, 'Enter a JPEG path.');
    }
    if (image && /[\]\r\n]/.test(values[`${side}Alt`].trim())) {
      errors.set(`${side}Alt`, 'Enter an image description without closing brackets or line breaks.');
    }
  }
  for (const [field, label] of [['ipa', 'IPA'], ['pos', 'Part of speech']]) {
    if (/["\r\n]/.test(values[field].trim())) errors.set(field, `${label} must be on one line without double quotes.`);
  }
  if (!errors.has('pos') && new TextEncoder().encode(values.pos.trim()).length > 32) {
    errors.set('pos', 'Select fewer parts of speech. The firmware allows 32 bytes.');
  }
  return errors;
}

export function replaceCard(fileText, cardIndex, draft) {
  const item = findCards(fileText)[cardIndex];
  const previous = item && cardFields(item);
  if (!previous) throw new Error('This card is missing a front or back section.');
  const values = Object.fromEntries(Object.entries(draft).map(([key, value]) => [key, value.trim()]));
  const [error] = cardFieldErrors(values).values();
  if (error) throw new Error(error);
  const normalized = item.block[0].replace(/\r\n/g, '\n');
  const opening = normalized.slice(0, normalized.indexOf('\n'));
  let header = opening;
  for (const key of ['ipa', 'pos']) {
    if (values[key] === previous[key]) continue;
    header = header.replace(new RegExp(` ${key}="[^"]*"`), '');
    if (values[key]) header = header.replace(/>\s*$/, () => ` ${key}="${values[key]}">`);
  }
  let updated = header + normalized.slice(opening.length);
  const legacy = normalized.replace(facePattern('front'), '').replace(facePattern('back'), '').match(examplePattern);
  if (legacy && previous.backExample !== values.backExample && !normalized.match(facePattern('back'))[1].match(examplePattern)) {
    updated = updated.replace(legacy[0], () => values.backExample ? `<cp-example>\n\n${values.backExample}\n\n</cp-example>` : '');
  }
  for (const side of ['front', 'back']) {
    const pattern = facePattern(side);
    updated = updated.replace(pattern, (face, body) => {
      const next = replaceFace(body, previous, values, side, side === 'back' && legacy && !body.match(examplePattern));
      const start = face.indexOf('\n') + 1;
      return face.slice(0, start) + next + face.slice(start + body.length);
    });
  }
  if (item.block[0].includes('\r\n')) updated = updated.replace(/\n/g, '\r\n');
  const { index } = item.block;
  return fileText.slice(0, index) + updated + fileText.slice(index + item.block[0].length);
}
