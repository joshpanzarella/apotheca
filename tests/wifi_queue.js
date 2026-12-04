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
const entry = code + '\n' + queueDecl + '\n' + block('function pageTo(') + '\n' + block('function follow(') + '\n' + block('function add(') + '\n' + block('function sendPlan(') + '\n' + stubs;
const {note, add, sendPlan, queue, pageTo, follow} = new Function('document', entry + '\nreturn {note, add, sendPlan, queue, pageTo, follow};')(document);
const runBody = block('async function run(');
if (!/job\.n\.state\.textContent = 'sending';\n\s*follow\(job\.n\.li\);/.test(runBody)) { console.error('FAIL run() does not follow the row it starts sending'); process.exit(1); }
if (!/busy = false; following = null;/.test(runBody)) { console.error('FAIL run() does not let go of the followed row at its end'); process.exit(1); }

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

// ---- the list follows the row sending now (pageTo, follow) ----
const V = {top: 100, bottom: 400, scroll: 0}; // a list 300 px tall, 100 px down the screen
check(pageTo(V, {top: 130, bottom: 160}, null) === null, 'pageTo: a row in view leaves the list');
check(pageTo(V, {top: 400, bottom: 430}, {top: 370, bottom: 400}) === 400 - 100, 'pageTo: past the bottom, the next set comes up with it at the top');
check(pageTo(V, {top: 390, bottom: 420}, {top: 360, bottom: 390}) === 290, 'pageTo: a row cut by the bottom counts as gone past');
check(pageTo({top: 100, bottom: 400, scroll: 600}, {top: 40, bottom: 70}, null) === 540, 'pageTo: above the top (the start), it comes back');
check(pageTo(V, {top: 900, bottom: 930}, {top: 870, bottom: 900}) === null, 'pageTo: the one before out of sight below: the player is looking elsewhere');
check(pageTo(V, {top: 900, bottom: 930}, {top: 60, bottom: 90}) === null, 'pageTo: the one before out of sight above: left alone too');
check(pageTo(V, {top: 900, bottom: 930}, {top: 80, bottom: 110}) === 800, 'pageTo: the one before half in view still counts as followed');
check(pageTo({top: 100, bottom: 400, scroll: 0}, {top: 40, bottom: 70}, null) === 0, 'pageTo: never above the top');

// A browser's list of 25 rows of 30 px, 10 in view; scrollTop clamps as a browser's does.
const R = 30, N = 25, H = 300;
log.clientHeight = H; log.scrollHeight = N * R; let st = 0;
Object.defineProperty(log, 'scrollTop', {get: () => st, set: v => { st = Math.max(0, Math.min(N * R - H, v)); }});
log.getBoundingClientRect = () => ({top: 100, bottom: 100 + H});
const rows = Array.from({length: N}, (_, i) => ({isConnected: true, getBoundingClientRect: () => ({top: 100 + i * R - st, bottom: 100 + (i + 1) * R - st})}));
const jumps = [];
for (let i = 0; i < 15; i++) { const before = st; follow(rows[i]); if (st != before) jumps.push(i + '@' + st); }
check(JSON.stringify(jumps) == JSON.stringify(['10@300']), 'follow: the list stays while the first ten go green, then jumps once to the next ten :: ' + JSON.stringify(jumps));
follow(rows[15]); follow(rows[16]);
check(st == 300, 'follow: the next set stays put while it fills');
st = 0; // the player scrolls back to the top to look
follow(rows[17]); follow(rows[18]);
check(st == 0, 'follow: once the player scrolled away, the list is left where they put it');
st = 400; follow(rows[19]); follow(rows[20]); follow(rows[21]);
check(st == 400, 'follow: rows in view after they scroll back: nothing moves');
follow(rows[24]);
check(st == N * R - H, 'follow: following again, the last set comes up (clamped at the end)');
st = 0; follow(rows[24]);
check(st == 0, 'follow: a folder\'s one row sending its next file does not pull the list back');
st = 0; follow(rows[3]); rows[3].isConnected = false; rows[3].getBoundingClientRect = () => ({top: 0, bottom: 0}); // CLEAR took it, as a browser reads a row gone
follow(rows[12]);
check(st == 360, 'follow: a row the list no longer has is not taken for the player scrolling away');
log.scrollHeight = H; st = 0; follow(rows[2]); follow(rows[20]);
check(st == 0, 'follow: a list that does not scroll is not moved');

if (!failures) console.log('PASS activity log order (7 checks), follow (16 checks) + page script parses');
process.exit(failures ? 1 : 0);
