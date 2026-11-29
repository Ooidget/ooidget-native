/** A module an application calls: parse(text) gives a line's block each - a "# " heading, or a paragraph of text and
 * `code` children, their ranges in UTF-16 units. hoard() takes memory until a call has none left. */
const children = (line, at) =>
  [...line.matchAll(/`[^`]*`|[^`]+|`/g)].map((m) => ({
    type: m[0].length > 1 && m[0].startsWith("`") ? "code" : "text",
    from: at + m.index,
    to: at + m.index + m[0].length,
  }));

export function parse(text) {
  const blocks = [];
  let at = 0;
  for (const line of text.split("\n")) {
    const heading = /^(#+) /.exec(line);
    if (heading) blocks.push({ type: "heading", level: heading[1].length });
    else if (line) blocks.push({ type: "paragraph", children: children(line, at) });
    at += line.length + 1;
  }
  return { blocks };
}

export function hoard() {
  const kept = [];
  for (;;) kept.push(new Array(1 << 20).fill(kept.length));
}
