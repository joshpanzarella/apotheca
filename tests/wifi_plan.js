// planFolders on the job-3 table: a dropped folder keeps its shape here.
// Run by ctest where node exists: node tests/wifi_plan.js app/transfer.cpp
// (the pure block between plan-folders.js and end plan-folders.js).
const fs = require('fs');
const src = fs.readFileSync(process.argv[2], 'utf8');
const start = src.indexOf('// plan-folders.js:');
const end = src.indexOf('// end plan-folders.js');
if (start < 0 || end <= start) { console.error('FAIL plan-folders.js block not found'); process.exit(2); }
const {planFolders, subPrefix} = new Function(src.slice(start, end) + '; return {planFolders, subPrefix};')();

let failures = 0;
const check = (cond, what) => { if (!cond) { console.error('FAIL ' + what); failures++; } };
const entry = (path, size) => ({file: {size: size || 100}, path});
const tos = p => p.jobs.map(j => j.to).sort();
const same = (a, b) => a.length == b.length && a.every((v, i) => v == b[i]);

// JupiPoly/ into UNSORTED, MULTISAMPLES, MULTISAMPLES/Other.
const jupi = [entry('JupiPoly/a.wav'), entry('JupiPoly/b.wav')];
check(same(tos(planFolders(jupi, '', [])), ['JupiPoly/a.wav', 'JupiPoly/b.wav']), 'one folder, UNSORTED: as today');
check(same(tos(planFolders(jupi, 'MULTISAMPLES', [])), ['MULTISAMPLES/JupiPoly/a.wav', 'MULTISAMPLES/JupiPoly/b.wav']), 'one folder into MULTISAMPLES');
check(same(tos(planFolders(jupi, 'MULTISAMPLES/Other', [])), ['MULTISAMPLES/JupiPoly/a.wav', 'MULTISAMPLES/JupiPoly/b.wav']), 'one folder into MULTISAMPLES/Other: beside Other, never mixed in');
// Two folders keep both, whatever is chosen.
const two = [entry('MULTISAMPLES/JupiPoly/a.wav')];
check(same(tos(planFolders(two, '', [])), ['MULTISAMPLES/JupiPoly/a.wav']), 'two folders, UNSORTED: both kept');
check(same(tos(planFolders(two, 'OTHER', [])), ['MULTISAMPLES/JupiPoly/a.wav']), 'two folders: the destination steers nothing structured');
// Three and four flatten the rest into the second with spaces.
check(same(tos(planFolders([entry('Pack/Keys/Poly/a.wav')], '', [])), ['Pack/Keys Poly/a.wav']), 'three folders flatten');
check(same(tos(planFolders([entry('Pack/Keys/Poly/a.wav')], 'M', [])), ['Pack/Keys Poly/a.wav']), 'three folders flatten whatever is chosen');
check(same(tos(planFolders([entry('A/B/C/D/a.wav')], '', [])), ['A/B C D/a.wav']), 'four folders flatten');
// Loose files go where RECORDINGS GO IN says, two deep too.
check(same(tos(planFolders([entry('a.wav')], 'M/O', [])), ['M/O/a.wav']), 'loose files into a second-level folder');
// A landing taken already in this plan gets a number; landing on the card merges.
check(same(tos(planFolders([entry('Kicks/a.wav'), entry('kicks/b.wav')], '', [])), ['Kicks/a.wav', 'kicks 2/b.wav']), 'same landing twice: numbered');
check(planFolders(jupi, '', []).replaces == 0, 'nothing taken the place of nothing');
check(planFolders(jupi, '', ['JupiPoly/a.wav']).replaces == 1, 'a landing on the card merges: replaces counted');
// Names are made to fit: folders 24 letters, the whole name 63.
const long = planFolders([entry('abcdefghijklmnopqrstuvwxyz0123456789/a.wav')], '', []);
check(same(tos(long), [long.jobs[0].to]) && long.jobs[0].to.split('/')[0].length == 24, 'a long folder fitted to 24');
const deep = planFolders([entry('123456789012345678901234/123456789012345678901234/abcdefghijklmnopqrstuvwxyz0123456789.wav')], '', []);
check(deep.tight && deep.jobs[0].to.replace(/\.wav$/, '').length <= 63, 'long folders leave less: the whole name in 63');
// What is not sent: not .wav, Apple's doubles, over 30 MB.
const left = planFolders([entry('x.mp3'), entry('._y.wav'), entry('ok.wav'), entry('huge.wav', 31 * 1048576)], '', []);
check(left.other == 2 && left.big.length == 1 && left.jobs.length == 1, 'other files and big files left out');
check(planFolders([entry('JupiPoly/a.wav')], 'MULTISAMPLES', []).folders.has('MULTISAMPLES/JupiPoly'), 'the plan says the landing folder');
// New folders nest one deep: the name starts inside the folder showing.
check(subPrefix('PROPHET') == 'PROPHET/', 'a first-level folder offers the inside');
check(subPrefix('') == '', 'UNSORTED offers the top level');
check(subPrefix('A/B') == '', 'no third level');

if (failures) process.exit(1);
console.log('wifi plan: all passed');
