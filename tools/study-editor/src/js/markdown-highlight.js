const markdownSyntax = new RegExp([
  /(?<header>^<!-- crossstudy-book[^\n]*(?:\n|$))/.source,
  /(?<comment><!--[\s\S]*?(?:-->|(?![\s\S])))/.source,
  /(?<code>^ {0,3}(?<fenceChar>[`~])(?<fenceRun>\k<fenceChar>{2,})(?!\k<fenceChar>)[^\n]*\n[\s\S]*?(?:^ {0,3}\k<fenceChar>\k<fenceRun>\k<fenceChar>*[\t ]*(?=\n|$)|(?![\s\S])))/.source,
  /(?<indentedCode>^(?: {4}| {0,3}\t)(?![\t ]*(?:[-+*]|\d+[.)])[\t ])[^\n]+)/.source,
  /(?<heading>^ {0,3}#{1,6}(?:[\t ]+[^\n]*|(?=\n|$)))/.source,
  /(?<tag><\/?cp-[\w-]+(?:[^"<>\n]|"[^"\n]*")*(?:>|(?=\n|$)))/.source,
  /(?<link>(?<linkOpen>!?\[)(?<linkLabel>[^\]\n]*)\]\((?<linkPath>[^\n)]*)\))/.source,
  /(?<escape>\\[\x21-\x2f\x3a-\x40\x5b-\x60\x7b-\x7e])/.source,
  /(?<inlineCode>(?<!`)(?<ticks>`+)(?!`)[^\n]*?(?<!`)\k<ticks>(?!`))/.source,
  /(?<underline><u>[^\n]*?<\/u>)/.source,
  /(?<strike>(?<!~)~~(?![\s~])[^\n]+?(?<![\s~])~~(?!~))/.source,
  /(?<emphasis>(?<!\*)(?<stars>\*{1,3})(?![\s*])[^\n]+?(?<![\s*])\k<stars>(?!\*)|(?<![\p{L}\p{N}_])(?<underscores>_{1,3})(?![\s_])[^\n]+?(?<![\s_])\k<underscores>(?![\p{L}\p{N}_]))/.source,
  /(?<rule>^[\t ]*(?:-(?:[\t ]*-){2,}|\*(?:[\t ]*\*){2,}|_(?:[\t ]*_){2,})[\t ]*$)/.source,
  /(?<list>^[\t ]*(?:[-+*]|\d+[.)]|>)(?=[\t ]))/.source,
].join('|'), 'gmu');

export function markdownHighlightTokens(text) {
  const tokens = [];
  let offset = 0;
  for (const match of text.matchAll(markdownSyntax)) {
    if (match.index > offset) tokens.push({ text: text.slice(offset, match.index) });
    const token = match[0];
    const { header, tag, heading, comment, link, linkOpen, linkLabel, linkPath,
      code, indentedCode, inlineCode, ticks, emphasis, stars, underscores, strike, underline, rule, escape } = match.groups;
    if (header || tag) {
      const type = header ? 'header' : 'tag';
      let attributeEnd = 0;
      for (const attribute of token.matchAll(/([\w-]+)=("[^"\n]*"|[^\s>]+)/g)) {
        if (attribute.index > attributeEnd) {
          tokens.push({ type, text: token.slice(attributeEnd, attribute.index) });
        }
        tokens.push({ type: 'attribute', text: `${attribute[1]}=` }, { type: 'value', text: attribute[2] });
        attributeEnd = attribute.index + attribute[0].length;
      }
      if (attributeEnd < token.length) tokens.push({ type, text: token.slice(attributeEnd) });
    } else if (linkOpen === '![') {
      tokens.push({ type: 'image', text: token });
    } else if (link) {
      tokens.push(
        { type: 'syntax', text: linkOpen },
        { type: 'link', text: linkLabel },
        { type: 'syntax', text: '](' },
        { type: 'value', text: linkPath },
        { type: 'syntax', text: ')' },
      );
    } else if (emphasis || strike || underline || inlineCode) {
      const open = stars ?? underscores ?? ticks ?? (strike ? '~~' : '<u>');
      const close = underline ? '</u>' : open;
      tokens.push(
        { type: 'syntax', text: open },
        { type: inlineCode ? 'code' : 'emphasis', text: token.slice(open.length, -close.length) },
        { type: 'syntax', text: close },
      );
    } else {
      const type = heading ? 'heading' : comment ? 'comment' : code || indentedCode ? 'code'
        : escape ? undefined : rule ? 'rule' : 'list';
      tokens.push({ type, text: token });
    }
    offset = match.index + token.length;
  }
  if (offset < text.length) tokens.push({ text: text.slice(offset) });
  return tokens;
}
