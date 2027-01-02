const inlineMarkers = /\\[\x21-\x2f\x3a-\x40\x5b-\x60\x7b-\x7e]|`+|<u>|<\/u>|~+|\*+|_+/g;
const word = /[\p{L}\p{N}]/u;

function codeClose(text, marker, start) {
  for (const match of text.slice(start).matchAll(/`+/g)) {
    if (match[0] === marker) return start + match.index;
  }
  return -1;
}

function inlineClose(text, marker, start) {
  const underline = marker === '<u>';
  let skipUntil = start;
  for (const match of text.slice(start).matchAll(inlineMarkers)) {
    const end = start + match.index;
    if (end < skipUntil) continue;
    if (match[0].startsWith('`')) {
      const close = codeClose(text, match[0], end + match[0].length);
      if (close !== -1) skipUntil = close + match[0].length;
    }
    if (underline ? match[0] === '</u>' : match[0] === marker && end > start &&
        !/\s/.test(text[end - 1]) && (marker[0] !== '_' || !word.test(text[end + marker.length] ?? ''))) {
      return end;
    }
  }
  return -1;
}

export function readingInlineTokens(text) {
  const tokens = [];
  let offset = 0;
  for (const { 0: marker, index } of text.matchAll(inlineMarkers)) {
    if (index < offset || marker === '</u>') continue;
    const start = index + marker.length;
    let end = start;
    let token;
    if (marker.startsWith('\\')) {
      token = { text: marker.slice(1) };
    } else if (marker.startsWith('`')) {
      const close = codeClose(text, marker, start);
      if (close === -1) continue;
      token = { type: 'code', text: text.slice(start, close) };
      end = close + marker.length;
    } else {
      if (marker[0] === '~' ? marker.length !== 2 : marker !== '<u>' && marker.length > 3) continue;
      if (marker !== '<u>' && (!text[start] || /\s/.test(text[start]) ||
          (marker[0] === '_' && word.test(text[index - 1] ?? '')))) continue;
      const close = inlineClose(text, marker, start);
      if (close === -1) continue;
      const type = marker === '<u>' ? 'u' : marker === '~~' ? 's' : ['em', 'strong', 'strong-em'][marker.length - 1];
      token = { type, text: text.slice(start, close) };
      end = close + (marker === '<u>' ? 4 : marker.length);
    }
    if (index > offset) tokens.push({ text: text.slice(offset, index) });
    tokens.push(token);
    offset = end;
  }
  if (offset < text.length) tokens.push({ text: text.slice(offset) });
  return tokens;
}

function removeComments(line, state) {
  const next = /<!--|`+|\\./g;
  let text = '';
  let offset = 0;
  while (offset < line.length) {
    if (state.comment) {
      const end = line.indexOf('-->', offset);
      if (end === -1) break;
      state.comment = false;
      offset = end + 3;
    } else {
      next.lastIndex = offset;
      const marker = next.exec(line);
      if (!marker) return text + line.slice(offset);
      text += line.slice(offset, marker.index);
      offset = next.lastIndex;
      if (marker[0] === '<!--') {
        state.comment = true;
      } else {
        if (marker[0].startsWith('`')) {
          const close = codeClose(line, marker[0], offset);
          if (close !== -1) offset = close + marker[0].length;
        }
        text += line.slice(marker.index, offset);
      }
    }
  }
  return text;
}

export function readingBlocks(markdown) {
  const blocks = [];
  const state = { comment: false };
  let fence;
  let studyEnd;
  for (const [line, source] of markdown.split(/\r?\n/).entries()) {
    const delimiter = source.match(/^ {0,3}(`{3,}|~{3,})(.*)$/);
    if (fence) {
      if (delimiter && delimiter[1][0] === fence[0] && delimiter[1].length >= fence.length && !delimiter[2].trim()) {
        fence = undefined;
      } else blocks.push({ type: 'code', line, text: source });
      continue;
    }
    if (!state.comment && !studyEnd && delimiter && (delimiter[1][0] === '~' || !delimiter[2].includes('`'))) {
      fence = delimiter[1];
      continue;
    }
    const nestedList = blocks.at(-1)?.type === 'list' && /^[\t ]+(?:[-+*]|\d{1,9}[.)])[\t ]+/.test(source);
    if (!state.comment && !studyEnd && !nestedList && /^(?: {4}| {0,3}\t)/.test(source) && source.trim()) {
      blocks.push({ type: 'code', line, text: source.replace(/^(?: {4}| {0,3}\t)/, '') });
      continue;
    }
    const text = removeComments(source, state);
    if (studyEnd) {
      if (text.trimEnd() === studyEnd) studyEnd = undefined;
      continue;
    }
    const study = text.match(/^<cp-(card|quiz) /);
    if (study) {
      studyEnd = `</cp-${study[1]}>`;
      continue;
    }
    if (/^<cp-section |^<\/cp-section>\s*$/.test(text)) continue;
    if (/^<cp-pagebreak \/>\s*$/.test(text)) {
      blocks.push({ type: 'break', line });
      continue;
    }
    if (!text.trim()) {
      if (blocks.length && !source.trim() && !state.comment) blocks.push({ type: 'text', line, text: '' });
      continue;
    }
    const image = text.trim().match(/^!\[([^\]]*)\]\(([^()]+\.jpe?g)\)$/i);
    const heading = text.match(/^ {0,3}#{1,6}[\t ]+(.*)$/);
    const quote = text.match(/^[\t ]*((?:>[\t ]*)+)(.*)$/);
    const list = text.match(/^([\t ]*)([-+*]|\d{1,9}[.)])[\t ]+(.*)$/);
    if (image) blocks.push({ type: 'image', line, text: image[1], path: image[2] });
    else if (heading) blocks.push({ type: 'heading', line, text: heading[1] });
    else if (/^[\t ]*(?:-(?:[\t ]*-){2,}|\*(?:[\t ]*\*){2,}|_(?:[\t ]*_){2,})[\t ]*$/.test(text)) {
      blocks.push({ type: 'rule', line });
    } else if (quote) {
      blocks.push({ type: 'quote', line, text: quote[2], depth: quote[1].split('>').length - 1 });
    } else if (list) {
      blocks.push({ type: 'list', line, text: list[3], marker: list[2].length === 1 ? '•' : list[2],
        depth: Math.floor(list[1].replace(/\t/g, '    ').length / 2) });
    } else blocks.push({ type: 'text', line, text });
  }
  while (blocks.at(-1)?.type === 'break' || (blocks.at(-1)?.type === 'text' && blocks.at(-1)?.text === '')) blocks.pop();
  return blocks;
}
