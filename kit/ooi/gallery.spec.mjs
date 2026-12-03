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
const VIEWS = [
  { value: 'front', label: 'Front', pressed: true },
  { value: 'side', label: 'Side', tip: 'Side view' },
  { value: 'top', label: 'Top' },
]
const OPTIONS = [{ value: 'a', label: 'Comfortable', checked: true }, { value: 'b', label: 'Compact' }, { value: 'c', label: 'Spacious', disabled: true }]

export const pages1 = [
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
    { title: 'Segmented (one trough, the chosen cell raised)', cell: [220, 36], rows: [{ label: 'segmented', props: { type: 'single', variant: 'segmented', size: 'sm', items: VIEWS } }], cols: ON_SECOND },
    { title: 'Segmented, the chosen edge in its own role (an app whose trough edge and chosen edge read as one)', cell: [220, 36], rows: [{ label: 'chosen: foreground', props: { type: 'single', variant: 'segmented', size: 'sm', items: VIEWS, chosen: 'foreground' } }], cols: ON_SECOND },
  ] },
  { id: 'switch', title: 'Switch', component: 'ooi_switch', cell: [136, 28], base: { label: 'Wi-Fi' }, sections: [
    { title: 'States', rows: [{ label: 'off', props: {} }, { label: 'on', props: { checked: true } }], cols: FORM },
    { title: 'A light thumb when off, for a dark ground (offThumb)', rows: [{ label: 'off, foreground', props: { offThumb: 'foreground' } }, { label: 'on', props: { checked: true, offThumb: 'foreground' } }], cols: FORM },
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
    { title: 'Range colour', rows: rows('rangeColor', ['primary', 'foreground', 'mutedForeground'], { value: 40 }), cols: cols('rest', 'focus') },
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
    { title: 'Variants', cell: [360, 200], rows: rows('variant', ['default', 'compact']), cols: [{ label: 'Rest', props: {} }] },
  ] },
]

const MENU = [
  { header: 'My account' },
  { label: 'Profile', value: 'profile', icon: 'user', shortcut: 'Ctrl P' },
  { label: 'Inbox', value: 'inbox', icon: 'inbox', shortcut: 'Ctrl I' },
  { separator: true },
  { label: 'Show toolbar', value: 'toolbar', checked: true },
  { label: 'Delete', value: 'delete', icon: 'trash', destructive: true },
  { label: 'Archive', value: 'archive', disabled: true },
]
const FRUIT = [{ label: 'Apple', value: 'apple' }, { label: 'Banana', value: 'banana' }, { label: 'Blueberry', value: 'blueberry', disabled: true }, { label: 'Cherry', value: 'cherry' }]
const COMMANDS = [
  { header: 'Suggestions' },
  { label: 'Calendar', value: 'calendar', icon: 'file' },
  { label: 'Search emoji', value: 'emoji', icon: 'search' },
  { separator: true },
  { header: 'Settings' },
  { label: 'Profile', value: 'profile', icon: 'user', shortcut: 'Ctrl P' },
  { label: 'Settings', value: 'settings', icon: 'folder', shortcut: 'Ctrl S' },
]
// (a list the app ranks best first: each row names its group in a quiet column, and may say a detail at the right)
const RANKED = [
  { label: 'Undo', value: 'edit.undo', group: 'Edit', shortcut: 'Ctrl+Z' },
  { label: 'Redo', value: 'edit.redo', group: 'Edit', shortcut: 'Ctrl+Shift+Z', disabled: true },
  { label: 'Go to Preview', value: 'workspace.preview', group: 'View', shortcut: 'Ctrl+3' },
  { label: 'Save', value: 'file.save', group: 'File' },
]
const DETAILED = [{ label: 'Sphere', value: 'sphere', detail: 'preview 0.5' }, { label: 'Box', value: 'box', detail: 'saved 1' }, { label: 'Cylinder', value: 'cylinder' }]
const TABS = [{ value: 'account', label: 'Account' }, { value: 'password', label: 'Password' }, { value: 'billing', label: 'Billing', disabled: true }]
const TABS_ICONS = [{ value: 'account', label: 'Account', icon: 'user', tip: 'Account, Ctrl+1' }, { value: 'password', label: 'Password', icon: 'lock', tip: 'Password, Ctrl+2' }, { value: 'billing', label: 'Billing', icon: 'download', tip: 'Billing', disabled: true }]
const FAQ = [
  { value: 'a', title: 'Is it accessible?', content: 'Yes. It follows the WAI-ARIA pattern, with a name, a role and a focus ring in every state.', open: true },
  { value: 'b', title: 'Is it styled?', content: 'It reads the theme tokens, light and dark.' },
  { value: 'c', title: 'Is it animated?', content: 'No: the model has no clock.', disabled: true },
]
const COLUMNS = [{ key: 'invoice', label: 'Invoice', w: 1.2 }, { key: 'status', label: 'Status', w: 1.2 }, { key: 'amount', label: 'Amount', align: 'right' }]
const ROWS = [{ invoice: 'INV001', status: 'Paid', amount: '$250.00' }, { invoice: 'INV002', status: 'Pending', amount: '$150.00' }, { invoice: 'INV003', status: 'Unpaid', amount: '$350.00' }]
const OPEN = { open: true }

export const pages2 = [
  { id: 'tabs', title: 'Tabs', component: 'ooi_tabs', cell: [320, 36], base: { items: TABS, value: 'account', tip: 'Settings' }, sections: [
    { title: 'Variants and states', rows: rows('variant', ['default', 'line']), cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
    { title: 'Icon and tip per tab (default, line)', rows: rows('variant', ['default', 'line'], { items: TABS_ICONS }), cols: cols('rest', 'hover', 'focus') },
    { title: 'Bar: equal tabs centred, a node each (icon, label, own tooltip), itemWidth', rows: [{ label: 'bar', props: { variant: 'bar', items: TABS_ICONS, itemWidth: 96 } }, { label: 'bar, narrow', props: { variant: 'bar', items: TABS_ICONS, itemWidth: 72 } }], cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
  ] },
  { id: 'accordion', title: 'Accordion', component: 'ooi_accordion', cell: [340, 190], base: { items: FAQ, tip: 'Questions' }, sections: [
    { title: 'Types and states', rows: rows('type', ['single', 'multiple']), cols: cols('rest', 'hover', 'focus', 'disabled') },
  ] },
  { id: 'collapsible', title: 'Collapsible', component: 'ooi_collapsible', cell: [300, 100], base: { title: 'Show more options', content: 'Two more settings appear here when it opens.' }, sections: [
    { title: 'States', rows: [{ label: 'closed', props: {} }, { label: 'open', props: { open: true } }], cols: cols('rest', 'hover', 'focus', 'disabled') },
  ] },
  { id: 'table', title: 'Table', component: 'ooi_table', cell: [360, 168], base: { columns: COLUMNS, rows: ROWS, tip: 'Invoices' }, sections: [
    { title: 'Plain and selectable', rows: [{ label: 'plain', props: {} }, { label: 'selectable', props: { selectable: true, selected: 1 } }], cols: cols('rest', 'hover', 'focus') },
  ] },
  { id: 'breadcrumb', title: 'Breadcrumb', component: 'ooi_breadcrumb', cell: [340, 28], base: { items: [{ label: 'Home', cmd: 'go', args: { to: '/' } }, { label: 'Components', cmd: 'go' }, { label: 'Breadcrumb' }], tip: 'Breadcrumb' }, sections: [
    { title: 'States', rows: [{ label: 'path', props: {} }], cols: cols('rest', 'hover', 'focus') },
  ] },
  { id: 'pagination', title: 'Pagination', component: 'ooi_pagination', cell: [360, 36], base: { pages: 10, tip: 'Pages' }, sections: [
    { title: 'Pages and states', rows: [{ label: 'first', props: { page: 1 } }, { label: 'middle', props: { page: 5 } }, { label: 'last', props: { page: 10 } }], cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
  ] },
  { id: 'tooltip', title: 'Tooltip', component: 'ooi_tooltip', cell: [160, 28], base: {}, sections: [
    { title: 'Text and shortcut', rows: [{ label: 'text', props: { text: 'Add to library' } }, { label: 'shortcut', props: { text: 'Save', shortcut: 'Ctrl S' } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'menu', title: 'Menu (dropdown and context content)', component: 'ooi_menu', cell: [240, 212], base: { items: MENU, kind: 'menu', tip: 'Account' }, sections: [
    { title: 'Rest, pointer, keyboard', rows: [{ label: 'menu', props: {} }], cols: [{ label: 'Rest', props: {} }, { label: 'Hover', props: { force: 'hover', current: 1 } }, { label: 'Focus', props: { force: 'focus', current: 4 } }] },
  ] },
  { id: 'select-list', title: 'Select list', component: 'ooi_select_list', cell: [200, 140], base: { items: FRUIT, kind: 'listbox', value: 'banana', tip: 'Fruit' }, sections: [
    { title: 'Rest, pointer, keyboard', rows: [{ label: 'list', props: {} }], cols: [{ label: 'Rest', props: {} }, { label: 'Hover', props: { force: 'hover', current: 0 } }, { label: 'Focus', props: { force: 'focus', current: 3 } }] },
    { title: 'A detail at the right, before the check', rows: [{ label: 'detail', props: { items: DETAILED, value: 'box' } }], cols: [{ label: 'Rest', props: {} }, { label: 'Focus', props: { force: 'focus', current: 0 } }] },
  ] },
  { id: 'select', title: 'Select', component: 'ooi_select', cell: [200, 36], base: { items: FRUIT, label: 'Fruit' }, sections: [
    { title: 'Closed', rows: [{ label: 'placeholder', props: { placeholder: 'Pick a fruit' } }, { label: 'chosen', props: { value: 'banana' } }], cols: cols('rest', 'hover', 'focus', 'disabled', 'invalid') },
    { title: 'Sizes', rows: rows('size', ['sm', 'default', 'lg'], { value: 'apple' }), cols: cols('rest') },
    { title: 'Open (the list is an overlay child)', cell: [200, 36], rowH: 180, rows: [{ label: 'open', props: { open: true, value: 'banana', current: 1 } }], cols: cols('rest') },
  ] },
  { id: 'dropdown-menu', title: 'Dropdown Menu', component: 'ooi_dropdown_menu', cell: [140, 36], base: { label: 'Open menu', items: MENU, iconEnd: 'chevronDown' }, sections: [
    { title: 'Trigger states', rows: [{ label: 'outline', props: { variant: 'outline' } }], cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
    { title: 'Trigger variants and sizes', rows: [...rows('variant', ['default', 'secondary', 'ghost', 'destructive', 'link']), ...rows('size', ['xs', 'sm', 'default', 'lg', 'icon', 'icon-xs', 'icon-sm', 'icon-lg'], { variant: 'secondary' })], cols: [{ label: 'Rest', props: {} }] },
    { title: 'Open', cell: [140, 36], rowH: 230, rows: [{ label: 'open', props: OPEN }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'context-menu', title: 'Context Menu', component: 'ooi_context_menu', cell: [320, 240], base: { items: MENU }, sections: [
    { title: 'States', rows: [{ label: 'area', props: {} }], cols: [{ label: 'Rest', props: {} }, { label: 'Open at the pointer', props: { open: true, mx: 60, my: 36 } }, { label: 'Disabled', props: { disabled: true } }] },
  ] },
  { id: 'popover', title: 'Popover', component: 'ooi_popover', cell: [140, 36], base: { label: 'Dimensions', title: 'Dimensions', body: 'Set the dimensions for the layer.', panelHeight: 96 }, sections: [
    { title: 'Trigger states', rows: [{ label: 'outline', props: { variant: 'outline' } }], cols: cols('rest', 'hover', 'pressed', 'focus', 'disabled') },
    { title: 'Trigger variants and sizes', rows: [...rows('variant', ['default', 'secondary', 'ghost', 'destructive', 'link']), ...rows('size', ['xs', 'sm', 'default', 'lg', 'icon', 'icon-xs', 'icon-sm', 'icon-lg'], { variant: 'secondary', icon: 'plus', tip: 'Dimensions' })], cols: [{ label: 'Rest', props: {} }] },
    { title: 'Open', cell: [140, 36], rowH: 160, rows: [{ label: 'open', props: OPEN }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'popover-panel', title: 'Popover panel', component: 'ooi_popover_panel', cell: [288, 110], base: { title: 'Dimensions', body: 'Set the dimensions for the layer, then press Enter.' }, sections: [
    { title: 'Panel', rows: [{ label: 'panel', props: {} }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'dialog', title: 'Dialog', component: 'ooi_dialog', cell: [560, 300], base: { title: 'Edit profile', description: 'Make changes to your profile here. Click save when you are done.', confirmLabel: 'Save changes' }, sections: [
    { title: 'Default and without a close button', rows: [{ label: 'default', props: { confirmVariant: 'default' } }, { label: 'no close', props: { confirmVariant: 'destructive', closeButton: false } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'alert-dialog', title: 'Alert Dialog', component: 'ooi_alert_dialog', cell: [560, 300], base: { title: 'Are you absolutely sure?', description: 'This action cannot be undone. This will permanently delete your account.', confirmLabel: 'Delete account' }, sections: [
    { title: 'Destructive and plain', rows: rows('confirmVariant', ['destructive', 'default']), cols: [{ label: 'Rest', props: {} }] },
    { title: 'Cancel as the primary (the safe default of a destructive question)', rows: rows('cancelVariant', ['default', 'outline'], { confirmLabel: 'Delete' }), cols: [{ label: 'Rest', props: {} }] },
    { title: 'A third action', rows: [{ label: 'Don\u2019t Save', props: { title: 'Save the changes?', description: 'Your changes are lost if you do not save them.', confirmLabel: 'Save', confirmVariant: 'default', altLabel: 'Don\u2019t Save', altCmd: 'discard' } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'sheet', title: 'Sheet', component: 'ooi_sheet', cell: [560, 300], base: { title: 'Edit profile', description: 'Make changes to your profile here.', confirmLabel: 'Save changes', size: 280 }, sections: [
    { title: 'Sides', rows: rows('side', ['right', 'left', 'top', 'bottom'], { confirmVariant: 'default' }), cols: [{ label: 'Rest', props: {} }] },
    { title: 'A destructive confirm', rows: [{ label: 'destructive', props: { side: 'right', confirmVariant: 'destructive' } }], cols: [{ label: 'Rest', props: {} }] },
  ] },
  { id: 'command', title: 'Command', component: 'ooi_command', cell: [480, 300], base: { items: COMMANDS, tip: 'Command menu' }, sections: [
    { title: 'Empty field, filtered, nothing found', rows: [{ label: 'all', props: {} }, { label: 'query "set"', props: { query: 'set' } }, { label: 'no match', props: { query: 'zzz' } }], cols: [{ label: 'Rest', props: {} }, { label: 'Hover', props: { force: 'hover', current: 1 } }, { label: 'Focus', props: { force: 'focus', current: 5 } }] },
    { title: 'Ranked by the app: a group column, shortcuts, a disabled row', rows: [{ label: 'group', props: { items: RANKED } }], cols: [{ label: 'Rest', props: {} }, { label: 'Focus', props: { force: 'focus', current: 2 } }] },
    { title: 'A leading bar on the chosen row (bar: a colour role)', rows: [{ label: 'bar: foreground', props: { items: RANKED, bar: 'foreground' } }], cols: [{ label: 'Rest', props: {} }, { label: 'Focus', props: { force: 'focus', current: 2 } }] },
  ] },
]

export const pages = [...pages1, ...pages2]
