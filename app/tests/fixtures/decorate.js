/** A decorate function: "# " headings larger, their mark hidden away from the caret, and ``` fences, carried down the
 * lines in its state, their lines smaller in another face; and "[[name]]" a host's drawing of that name, away from
 * the caret. */
export function decorate(text, caret, state) {
  const fence = text.startsWith("```");
  const inside = !!state?.fenced;
  const next = { fenced: fence ? !inside : inside };
  const whole = { from: 0, to: text.length };
  if (fence || inside) return { spans: [{ ...whole, style: { font: "Source Sans 3", size: 14 } }], state: next };
  const heading = /^#+ /.exec(text);
  const boxes = [...text.matchAll(/\[\[[^\]]*\]\]/g)]
    .filter((m) => caret === null || caret < m.index || caret > m.index + m[0].length)
    .map((m) => ({ from: m.index, to: m.index + m[0].length, style: { box: m[0] } }));
  if (!heading) return { spans: boxes, state: next };
  const near = caret !== null && caret <= heading[0].length;
  const mark = { from: 0, to: heading[0].length, style: near ? { color: "#8a8a8e" } : { hidden: true } };
  return { spans: [{ ...whole, style: { size: 30, weight: 700 } }, mark], state: next };
}
