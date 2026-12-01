// RESTORE's reader on the page (the restore-reader.js block in app/transfer.cpp): tars made by the handheld's own
// writer (backup_test --write-tar) and the same backup re-packed by the desk's tar (GNU, pax, ustar) read to the
// same files, byte for byte; the comparison with the card; the jobs each choice makes and their names.
// Run by ctest where node exists: node tests/wifi_restore.js app/transfer.cpp BACKUP_TEST
const fs = require('fs');
const os = require('os');
const path = require('path');
const zlib = require('zlib');
const {execFileSync} = require('child_process');
const src = fs.readFileSync(process.argv[2], 'utf8');
const backupTest = process.argv[3];
const start = src.indexOf('// restore-reader.js:');
const end = src.indexOf('// end restore-reader.js');
if (start < 0 || end <= start) { console.error('FAIL restore-reader.js block not found'); process.exit(2); }
const R = new Function(src.slice(start, end) + '; return {crc32, readTar, backupPath, changedNames, restoreKind, compareBackup, restoreJobs, groupOf};')();

let failures = 0;
const check = (cond, what) => { if (!cond) { console.error('FAIL ' + what); failures++; } };
const same = (a, b) => JSON.stringify(a) == JSON.stringify(b);

(async () => {
  // ---- the CRC: the handheld's crc32Of (backup_test sums) and zlib's ----
  check(R.crc32(Buffer.from('123456789')) == 0xCBF43926, 'crc32: the check value');
  const noise = Buffer.alloc(3000000); for (let i = 0; i < noise.length; i++) noise[i] = (i * 2654435761 >>> 13) & 255;
  check(R.crc32(noise) == zlib.crc32(noise), 'crc32: zlib\'s, 3 MB');
  check(R.crc32(noise.subarray(1048576), R.crc32(noise.subarray(0, 1048576))) == zlib.crc32(noise), 'crc32: carried on in blocks, as the page reads');

  // ---- a card's folder, as the handheld has it ----
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'apotheca-restore-'));
  const put = (p, bytes) => { fs.mkdirSync(path.dirname(path.join(root, p)), {recursive: true}); fs.writeFileSync(path.join(root, p), bytes); };
  const wav = Buffer.concat([Buffer.from('RIFF'), noise.subarray(0, 5000)]);
  const files = {
    'samples/808.wav': wav, 'samples/kicks/808.wav': noise.subarray(0, 1500000), 'samples/drums/kicks/deep.wav': wav,
    'samples/Café ♪ ünïcode.wav': wav, ['samples/' + 'f'.repeat(24) + '/' + 'g'.repeat(24) + '/' + 'h'.repeat(13) + '.wav']: wav,
    'songs/Quiet Road.song': 'apotheca-song 1\ntempo 97\n', 'songs/Quiet Road.1.rev': 'apotheca-song 1\n', 'songs/Quiet Road.2.rev': 'apotheca-song 1\ntempo 2\n',
    'presets/MY PAD.phazed': 'apotheca-preset 1\n', 'presets/kit 1.kit': 'apotheca-kit 1\n', 'presets/LOOP.sampler': 'apotheca-sampler 1\n',
    'chords/mine.json': '{"name":"Mine","chords":[{"intervals":[0,4,7]}]}', 'settings.txt': 'theme 2\n', 'volume.txt': '40\n',
    'bounces/Quiet Road take 1.wav': wav, 'bounces/Quiet Road 261128.mid': 'MThd....',
  };
  for (const [p, b] of Object.entries(files)) put(p, b);
  fs.mkdirSync(path.join(root, 'samples/empty/inner'), {recursive: true});
  put('controls.txt', 'apotheca-controls 1\n'); put('wifi/networks.conf', 'psk="secret"\n'); put('samples/notes.txt', 'x');
  const folders = ['samples/', 'samples/drums/', 'samples/drums/kicks/', 'samples/empty/', 'samples/empty/inner/', 'samples/' + 'f'.repeat(24) + '/', 'samples/' + 'f'.repeat(24) + '/' + 'g'.repeat(24) + '/', 'samples/kicks/'];

  // What a tar holds, as the page reads it: path -> {size, crc of the bytes read through slice}.
  const blobOf = file => new Blob([fs.readFileSync(file)]);
  async function contents(file) {
    const blob = blobOf(file), entries = await R.readTar(blob), out = {};
    for (const e of entries) {
      const p = R.backupPath(e.name);
      if (!p) continue;
      out[p] = e.folder ? 'folder' : e.size + ':' + R.crc32(new Uint8Array(await blob.slice(e.at, e.at + e.size).arrayBuffer()));
    }
    return {out, entries};
  }
  const tar = path.join(root, '..', path.basename(root) + '.tar');
  execFileSync(backupTest, ['--write-tar', root, tar]);
  const mine = await contents(tar);
  const firstLast = mine.entries.map(e => R.backupPath(e.name)).filter(Boolean);
  check(firstLast[0] == 'BACKUP.txt' && firstLast[firstLast.length - 1] == 'CHANGED.txt', 'BACKUP.txt first, CHANGED.txt last');
  for (const [p, b] of Object.entries(files)) {
    const want = Buffer.from(b);
    check(mine.out[p] == want.length + ':' + zlib.crc32(want), 'the handheld\'s tar: ' + p + ' read back whole');
  }
  for (const f of folders) check(mine.out[f] == 'folder', 'the handheld\'s tar: folder ' + f);
  check(!('controls.txt' in mine.out) && !Object.keys(mine.out).some(p => p.includes('wifi') || p.includes('networks')), 'no controls.txt, no WiFi networks in a backup');

  // ---- the same backup re-packed on a desk: extracted, then made again by GNU tar in each format ----
  const unpacked = fs.mkdtempSync(path.join(os.tmpdir(), 'apotheca-unpacked-'));
  execFileSync('tar', ['-xf', tar, '-C', unpacked]);
  for (const format of ['gnu', 'pax', 'ustar']) {
    const again = path.join(unpacked, '..', path.basename(unpacked) + '-' + format + '.tar');
    execFileSync('tar', ['--format=' + format, '-cf', again, '-C', unpacked, 'apotheca-backup']);
    const theirs = await contents(again);
    const top = k => ['samples/', 'songs/', 'presets/', 'chords/', 'bounces/'].includes(k); // (a desk's tar has an entry for each part's own folder)
    const keys = Object.keys(mine.out).filter(k => !top(k)).sort(), theirKeys = Object.keys(theirs.out).filter(k => !top(k)).sort();
    check(same(keys, theirKeys), format + ': the same paths (' + theirKeys.filter(k => !keys.includes(k)).concat(keys.filter(k => !theirKeys.includes(k))).join(', ') + ')');
    for (const k of keys) check(mine.out[k] == theirs.out[k], format + ': ' + k + ' the same');
    // Without the top folder, and with "./" before every name: read the same.
    const flat = path.join(unpacked, '..', path.basename(unpacked) + '-' + format + '-flat.tar');
    execFileSync('tar', ['--format=' + format, '-cf', flat, '-C', path.join(unpacked, 'apotheca-backup'), '.']);
    const flatOut = (await contents(flat)).out;
    for (const k of keys) check(mine.out[k] == flatOut[k], format + ' with no top folder: ' + k);
  }
  // A name past 100 bytes: GNU's 'L' record, pax's path=.
  const deep = fs.mkdtempSync(path.join(os.tmpdir(), 'apotheca-deep-'));
  const longName = 'x'.repeat(40) + '/' + 'y'.repeat(40) + '/' + 'z'.repeat(50) + '.wav';
  fs.mkdirSync(path.join(deep, path.dirname(longName)), {recursive: true});
  fs.writeFileSync(path.join(deep, longName), 'abc');
  for (const format of ['gnu', 'pax', 'ustar']) { // (ustar: the folders in its prefix field)
    const t = path.join(deep, '..', path.basename(deep) + format + '.tar');
    execFileSync('tar', ['--format=' + format, '-cf', t, '-C', deep, longName]);
    const got = await R.readTar(blobOf(t));
    check(got.some(e => e.name == longName && e.size == 3), format + ': a name of ' + longName.length + ' bytes read whole');
  }

  // ---- damaged and cut short ----
  const bytes = fs.readFileSync(tar);
  let threw = '';
  try { await R.readTar(new Blob([Buffer.from('not a tar at all'.repeat(64))])); } catch (e) { threw = e.message; }
  check(/not a backup/.test(threw), 'a file that is no tar: said so');
  const cut = await R.readTar(new Blob([bytes.subarray(0, bytes.length - 2000)]));
  check(cut.cut == 'apotheca-backup/CHANGED.txt' && !cut.some(e => e.name.endsWith('CHANGED.txt')), 'cut short: the last file, not whole, is left out and named');
  const kicks = mine.entries.find(e => e.name.endsWith('samples/kicks/808.wav'));
  const cutKicks = await R.readTar(new Blob([bytes.subarray(0, kicks.at + 1000)]));
  check(cutKicks.cut && cutKicks.cut.endsWith('kicks/808.wav') && !cutKicks.some(e => e.name.endsWith('kicks/808.wav')), 'cut inside a recording: it is left out');

  // A size past ustar's 8 GB is written in base 256 (GNU, star): read so (here a small one, written that way).
  const head = Buffer.alloc(512);
  head.write('apotheca-backup/samples/big.wav', 0); head.write('0000644\0', 100); head.write('0000000\0', 108); head.write('0000000\0', 116);
  head[124] = 0x80; head.writeUInt32BE(600, 132); head.write('00000000000\0', 136); head[156] = 48; head.write('ustar\0' + '00', 257);
  head.fill(32, 148, 156); let total = 0; for (const b of head) total += b; head.write(total.toString(8).padStart(6, '0') + '\0 ', 148);
  const based = await R.readTar(new Blob([head, Buffer.alloc(1024, 7), Buffer.alloc(1024)]));
  check(based.length == 1 && based[0].size == 600 && based[0].name.endsWith('big.wav'), 'a base-256 size read');

  // ---- CHANGED.txt ----
  const ch = R.changedNames('These changed while this backup was sent. Each is in it at the size it had when the backup began:\ncut where it grew\n\nsongs/a.song: grew, sent cut to 812 bytes\nsamples/k/x.wav: gone, sent as 12 zero bytes\n...and 3 more\n');
  check(ch.names.has('songs/a.song') && ch.names.has('samples/k/x.wav') && ch.more == 3, 'CHANGED.txt: the files it names, and how many more');
  check(R.changedNames('Nothing changed while this backup was sent: every file is as it was when it began.\n').names.size == 0, 'CHANGED.txt: nothing changed names nothing');

  // ---- what each path is (the handheld's backupKindOf: backup_test never) ----
  const endings = ['.sampler', '.kit', '.phazed', '.jaxep'];
  const kindOf = p => R.restoreKind(p, endings).kind;
  const kinds = {'samples/808.wav': 'recordings', 'samples/kicks/808.WAV': 'recordings', 'samples/drums/kicks/808.wav': 'recordings', 'samples/kicks/': 'folders',
    'samples/drums/kicks/': 'folders', 'songs/Quiet Road.song': 'songs', 'songs/Quiet Road.3.rev': 'revs', 'presets/kit 2.kit': 'kits', 'presets/MY PAD.phazed': 'presets',
    'presets/LOOP.sampler': 'presets', 'chords/mine.json': 'chord packs', 'settings.txt': 'settings', 'volume.txt': 'settings', 'bounces/a take 1.wav': 'bounces', 'bounces/a.mid': 'bounces'};
  for (const [p, k] of Object.entries(kinds)) check(kindOf(p) == k, 'kind of ' + p + ': ' + kindOf(p));
  for (const p of ['wifi/networks.conf', 'controls.txt', 'BACKUP.txt', 'logs/crash.txt', 'songs/deleted/a.song', 'samples/a/b/c/x.wav', 'samples/.x.wav', 'songs/a.txt',
    'presets/a.txt', 'presets/a.fm6', 'samples/' + 'a'.repeat(25) + '/', 'samples/' + 'a'.repeat(24) + '/' + 'b'.repeat(40) + '.wav', 'songs/a..b.song', 'samples/a:b.wav'])
    check(kindOf(p) == '', 'never restored: ' + p);
  check(kindOf('samples/' + 'a'.repeat(24) + '/' + 'b'.repeat(38) + '.wav') == 'recordings', 'a recording of 63 letters with its folder');
  check(/buttons/.test(R.restoreKind('controls.txt', endings).why) && /WiFi/.test(R.restoreKind('wifi/networks.conf', endings).why), 'never: said why');

  // ---- against the card ----
  const entry = (name, size, extra) => Object.assign({name: 'apotheca-backup/' + name, size, at: 0, mtime: 1700000000, folder: name.endsWith('/')}, extra);
  const backup = [entry('BACKUP.txt', 10), entry('settings.txt', 9), entry('songs/Quiet Road.song', 30), entry('songs/Quiet Road.1.rev', 20), entry('songs/Quiet Road.2.rev', 20),
    entry('songs/New One.song', 5), entry('songs/Kept.song', 7), entry('songs/Kept.1.rev', 7), entry('presets/kit 1.kit', 15), entry('presets/MY PAD.phazed', 40),
    entry('chords/mine.json', 50), entry('samples/kicks/', 0), entry('samples/new/', 0), entry('samples/kicks/808.wav', 1000), entry('samples/kicks/909.wav', 2000),
    entry('samples/Kick.wav', 300), entry('samples/fresh.wav', 400), entry('samples/' + 'a'.repeat(24) + '/' + 'b'.repeat(38) + '.wav', 77), entry('bounces/b.wav', 9000),
    entry('controls.txt', 4), entry('wifi/networks.conf', 4), entry('songs/changed.song', 4), entry('CHANGED.txt', 1024)];
  const card = {endings, free: 1000, folders: ['samples/', 'samples/kicks/'], files: [['settings.txt', 12], ['songs/Quiet Road.song', 31], ['songs/Quiet Road.1.rev', 20],
    ['songs/Quiet Road.3.rev', 20], ['songs/Kept.song', 7], ['presets/kit 1.kit', 16], ['presets/kit 2.kit', 3], ['presets/MY PAD.phazed', 41], ['chords/mine.json', 50],
    ['samples/kicks/808.wav', 999], ['samples/kicks/808 (2).wav', 5], ['samples/kicks/909.wav', 2000], ['samples/kick.wav', 301],
    ['samples/' + 'a'.repeat(24) + '/' + 'b'.repeat(38) + '.wav', 70]]};
  const {items, left} = R.compareBackup(backup, card, R.changedNames('songs/changed.song: grew, sent cut\n'));
  const stateOf = p => (items.find(i => i.path == p) || {}).state;
  check(stateOf('songs/Quiet Road.song') == 'different' && stateOf('songs/New One.song') == 'new' && stateOf('samples/kicks/909.wav') == 'check', 'states: different, new, the same size to check');
  check(stateOf('samples/kicks/') == 'same' && stateOf('samples/new/') == 'new', 'folders: same and new');
  check(stateOf('samples/Kick.wav') == 'different' && items.find(i => i.path == 'samples/Kick.wav').card == 'samples/kick.wav', 'a name in another case is the card\'s file');
  check(!items.some(i => i.path == 'songs/changed.song') && left.some(l => l.path == 'songs/changed.song' && /changed/.test(l.why)), 'CHANGED.txt\'s files are not restored');
  check(left.some(l => l.path == 'controls.txt' && /never/.test(l.why)) && left.some(l => l.path == 'wifi/networks.conf' && /never/.test(l.why)), 'controls.txt and the networks: never, and said');
  check(!items.some(i => /BACKUP|CHANGED|controls|wifi/.test(i.path)), 'nothing of those to send');
  // The check comes back SAME, and the jobs for each choice.
  items.find(i => i.path == 'samples/kicks/909.wav').state = 'same';
  for (const i of items) if (i.state == 'check') i.state = 'same';
  const every = new Set(['recordings', 'songs', 'presets', 'chords', 'settings', 'bounces']);
  const jobsFor = (choice, ticks) => R.restoreJobs(items, ticks || every, choice, card).map(j => j.how + ' ' + j.to + (j.to != j.item.path ? ' <' + j.item.path : ''));
  const keep = jobsFor('keep');
  check(same(keep, ['replace settings.txt', 'new songs/Quiet Road.2.rev', 'new songs/New One.song', 'new songs/Kept.1.rev', 'new samples/new/', 'new samples/fresh.wav', 'new bounces/b.wav']),
    'KEEP THE CARD\'S: only what is new (and the settings): ' + keep.join(' | '));
  const replace = jobsFor('replace');
  check(replace.includes('replace songs/Quiet Road.song') && replace.includes('replace samples/kicks/808.wav') && replace.includes('replace samples/kick.wav <samples/Kick.wav'),
    'REPLACE: in the card\'s place, the card\'s own spelling');
  check(!replace.some(j => j.includes('909.wav') || j.includes('Kept.song')), 'REPLACE: the same is not sent');
  const both = jobsFor('both');
  const has = j => { const ok = both.includes(j); if (!ok) console.error('  not in KEEP BOTH: ' + j + '\n  ' + both.join('\n  ')); return ok; };
  check(has('new samples/kicks/808 (3).wav <samples/kicks/808.wav'), 'KEEP BOTH: the next free number, (2) being taken');
  check(has('new samples/Kick (2).wav <samples/Kick.wav'), 'KEEP BOTH: beside a name in another case');
  check(has('new songs/Quiet Road (2).song <songs/Quiet Road.song') && has('new songs/Quiet Road (2).1.rev <songs/Quiet Road.1.rev') && has('new songs/Quiet Road (2).2.rev <songs/Quiet Road.2.rev'),
    'KEEP BOTH: a song takes its revs along under its new name');
  check(has('new presets/kit 3.kit <presets/kit 1.kit'), 'KEEP BOTH: a kit is the next free KIT N');
  check(has('new presets/MY PAD 2.phazed <presets/MY PAD.phazed'), 'KEEP BOTH: a preset as the handheld names them');
  const longOne = both.find(j => j.includes('<samples/' + 'a'.repeat(24)));
  check(longOne && longOne.split(' <')[0].slice(4 + 8, -4).length <= 63 && /\(2\)\.wav$/.test(longOne.split(' <')[0]), 'KEEP BOTH: a long name cut to fit 63, the number kept: ' + longOne);
  check(both.includes('replace settings.txt'), 'settings: set from the backup whatever the choice');
  const tos = both.filter(j => j.startsWith('new ')).map(j => j.slice(4).split(' <')[0].toLowerCase());
  check(new Set(tos).size == tos.length && !tos.some(t => card.files.some(f => f[0].toLowerCase() == t)), 'KEEP BOTH: no name taken twice, none the card has');
  // KEEP BOTH never takes a name another file of the same restore takes ("a (2).wav" new in the backup itself).
  const own = [{path: 'samples/a (2).wav', kind: 'recordings', group: 'recordings', state: 'new', size: 1}, {path: 'samples/a.wav', kind: 'recordings', group: 'recordings', state: 'different', card: 'samples/a.wav', size: 1}];
  check(same(R.restoreJobs(own, every, 'both', {files: [['samples/a.wav', 2]]}).map(j => j.to), ['samples/a (2).wav', 'samples/a (3).wav']), 'KEEP BOTH: not the name a new file of the backup has');
  // A different rev of a song not kept both: its song's next number.
  const revItems = [{path: 'songs/S.1.rev', kind: 'revs', group: 'songs', state: 'different', card: 'songs/S.1.rev', size: 1}];
  check(same(R.restoreJobs(revItems, every, 'both', {files: [['songs/S.1.rev', 2], ['songs/S.7.rev', 2]]}).map(j => j.to), ['songs/S.8.rev']), 'KEEP BOTH: a rev is its song\'s next');
  // Unticked: nothing of that kind.
  const noSongs = jobsFor('both', new Set(['recordings']));
  check(noSongs.every(j => / samples\//.test(j)), 'unticked kinds send nothing');

  fs.rmSync(root, {recursive: true, force: true}); fs.rmSync(unpacked, {recursive: true, force: true}); fs.rmSync(deep, {recursive: true, force: true});
  if (failures) process.exit(1);
  console.log('wifi restore: all passed');
})().catch(e => { console.error('FAIL ' + (e && e.stack || e)); process.exit(1); });
