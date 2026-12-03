// Turns gallery.spec.mjs into the gallery's components: one page root per component (ooi_gallery_<id>), every state of it in a grid,
// and the shell (ooi_gallery) that lists them, whose state `page` picks one. All drawn from the real components.
const LEFT = 24, LABEL_W = 112, GAP = 16, TOP = 24, TITLE_H = 36, SECTION_H = 32, HEAD_H = 20, ROW_GAP = 16, NAV_W = 424, NAV_COL = 208

const text = (name, value, frame, kind, color, align = 'left') => ({
  name, text: JSON.stringify(value), frame, size: `{type.${kind === 'heading' ? 'heading' : 'caption'}}`, weight: `{type.${kind === 'caption' ? 'regular' : 'semibold'}}`,
  font: '{font.sans}', color: `{color.${color}}`, align,
})
const cellOf = (section, page) => section.cell ?? page.cell
const PITCH_MIN = 72   // (a column header needs room even over a narrow cell)
const pitch = (cell) => Math.max(cell[0], PITCH_MIN) + GAP

/** One section's cells and captions, starting at `top`; returns them and the next top. */
function section(page, sec, top) {
  const [cw, ch] = cellOf(sec, page), layers = [], children = []
  layers.push(text('section', sec.title, { l: LEFT, t: top, w: 480, h: 20 }, 'caption', 'foreground'))
  layers[0].weight = '{type.semibold}'
  let y = top + SECTION_H
  sec.cols.forEach((c, i) => layers.push(text('column', c.label, { l: LEFT + LABEL_W + i * pitch([cw]), t: y, w: Math.max(cw, PITCH_MIN), h: HEAD_H }, 'caption', 'mutedForeground')))
  y += HEAD_H
  for (const row of sec.rows) {
    layers.push(text('row', row.label, { l: LEFT, t: y + (ch - 16) / 2, w: LABEL_W - 8, h: 16 }, 'caption', 'mutedForeground'))
    sec.cols.forEach((c, i) => children.push({ use: page.component, frame: { l: LEFT + LABEL_W + i * pitch([cw]), t: y, w: cw, h: ch }, props: { ...page.base, ...row.props, ...c.props } }))
    y += (sec.rowH ?? ch) + ROW_GAP   // (a row of overlays is taller than its cells: the overlay is drawn past the frame)
  }
  return { layers, children, next: y + ROW_GAP }
}

/** The page root of one component. */
export function pageOf(page) {
  const layers = [{ name: 'page', shape: 'rect', frame: { l: 0, t: 0, r: 0, b: 0 }, effects: [{ type: 'fill', color: '{color.background}' }] },
    text('title', page.title, { l: LEFT, t: TOP, w: 480, h: 28 }, 'heading', 'foreground')]
  const children = []
  let top = TOP + TITLE_H
  let width = 0
  for (const sec of page.sections) {
    const part = section(page, sec, top)
    layers.push(...part.layers); children.push(...part.children); top = part.next
    width = Math.max(width, LEFT + LABEL_W + sec.cols.length * pitch(cellOf(sec, page)) + LEFT)
  }
  return { about: `Every state of ${page.component}, drawn by the real component (generated from gallery.spec.mjs).`, folder: 'ooi gallery',
    widget: { size: [width, top], fit: 'fill', state: {}, layers, children } }
}

/** The shell: a navigation column of buttons (the current page's secondary) and the page beside it. */
export function shellOf(pages) {
  const children = [], layers = [
    { name: 'page', shape: 'rect', frame: { l: 0, t: 0, r: 0, b: 0 }, effects: [{ type: 'fill', color: '{color.background}' }] },
    { name: 'nav', shape: 'rect', frame: { l: 0, t: 0, w: NAV_W, b: 0 }, effects: [{ type: 'fill', color: '{color.card}' }] },
    { name: 'rule', shape: 'rect', frame: { l: NAV_W - 1, t: 0, w: 1, b: 0 }, effects: [{ type: 'fill', color: '{color.border}' }] },
    text('brand', 'ooi', { l: 16, t: 16, w: 160, h: 24 }, 'heading', 'foreground')]
  const perColumn = Math.ceil(pages.length / 2)
  pages.forEach((p, i) => {
    const frame = { l: 8 + Math.floor(i / perColumn) * NAV_COL, t: 52 + (i % perColumn) * 30, w: NAV_COL - 16, h: 28 }
    for (const current of [false, true])
      children.push({ use: 'ooi_button', frame, when: `${current ? '' : '!'}(s.page === '${p.id}')`, props: { label: p.title, size: 'xs', variant: current ? 'secondary' : 'ghost', cmd: 'gallery.page', args: { page: p.id } } })
    children.push({ use: `ooi_gallery_${p.id}`, frame: { l: NAV_W, t: 0, r: 0, b: 0 }, when: `s.page === '${p.id}'` })
  })
  return { about: 'The ooi gallery: a page per component in its own navigation; state page picks the one shown (the app sets it from the gallery.page command).', folder: 'ooi gallery',
    interface: { props: { page: { type: 'string', enum: pages.map(p => p.id) } }, events: { 'gallery.page': { description: 'A navigation button: { page }.' } } },
    widget: { size: [1600, 900], fit: 'fill', state: { page: pages[0].id }, role: 'application', label: "'ooi gallery'", layers, children } }
}

/** Every generated component by name. */
export function galleryOf(pages) {
  return { ooi_gallery: shellOf(pages), ...Object.fromEntries(pages.map(p => [`ooi_gallery_${p.id}`, pageOf(p)])) }
}
