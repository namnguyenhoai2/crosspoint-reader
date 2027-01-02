const inlineFormats = { bold: '**', italic: '*', strike: '~~', code: '`' };
const lineFormats = {
  bullet: { pattern: /^[-+*](?:[\t ]+|$)/, prefix: () => '- ' },
  ordered: { pattern: /^\d+[.)](?:[\t ]+|$)/, prefix: (number) => `${number}. ` },
  quote: { pattern: /^>[\t ]*/, prefix: () => '> ' },
};

function inlineMarker(marker, text) {
  if (marker !== '`' || !text.includes('`')) return marker;
  const longestRun = Math.max(...[...text.matchAll(/`+/g)].map(([run]) => run.length));
  return '`'.repeat(longestRun + 1);
}

function wrapInline(text, marker) {
  const [, before, content, after] = text.match(/^([\t ]*)(.*?)([\t ]*)$/);
  marker = inlineMarker(marker, content);
  const pad = marker[0] === '`' && (content.startsWith('`') || content.endsWith('`')) ? ' ' : '';
  return {
    text: before + marker + pad + content + pad + marker + after,
    selectionStart: before.length + marker.length + pad.length,
    selectionEnd: before.length + marker.length + pad.length + content.length,
  };
}

function matchingMarker(before, after, marker) {
  return before.endsWith(marker) && after.startsWith(marker) &&
    !before.slice(0, -marker.length).endsWith(marker[0]) && after[marker.length] !== marker[0];
}

export function formatMarkdownSelection(source, start, end, format) {
  const selected = source.slice(start, end);
  const marker = inlineFormats[format];
  if (marker) {
    if (selected.includes('\n')) {
      const text = selected.split('\n').map((line) => line.trim() ? wrapInline(line, marker).text : line).join('\n');
      return { start, end, text, selectionStart: start, selectionEnd: start + text.length };
    }
    if (matchingMarker(source.slice(0, start), source.slice(end), marker)) {
      return { start: start - marker.length, end: end + marker.length, text: selected,
        selectionStart: start - marker.length, selectionEnd: end - marker.length };
    }
    if (selected.length > 2 * marker.length && selected.startsWith(marker) && selected.endsWith(marker) &&
        selected[marker.length] !== marker[0] && selected.at(-marker.length - 1) !== marker[0]) {
      const text = selected.slice(marker.length, -marker.length);
      return { start, end, text, selectionStart: start, selectionEnd: start + text.length };
    }
    const wrapped = wrapInline(selected, marker);
    return { start, end, text: wrapped.text, selectionStart: start + wrapped.selectionStart,
      selectionEnd: start + wrapped.selectionEnd };
  }

  const heading = format.match(/^heading-([1-6])$/);
  const headingMarker = heading ? '#'.repeat(Number(heading[1])) : undefined;
  const { pattern, prefix } = headingMarker
    ? { pattern: /^#{1,6}(?:[\t ]+|$)/, prefix: () => `${headingMarker} ` }
    : lineFormats[format];
  const first = start === 0 ? 0 : source.lastIndexOf('\n', start - 1) + 1;
  const lastSelection = end > start && source[end - 1] === '\n' ? end - 1 : end;
  const nextLine = source.indexOf('\n', lastSelection);
  const last = nextLine === -1 ? source.length : nextLine;
  const lines = source.slice(first, last).split('\n').map((line) => line.match(/^([\t ]*)(.*)$/));
  const nonempty = lines.filter(([, , text]) => text);
  const remove = nonempty.length > 0 && nonempty.every(([, , text]) =>
    headingMarker ? text.match(pattern)?.[0].trim() === headingMarker : pattern.test(text));
  let number = 0;
  const text = lines.map(([line, indent, content]) => {
    if (lines.length > 1 && !content) return line;
    const rest = content.replace(pattern, '');
    return indent + (remove ? '' : prefix(++number)) + rest;
  }).join('\n');
  if (start !== end) return { start: first, end: last, text, selectionStart: first, selectionEnd: first + text.length };
  const caret = Math.max(first, start + text.length - (last - first));
  return { start: first, end: last, text, selectionStart: caret, selectionEnd: caret };
}
