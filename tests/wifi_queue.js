// The activity log's order: files waiting to send read top-down in send order (the one sending
// now on top), while plain notes still jump to the very top. Run by ctest where node exists:
// node tests/wifi_queue.js app/transfer.cpp (drives the real add/sendPlan, with a fake of the DOM they touch).
const fs = require('fs');
const vm = require('vm');
const src = fs.readFileSync(process.argv[2], 'utf8');

// The whole page script still parses (compile only: nothing in it runs here).
const scriptStart = src.indexOf('<script>@@FONT@@');
const scriptEnd = src.indexOf('</script></body></html>');
if (scriptStart < 0 || scriptEnd <= scriptStart) { console.error('FAIL page script not found'); process.exit(2); }
try {
  new vm.Script(src.slice(scriptStart + '<script>@@FONT@@'.length, scriptEnd), {filename: 'transfer-page.js'});
} catch (e) { console.error('FAIL page script does not parse: ' + e.message); process.exit(1); }

// The real one-line $ and el, and the note/queued blocks by brace matching (no line numbers kept).
const lines = src.split('\n');
const dollar = lines.find(l => l.startsWith('const $ = id =>'));
const ell = lines.find(l => l.startsWith('function el('));
const block = head => {
  const from = lines.findIndex(l => l.startsWith(head));
  let depth = 0, i = from;
  for (; i < lines.length; i++) { for (const c of lines[i]) { if (c == '{') depth++; if (c == '}') depth--; } if (depth == 0) break; }
  return lines.slice(from, i + 1).join('\n');
};
if (!dollar || !ell) { console.error('FAIL $ or el not found'); process.exit(2); }
const code = dollar + '\n' + ell + '\n' + block('function note(') + '\n' + block('function queued(');

// A fake DOM with just what note()/queued() touch (children, classList, prepend/after-as-a-move).
const mkEl = () => ({
  cls: '', text: '', kids: [], parent: null, style: {},
  set className(v) { this.cls = v; }, get className() { return this.cls; },
  classList: null,
  append(...ks) { for (const k of ks) { k.parent = this; this.kids.push(k); } },
  prepend(k) { k.parent = this; this.kids.unshift(k); },
  after(k) { k.parent.kids.splice(k.parent.kids.indexOf(k), 1); k.parent = this.parent; this.parent.kids.splice(this.parent.kids.indexOf(this) + 1, 0, k); },
  set textContent(v) { this.text = v; }, get textContent() { return this.text; },
  get children() { return this.kids; },
});
const hook = e => { e.classList = {contains: c => e.cls.split(' ').includes(c), remove: () => {}, add: () => {}}; return e; };
const log = hook(mkEl());
const document = {createElement: () => hook(mkEl()), getElementById: id => id == 'log' ? log : hook(mkEl())};
const queueDecl = lines.find(l => l.startsWith('const queue = []'));
if (!queueDecl) { console.error('FAIL send queue not found'); process.exit(2); }
const stubs = 'function run() {}\nfunction urlOf() { return ""; }\nconst made = new Set();\n';
const entry = code + '\n' + queueDecl + '\n' + block('function add(') + '\n' + block('function sendPlan(') + '\n' + stubs;
const {note, add, sendPlan, queue} = new Function('document', entry + '\nreturn {note, add, sendPlan, queue};')(document);

const order = () => log.kids.map(li => li.kids[0].text + '/' + li.cls);
let failures = 0;
const check = (cond, what) => { if (!cond) { console.error('FAIL ' + what + ' :: ' + JSON.stringify(order())); failures++; } };

note('old.wav', 'saved', 'ok');
add('f1.wav', '/u/f1', {}, false); // the real entries a batch goes through
add('f2.wav', '/u/f2', {}, false);
add('f3.wav', '/u/f3', {}, false);
check(JSON.stringify(order()) == JSON.stringify(['f1.wav/busy', 'f2.wav/busy', 'f3.wav/busy', 'old.wav/ok']), 'a batch reads top-down in send order, above history');
check(queue.length == 3, 'all three queued to send');
queue[0].n.li.className = 'ok'; queue[0].n.state.textContent = 'saved'; // as run() leaves a finished file
check(order()[0] == 'f1.wav/ok' && order()[1] == 'f2.wav/busy', 'a finished row stays, the next sending row follows it');
add('f4.wav', '/u/f4', {}, false);
check(JSON.stringify(order().slice(0, 5)) == JSON.stringify(['f1.wav/ok', 'f2.wav/busy', 'f3.wav/busy', 'f4.wav/busy', 'old.wav/ok']), 'a late file lands under the waiting rows');
sendPlan({jobs: [{to: 'P/a.wav', file: {}, folder: 'P'}, {to: 'P/b.wav', file: {}}], bytes: 200}, 'folder P');
check(order()[4] == 'folder P/busy', 'a folder plan queues under the waiting files');
check(queue.length == 6, 'the folder plan queued its files');
note('the handheld', 'no answer', 'no');
check(order()[0] == 'the handheld/no', 'a plain note still jumps to the very top');
if (!failures) console.log('PASS activity log order (7 checks) + page script parses');
process.exit(failures ? 1 : 0);
