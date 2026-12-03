// The gallery's pages as data: each component, its sections (rows of variants, columns of states) and the props that make each cell.
// build.mjs turns it into one root component per page (ooi_gallery_<id>) and the shell that lists them; tests/ooi.test.mjs holds it to
// every state a component declares. A cell is the component at `cell` size with `base`, then its row's props, then its column's.

const STATES = {
  rest: ['Rest', {}],
  hover: ['Hover', { force: 'hover' }],
  pressed: ['Pressed', { force: 'pressed' }],
  focus: ['Focus', { force: 'focus' }],
  disabled: ['Disabled', { disabled: true }],
  invalid: ['Invalid', { invalid: true }],
  loading: ['Loading', { loading: true }],
}
const cols = (...names) => names.map(n => ({ label: STATES[n][0], props: STATES[n][1] }))
const rows = (key, values, extra = {}) => values.map(v => ({ label: String(v), props: { [key]: v, ...extra } }))
// (a group's hover and pressed fall on its second cell, so they differ from the pressed first one)
const ON_SECOND = cols('rest', 'hover', 'pressed', 'focus', 'disabled').map(c => (c.props.force === 'hover' || c.props.force === 'pressed' ? { ...c, props: { ...c.props, current: 1 } } : c))
const FORM = cols('rest', 'hover', 'pressed', 'focus', 'disabled', 'invalid')
const SIZES = ['xs', 'sm', 'default', 'lg']
const ICON_SIZES = ['icon-xs', 'icon-sm', 'icon', 'icon-lg']
const TOGGLES = [
  { value: 'bold', icon: 'bold', tip: 'Bold', pressed: true },
  { value: 'italic', icon: 'italic', tip: 'Italic' },
  { value: 'underline', icon: 'underline', tip: 'Underline' },
]
const OPTIONS = [{ value: 'a', label: 'Comfortable', checked: true }, { value: 'b', label: 'Compact' }, { value: 'c', label: 'Spacious', disabled: true }]

export const pages = [
  { id: 'button', title: 'Button', component: 'ooi_button', cell: [112, 36], base: { label: 'Button' }, sections: [
    { title: 'Variants and states', rows: rows('variant', ['default', 'secondary', 'outline', 'ghost', 'destructive', 'link']), cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled', 'loading', 'invalid') },
    { title: 'Sizes and icon slots', rows: rows('size', SIZES, { variant: 'secondary' }), cols: [{ label: 'Label', props: {} }, { label: 'Icon before', props: { icon: 'mail' } }, { label: 'Icon after', props: { iconEnd: 'arrowRight' } }] },
    { title: 'Icon-only (needs tip)', cell: [48, 36], rows: rows('size', ICON_SIZES, { variant: 'outline', icon: 'plus', tip: 'Add' }), cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
  ] },
  { id: 'toggle', title: 'Toggle', component: 'ooi_toggle', cell: [112, 36], base: { label: 'Italic', icon: 'italic' }, sections: [
    { title: 'Variants and states', rows: rows('variant', ['default', 'outline']), cols: [...cols('rest', 'hover', 'pressed', 'focus'), { label: 'On', props: { pressed: true } }, ...cols('disabled', 'invalid')] },
    { title: 'Sizes', rows: rows('size', SIZES, { variant: 'outline' }), cols: [{ label: 'Off', props: {} }, { label: 'On', props: { pressed: true } }] },
    { title: 'Icon-only (needs tip)', cell: [48, 36], rows: rows('size', ICON_SIZES, { variant: 'outline', icon: 'bold', tip: 'Bold' }), cols: [{ label: 'Off', props: {} }, { label: 'On', props: { pressed: true } }] },
  ] },
  { id: 'toggle-group', title: 'Toggle Group', component: 'ooi_toggle_group', cell: [180, 36], base: { items: TOGGLES, size: 'icon', type: 'multiple', tip: 'Text style' }, sections: [
    { title: 'Variants and states', rows: rows('variant', ['default', 'outline']), cols: ON_SECOND },
    { title: 'Sizes', rows: rows('size', [...SIZES, ...ICON_SIZES], { variant: 'outline' }), cols: cols('rest') },
    { title: 'Single choice', rows: [{ label: 'single', props: { type: 'single', variant: 'outline' } }], cols: cols('rest', 'focus') },
  ] },
  { id: 'switch', title: 'Switch', component: 'ooi_switch', cell: [136, 28], base: { label: 'Wi-Fi' }, sections: [
    { title: 'States', rows: [{ label: 'off', props: {} }, { label: 'on', props: { checked: true } }], cols: FORM },
  ] },
  { id: 'checkbox', title: 'Checkbox', component: 'ooi_checkbox', cell: [136, 28], base: { label: 'Accept' }, sections: [
    { title: 'States', rows: [{ label: 'unchecked', props: {} }, { label: 'checked', props: { checked: true } }, { label: 'indeterminate', props: { checked: null } }], cols: FORM },
  ] },
  { id: 'radio', title: 'Radio', component: 'ooi_radio', cell: [136, 28], base: { label: 'Option' }, sections: [
    { title: 'States', rows: [{ label: 'unchecked', props: {} }, { label: 'checked', props: { checked: true } }], cols: FORM },
  ] },
  { id: 'radio-group', title: 'Radio Group', component: 'ooi_radio_group', cell: [180, 96], base: { items: OPTIONS, tip: 'Density' }, sections: [
    { title: 'States', rows: [{ label: 'group', props: {} }], cols: [...ON_SECOND, ...cols('invalid')] },
  ] },
  { id: 'input', title: 'Input', component: 'ooi_input', cell: [200, 36], base: { label: 'Name' }, sections: [
    { title: 'Content and states', rows: [{ label: 'placeholder', props: { placeholder: 'Your name' } }, { label: 'value', props: { value: 'Ada Lovelace' } }, { label: 'icon', props: { icon: 'search', placeholder: 'Search' } }], cols: cols('rest', 'hover', 'focus', 'disabled', 'invalid') },
    { title: 'Sizes', rows: rows('size', ['sm', 'default', 'lg'], { placeholder: 'Your name' }), cols: cols('rest') },
  ] },
  { id: 'textarea', title: 'Textarea', component: 'ooi_textarea', cell: [200, 80], base: { label: 'Message' }, sections: [
    { title: 'Content and states', rows: [{ label: 'placeholder', props: { placeholder: 'Write a message' } }, { label: 'value', props: { value: 'Two lines of text,\nthe second one here.' } }], cols: cols('rest', 'hover', 'focus', 'disabled', 'invalid') },
  ] },
  { id: 'slider', title: 'Slider', component: 'ooi_slider', cell: [176, 28], base: { label: 'Volume' }, sections: [
    { title: 'States', rows: [{ label: '0', props: { value: 0 } }, { label: '40', props: { value: 40 } }, { label: '100', props: { value: 100 } }], cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
  ] },
  { id: 'label', title: 'Label', component: 'ooi_label', cell: [120, 20], base: { text: 'Email address' }, sections: [
    { title: 'States', rows: [{ label: 'plain', props: {} }, { label: 'required', props: { required: true } }], cols: cols('rest', 'disabled') },
  ] },
  { id: 'badge', title: 'Badge', component: 'ooi_badge', cell: [72, 22], base: { label: 'Badge' }, sections: [
    { title: 'Variants', rows: rows('variant', ['default', 'secondary', 'destructive', 'outline']), cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'separator', title: 'Separator', component: 'ooi_separator', cell: [120, 24], base: {}, sections: [
    { title: 'Orientation', rows: rows('orientation', ['horizontal', 'vertical']), cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'kbd', title: 'Kbd', component: 'ooi_kbd', cell: [48, 20], base: {}, sections: [
    { title: 'Keys', rows: [{ label: 'keys', props: {} }], cols: ['Ctrl', 'K', 'Esc', 'Enter'].map(k => ({ label: k, props: { label: k } })) },
  ] },
  { id: 'spinner', title: 'Spinner', component: 'ooi_spinner', cell: [40, 40], base: {}, sections: [
    { title: 'Sizes at a few phases', rows: rows('size', ['sm', 'default', 'lg']), cols: [0, 0.25, 0.5, 0.75].map(p => ({ label: `phase ${p}`, props: { phase: p } })) },
  ] },
  { id: 'progress', title: 'Progress', component: 'ooi_progress', cell: [160, 24], base: { label: 'Upload' }, sections: [
    { title: 'Values', rows: [{ label: '0', props: { value: 0 } }, { label: '40', props: { value: 40 } }, { label: '100', props: { value: 100 } }, { label: 'indeterminate', props: { indeterminate: true, phase: 0.5 } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'skeleton', title: 'Skeleton', component: 'ooi_skeleton', cell: [160, 16], base: {}, sections: [
    { title: 'Shapes', rows: [{ label: 'line', props: {} }, { label: 'pulse 0.5', props: { pulse: 0.5 } }], cols: [{ label: 'Rest', props: {} }] },
    { title: 'Circle', cell: [32, 32], rows: [{ label: 'circle', props: { circle: true } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'avatar', title: 'Avatar', component: 'ooi_avatar', cell: [48, 48], base: { fallback: 'AL', name: 'Ada Lovelace' }, sections: [
    { title: 'Sizes (fallback initials)', rows: rows('size', ['sm', 'default', 'lg']), cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'card', title: 'Card', component: 'ooi_card', cell: [300, 100], base: { title: 'Notifications', description: 'You have 3 unread messages.' }, sections: [
    { title: 'Header only', rows: [{ label: 'card', props: {} }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'card-demo', title: 'Card composed', component: 'ooi_card_demo', cell: [360, 264], base: {}, sections: [
    { title: 'extends ooi_card with its own children', rows: [{ label: 'demo', props: {} }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'alert', title: 'Alert', component: 'ooi_alert', cell: [380, 72], base: { title: 'Heads up', description: 'You can add components with the ooi kit.' }, sections: [
    { title: 'Variants', rows: [{ label: 'default', props: { variant: 'default', icon: 'info' } }, { label: 'destructive', props: { variant: 'destructive', icon: 'circleAlert', title: 'Something went wrong', description: 'Your session has expired. Sign in again.' } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'empty', title: 'Empty', component: 'ooi_empty', cell: [360, 200], base: { title: 'No projects yet', description: 'Create a project to get started.' }, sections: [
    { title: 'Empty', rows: [{ label: 'empty', props: {} }], cols: [{ label: 'Rest', props: {} }] },
  ] },
]
