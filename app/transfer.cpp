#include "transfer.hpp"

#include <cerrno>

#include <arpa/inet.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utime.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

#include "backup.hpp"
#include "chords.hpp"
#include "instruments.hpp"
#include "memory.hpp"
#include "samples.hpp"
#include "song_file.hpp"
#include "version.hpp"
#include "web_look.hpp"

extern char** environ;

namespace apotheca {

namespace {
// THE MEMORY GUARD (memory.hpp) for a file sent: room for `bytes` more, or no figure to go by.
bool roomToTake(long long bytes) {
    const long long room = memory::room();
    return room < 0 || bytes <= room;
}
std::string noMemoryWords() {
    char text[80];
    std::snprintf(text, sizeof text, "not enough memory on the handheld just now: %d MB free\n", static_cast<int>(memory::room() / memory::kMegabyte));
    return text;
}
} // namespace

extern const char* const kDesignPage; // design_page.cpp
bool plainName(const std::string& name, std::size_t longest); // (below)

namespace {

// Said at the top of the speed test's page at once, before the first row is timed.
const char* const kBenchSays = "The rows come as they are timed: about four minutes on the handheld. Leave the song stopped.\n\n";
const char* const kTooManyWrong = "too many wrong numbers: wait a minute\n";

// The files page (its look: web_look.cpp). Served as withWebLook(kPage), made once.
const char* const kPage = R"page(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Apotheca</title>
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 40'%3E%3Ccircle cx='20' cy='20' r='18' fill='%2317120d' stroke='%23c9a15a' stroke-width='3'/%3E%3Cpath d='M20 9 30 28H10z' fill='none' stroke='%23e3c47f' stroke-width='3'/%3E%3C/svg%3E">
<style>@@LOOK@@
/* ---- the files page: the recordings the big plate on the left, sending and the rest on the right ---- */
.grow{flex:1}
.line{display:flex;flex-wrap:wrap;align-items:center;gap:8px 10px}
label{font-size:13px;letter-spacing:.12em;color:var(--dim);text-transform:uppercase}
.desk{display:grid;grid-template-columns:minmax(0,1fr) clamp(340px,31vw,520px);gap:14px;padding:14px 16px 16px}
.side{display:flex;flex-direction:column;gap:14px;min-width:0}
ul{list-style:none;padding:0;margin:0}
#find{width:190px;margin-left:auto}
/* the recordings: folders down the left, the folder shown on the right */
.browser{display:grid;grid-template-columns:minmax(150px,210px) minmax(0,1fr);gap:12px}
#folders{display:flex;flex-direction:column;gap:2px;padding-right:10px;border-right:1px solid rgba(110,88,56,.45)}
.fold{display:flex;align-items:center;gap:8px;width:100%;text-align:left;background:transparent;border:1px solid transparent;box-shadow:none;padding:7px 8px;letter-spacing:.1em;font-size:14px;color:var(--text)}
.fold:hover{border-color:var(--line);background:rgba(255,235,200,.04)}
.fold .fname{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis}
.fold.sub{padding-left:24px}
.fparent{display:none}
.fold.sub .fname::before{content:"";display:inline-block;width:8px;height:8px;border-left:1px solid var(--brass);border-bottom:1px solid var(--brass);margin:0 6px 3px -12px;vertical-align:middle}
.fold.loose .fname{color:var(--purple)}
.fold.now{background:linear-gradient(90deg,rgba(0,255,180,.14),rgba(0,255,180,.02));border-color:rgba(0,255,180,.45);color:var(--teal)}
.fold.now .fname{color:var(--teal)}
.fold.none{opacity:.45}
.fold.newf{color:var(--brass2);border:1px dashed var(--line);margin-top:6px;justify-content:center}
.folder.over,#drop.over{border-color:var(--teal)!important;background:rgba(0,255,180,.09)!important;box-shadow:0 0 0 1px var(--teal),0 0 18px rgba(0,255,180,.2)}
.group{border:1px solid transparent;border-radius:4px;margin-bottom:10px}
.fhead{display:flex;flex-wrap:wrap;align-items:center;gap:6px 8px;padding:7px 8px;position:sticky;top:0;z-index:2;background:#28211a;border:1px solid var(--line);border-radius:4px}
.fhead .fname{font-size:15px;letter-spacing:.16em;text-transform:uppercase;color:var(--brass2);margin-right:auto;overflow-wrap:anywhere}
.fhead .fname.loose{color:var(--purple)}
.fhead button{padding:5px 9px;font-size:12px}
.row{display:flex;flex-wrap:wrap;align-items:center;gap:6px 10px;padding:6px 8px;border-bottom:1px solid rgba(75,61,47,.55)}
.row:hover{background:rgba(255,235,200,.035)}
.row .name,.row .size,#log .what,#log .state,#plan li,#plan summary b,.chip{font-family:var(--data);letter-spacing:0}
.row .name{flex:1 1 150px;min-width:0;overflow-wrap:anywhere;font-size:15px}
.row .size{font-size:13px;color:var(--dim);min-width:58px;text-align:right}
.acts{display:flex;gap:5px;flex-wrap:wrap}
.acts button,.acts .btn,.row>button{padding:5px 8px;font-size:12px}
button.play{min-width:58px;color:var(--teal)}
button.play.on{background:linear-gradient(180deg,#1fe3aa,#00b07e);border-color:var(--teal);color:#08130e}
input.pick{width:18px;height:18px;margin:0;cursor:pointer;flex:none}
.edit{flex:1 1 100%;display:flex;flex-wrap:wrap;gap:8px;align-items:center;background:var(--well);border:1px solid var(--edge);padding:10px;border-radius:4px}
.edit input{flex:1 1 150px}
.none{padding:10px 8px;color:var(--dim);font-size:14px}
#bulk{position:sticky;top:0;z-index:5;background:linear-gradient(180deg,#203a30,#1a2c25);border:1px solid var(--teal);border-radius:4px;padding:8px 10px;margin:0 0 10px}
#bulk b{color:var(--teal);font-weight:normal;letter-spacing:.08em}
/* sending */
#drop{border-style:solid}
#drop .well{border:1px dashed var(--edge);border-radius:5px;padding:12px;background:rgba(0,0,0,.18);display:flex;flex-direction:column;gap:10px}
#drop .say{margin:0}
.small{font-size:13px}
#activity{display:flex;flex-direction:column}
#log li{display:grid;grid-template-columns:10px minmax(0,1fr) auto;gap:3px 9px;align-items:center;padding:6px 2px;border-bottom:1px solid rgba(75,61,47,.55);font-size:14px}
#log li::before{content:"";width:9px;height:9px;border-radius:50%;background:var(--brass2);box-shadow:0 0 7px var(--brass)}
#log li.ok::before{background:var(--teal);box-shadow:0 0 7px var(--teal)}
#log li.no::before{background:var(--warn);box-shadow:0 0 7px var(--warn)}
#log .what{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
#log .state{color:var(--dim);text-align:right}
#log .ok .state{color:var(--teal)}
#log .no .state{color:var(--warn);white-space:normal;grid-column:2/-1;text-align:left}
#log li>button{grid-column:3;padding:4px 8px;font-size:12px}
.bar{grid-column:1/-1;height:4px;background:var(--well);border-radius:2px;overflow:hidden;box-shadow:inset 0 1px 1px #000}
.bar i{display:block;height:4px;width:0;background:linear-gradient(90deg,var(--teal2),var(--teal))}
.no .bar i{background:var(--warn)}
/* BACK UP: one file of all that is the player's */
#backup .say{margin:0 0 8px}
#backupSays{font-family:var(--data);letter-spacing:0;color:var(--text)}
#backup label.tick{display:flex;align-items:center;gap:7px;cursor:pointer}
#bounceSize{font-family:var(--data);letter-spacing:0;text-transform:none}
#restoreLine{margin-top:10px;padding-top:10px;border-top:1px solid rgba(110,88,56,.45)}
#restoreLine .say{margin:0}
/* RESTORE's box: the table, the choice, what goes */
#restore .warn{color:var(--warn)}
#restore p{font-family:var(--data);letter-spacing:0}
.rtable{width:100%;border-collapse:collapse;margin:8px 0 10px;font:14px var(--data)}
.rtable th{font:12px var(--font);letter-spacing:.12em;text-transform:uppercase;color:var(--dim);text-align:left;padding:4px 6px;border-bottom:1px solid var(--edge)}
.rtable td{padding:6px;border-bottom:1px solid rgba(75,61,47,.55);vertical-align:middle}
.rtable td.kind{color:var(--text)}
.rtable td.new{color:var(--teal)}
.rtable td.same{color:var(--dim)}
.rtable td.different{color:var(--warn)}
.rtable input{width:18px;height:18px;margin:0}
#restore details{border-top:1px solid rgba(75,61,47,.7);padding:6px 0;font:14px var(--data)}
#restore summary{cursor:pointer}
#restore details ul{margin:6px 0 2px 18px;max-height:180px;overflow:auto}
.choice{display:flex;flex-direction:column;gap:6px;margin:10px 0;padding:10px;background:var(--well);border:1px solid var(--edge);border-radius:4px}
.pickone{display:flex;align-items:baseline;gap:8px;cursor:pointer;font:14px var(--data);letter-spacing:0;color:var(--dim)}
.pickone b{font:15px var(--font);letter-spacing:.1em;text-transform:uppercase;color:var(--text);font-weight:normal}
.pickone.red b,.pickone.red span{color:var(--stop)}
#restore .total{margin:10px 0}
.rdone{max-height:40vh;overflow:auto;margin-top:10px}
.rdone li{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:8px;padding:4px 2px;border-bottom:1px solid rgba(75,61,47,.55);font:13px var(--data)}
.rdone .what{overflow-wrap:anywhere}
.rdone .ok .state{color:var(--teal)}
.rdone .no .state{color:var(--warn)}
@media (max-width:560px){.rtable td,.rtable th{padding:5px 3px}.rtable{font-size:13px}}
/* songs, bounces, chord packs */
.lib{display:flex;flex-direction:column}
.lib .tabs{border-bottom:1px solid var(--edge);margin:-2px 0 10px}
.lib .tabs button{display:flex;gap:7px;align-items:center}
.tabbody .row .name{flex-basis:120px}
/* a box over the page: the plan of a folder sent whole, and the update */
.dialog{position:fixed;z-index:30;left:50%;top:50%;transform:translate(-50%,-50%);width:min(680px,calc(100vw - 24px));max-height:calc(100vh - 40px);overflow:auto;
box-shadow:0 0 0 100vmax rgba(6,5,4,.74),0 12px 40px #000;padding:18px 20px}
.dialog h2,.dialog h3{font-weight:normal;font-size:17px;letter-spacing:.14em;color:var(--brass2);margin:0 0 10px;text-transform:uppercase}
.dialog p{margin:6px 0;font-size:15px}
#plan details{border-top:1px solid rgba(75,61,47,.7);padding:6px 0;font:14px var(--data)}
#plan summary{cursor:pointer}
#plan summary b{display:inline-block;min-width:200px;font-weight:normal;color:var(--text);letter-spacing:.06em}
#plan ul{margin:6px 0 2px 18px;max-height:220px;overflow:auto}
#plan li{padding:1px 0}
#plan .was{color:var(--dim)}
#plan .warn{color:var(--warn)}
#updateBox ol{margin:8px 0 12px;padding-left:22px;color:var(--dim)}
#updateBox li{margin:3px 0}
#updateBox li b{color:var(--text);font-weight:normal}
/* a computer's screen: the whole page in one screen, each list scrolling in its own plate */
@media (min-width:960px) and (min-height:560px){
 .app{height:100vh;display:flex;flex-direction:column}
 .desk{flex:1;min-height:0}
 .recs{display:flex;flex-direction:column;min-height:0}
 .browser{flex:1;min-height:0}
 #folders,#recordings{overflow:auto;min-height:0}
 .side{min-height:0}
 #activity{max-height:34%;flex:none}
 #log{overflow:auto;min-height:0}
 .lib{flex:1;min-height:180px}
 .tabbody{flex:1;overflow:auto;min-height:0}
}
/* a phone: one column, sending first, then the recordings, folders as a row to swipe along */
@media (max-width:959px){
 .desk{display:flex;flex-direction:column;padding:10px}
 .side{display:contents}
 #drop{order:1}#backup{order:2}#activity{order:3}.recs{order:4}.lib{order:5}
 .browser{grid-template-columns:1fr}
 #folders{flex-direction:row;flex-wrap:wrap;gap:6px;border-right:0;padding:0 0 8px;border-bottom:1px solid rgba(110,88,56,.45)}
 .fold{width:auto;flex:none;border-color:var(--line)}
 .fold.sub{padding-left:8px}.fold.sub .fname::before{display:none}
 .fold.sub .fparent{display:inline;color:var(--dim)}
 .fold.newf{margin-top:0}
 #activity #log{max-height:40vh;overflow:auto}
}
@media (max-width:560px){
 .plate{padding:12px}
 #find{width:100%;order:9}
 .row .name{flex:1 1 0}
 .recs .acts{flex-basis:100%}
 .recs .acts>*{flex:1 1 auto;text-align:center}
 .lib .tabs button{padding:7px 8px;letter-spacing:.06em}
 button,.btn{padding:9px 10px}
}
</style></head><body>
<div class="app">
<header class="top">
 <a class="brand" id="home" href="#">@@BRAND@@<span class="page">FILES</span></a>
 <div class="chips"><span class="chip" id="version"></span><span class="chip" id="free"></span></div>
 <nav><a class="btn main" id="design" href="#">Sound designer</a><a class="btn" id="bench" href="#" target="_blank" title="Times the engine on this device. Stop the song first. Takes about four minutes; the rows come as they are timed.">Speed test</a><button id="openUpdate" class="violet">Update Apotheca</button></nav>
</header>
<main class="desk">
<section class="plate recs" data-section="Recordings">
 <div class="head"><h2>Recordings</h2><span class="count" id="nSamples"></span><input id="find" type="search" placeholder="find a recording" aria-label="find"></div>
 <div class="line hid" id="bulk"><b id="nPicked"></b><label for="bulkTo">move to</label><select id="bulkTo"></select><input id="bulkNew" class="hid" type="text" maxlength="49" placeholder="new folder, or folder/inner"><button id="bulkMove" class="main">Move</button><button id="bulkDelete" class="del">Delete</button><button id="bulkNone">Choose none</button></div>
 <div class="browser"><nav id="folders" aria-label="folders"></nav><div id="recordings"></div></div>
</section>
<div class="side">
<section class="plate" id="drop" data-section="Send">
 <div class="head"><h2>Send to the handheld</h2></div>
 <div class="well">
  <div class="line"><button class="main" id="pick">Choose files</button><button id="pickFolder">Choose a folder</button></div>
  <p class="say">or drop files or a whole folder anywhere on the page.</p>
  <div class="line"><label for="into">Recordings go in</label><select id="into"></select><input id="intoNew" class="hid" type="text" maxlength="49" placeholder="new folder, or folder/inner"></div>
 </div>
 <p class="say small" style="margin:10px 0 0">Recordings (.wav), chord packs (.json), songs (.song). 30 MB at most each. Every file is checked before it is kept.</p>
 <input id="files" class="hid" type="file" multiple accept=".wav,.json,.song,audio/wav,audio/x-wav">
 <input id="dir" class="hid" type="file" webkitdirectory multiple>
</section>
<section class="plate" id="backup" data-section="Back up">
 <div class="head"><h2>Back up</h2></div>
 <p class="say small">One file (.tar) of all that is yours on the card: recordings, songs and their revs, presets and kits, your chord packs, settings. Not the program, not the buttons' setup (controls.txt).</p>
 <p class="say" id="backupSays">Looking at the card...</p>
 <div class="line"><label class="tick"><input type="checkbox" id="withBounces"> include bounces <span id="bounceSize"></span></label><span class="grow"></span><button class="main" id="backupGo" disabled>Back up</button></div>
 <div class="line" id="restoreLine"><span class="say small grow">Put a backup back: you see what it would do first, and only what you choose is sent.</span><button id="restorePick">Restore</button></div>
 <input id="restoreFile" class="hid" type="file" accept=".tar,application/x-tar">
</section>
<section class="plate hid" id="activity" data-section="Activity">
 <div class="head"><h2>Sent and done</h2><span class="grow"></span><button id="clear">Clear the list</button></div>
 <ul id="log"></ul>
</section>
<section class="plate lib" data-section="Songs">
 <div class="tabs" role="tablist"><button role="tab" data-tab="songs">Songs <span class="count" id="nSongs"></span></button><button role="tab" data-tab="bounces">Bounces <span class="count" id="nBounces"></span></button><button role="tab" data-tab="chords">Chord packs <span class="count" id="nChords"></span></button></div>
 <div class="tabbody">
  <div data-pane="songs"><ul id="songs"></ul></div>
  <div data-pane="bounces"><p class="say">Your songs as sound files, and as MIDI.</p><ul id="bounces"></ul></div>
  <div data-pane="chords"><ul id="chords"></ul></div>
 </div>
</section>
</div>
</main>
</div>
<div id="plan" class="dialog plate hid" role="dialog" aria-modal="true"></div>
<div id="restore" class="dialog plate hid" role="dialog" aria-modal="true" data-section="Restore"></div>
<div id="updateBox" class="dialog plate hid" role="dialog" aria-modal="true" data-section="Update">
 <h2>Update Apotheca</h2>
 <p>Choose the new <b>apotheca</b> program file (inside the apotheca folder of the zip).</p>
 <ol><li>It is sent and checked, and only set aside: <b>the network alone installs nothing</b>.</li><li>On the handheld, <b>hold A</b> to accept it (hold B deletes it).</li><li>It is used the next time Apotheca starts.</li></ol>
 <div class="line"><button id="pickUpdate" class="main">Choose the program file</button><button id="closeUpdate">Close</button></div>
 <input id="update" class="hid" type="file">
</div>
<script>@@FONT@@
const base = location.pathname.replace(/\/$/, '');
const $ = id => document.getElementById(id);
const kinds = {wav: 'samples', json: 'chords', song: 'songs'};
const NEW = '*new'; // a folder name cannot have a * in it
let all = {samples: [], songs: [], chords: [], bounces: [], folders: [], sizes: {}};
const picked = new Set(); // recordings ticked, to move or delete together
const made = new Set(); // folders named here with nothing in them yet
let first = true, filter = '', playing = '', audio = null, into = '', shownFolder = null; // shownFolder: the folder on the right ('' UNSORTED)
$('design').href = base + '/design';
$('bench').href = base + '/speed';
$('home').href = base + '/';

function el(tag, cls, text) { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; }
function btn(text, act, cls) { const b = el('button', cls, text); b.dataset.act = act; return b; }
function urlOf(kind, name) { return base + '/' + kind + '/' + name.split('/').map(encodeURIComponent).join('/'); }
function split(name) { const i = name.lastIndexOf('/'); return i < 0 ? ['', name] : [name.slice(0, i), name.slice(i + 1)]; }
function sizeText(n) { return n == null ? '' : n < 1024 ? n + ' B' : n < 1048576 ? Math.round(n / 1024) + ' KB' : (n / 1048576).toFixed(1) + ' MB'; }
// The same rules the handheld holds a name to. '' if it is fine, or what is wrong with it.
function wrong(name, longest) {
  if (!name) return 'it needs a name';
  if (bytes(name) > longest) return 'name too long: ' + longest + ' letters at most';
  if (/^[. ]/.test(name) || name.includes('..') || /[\x00-\x1f\x7f\/\\:"<>|?*]/.test(name)) return 'a name cannot start with a dot or a space, or have .. / \\ : " < > | ? * in it';
  return '';
}
// A folder: one name, or one inside another ("drums/kicks"), two deep and no further.
function wrongFolder(f) {
  const parts = f.split('/');
  if (parts.length > 2) return 'folders go two deep at most';
  for (const part of parts) if (wrong(part, 24)) return wrong(part, 24);
  return '';
}
// A recording's whole name, folders and all but not its ending, is kept in 63 letters.
function tooLong(folder, file) { return folder && bytes(folder + '/' + file.replace(/\.wav$/i, '')) > 63 ? 'too long with its folders: 63 letters at most in all' : ''; }
function folders() {
  const s = new Set(all.folders || []);
  for (const n of all.samples) { const f = split(n)[0]; if (f) s.add(f); }
  for (const f of made) s.add(f);
  for (const f of [...s]) if (f.includes('/')) s.add(split(f)[0]); // the folder a folder is in
  return [...s].sort((a, b) => a.localeCompare(b));
}
// A folder with nothing in it: no recording, no folder inside it. (One with a file that is no recording is refused by the handheld.)
function emptyFolder(f) { return f && !all.samples.some(n => split(n)[0] == f || n.startsWith(f + '/')) && !folders().some(g => g.startsWith(f + '/')); }
async function removeFolder(f) {
  if (!(all.folders || []).includes(f)) { made.delete(f); if (shownFolder == f) shownFolder = null; if (into == f) into = ''; draw(); return; } // named here, never on the card
  let r;
  try { const got = await fetch(base + '/folders/' + f.split('/').map(encodeURIComponent).join('/'), {method: 'DELETE'}); r = {ok: got.ok, text: (await got.text()).trim()}; }
  catch (e) { r = {ok: false, text: 'no answer from the handheld'}; }
  note('folder ' + f, r.ok ? r.text : r.text.startsWith('not deleted') ? r.text : 'not deleted: ' + r.text, r.ok ? 'ok' : 'no');
  if (r.ok) { made.delete(f); if (shownFolder == f) shownFolder = null; if (into == f) into = ''; }
  list();
}
function folderSelect(sel, now) {
  sel.textContent = '';
  for (const f of ['', ...folders(), NEW]) { const o = el('option', '', f == '' ? 'UNSORTED' : f == NEW ? 'NEW FOLDER...' : f); o.value = f; sel.append(o); }
  sel.value = now; if (sel.value != now) sel.value = '';
}

// ---- the list of what was done ----
function note(what, state, cls) {
  const li = el('li', cls), w = el('span', 'what', what), s = el('span', 'state', state);
  li.append(w, s); $('log').prepend(li); $('activity').classList.remove('hid');
  return {li, state: s, what: w};
}
function queued(n) { // a file waiting to send goes under the ones waiting before it: the list reads in send order, the one sending now on top
  let under = null;
  for (const li of $('log').children) if (li != n.li && li.classList.contains('busy')) under = li;
  if (under) under.after(n.li);
}
$('clear').onclick = () => { for (const li of [...$('log').children]) if (!li.classList.contains('busy')) li.remove(); if (!$('log').children.length) $('activity').classList.add('hid'); };

// ---- what is on the handheld ----
// A weak WiFi drops a request now and then: the list is asked again, after 1, 2, 4 and 8 s, before
// the page says the handheld is not answering.
async function list(tries = 0) {
  try { const r = await fetch(base + '/list', {cache: 'no-store'}); if (!r.ok) { note('the handheld', (await r.text()).trim(), 'no'); return; } all = await r.json(); } catch (e) { if (tries < 4) { setTimeout(() => list(tries + 1), 1000 << tries); return; } note('the handheld', 'no answer: is the WiFi page still on?', 'no'); return; }
  all.sizes = all.sizes || {};
  for (const f of [...made]) if ((all.folders || []).includes(f)) made.delete(f);
  if (first) { first = false; shownFolder = all.samples.some(n => !n.includes('/')) ? '' : (split(all.samples.find(n => n.includes('/')) || '')[0]); }
  $('version').textContent = all.version ? 'build ' + all.version + (all.built ? ' · built ' + all.built : '') : '';
  $('free').textContent = all.free >= 0 ? (all.free >= 1024 ? (all.free / 1024).toFixed(1) + ' GB' : all.free + ' MB') + ' free on the card' : '';
  $('free').classList.toggle('hid', !(all.free >= 0));
  draw();
  backupLook(); // (what a backup holds moves with what was sent or deleted)
}
// ---- BACK UP: what it holds, and the file ----
const ONE = {recordings: 'recording', songs: 'song', revs: 'rev', presets: 'preset', kits: 'kit', 'chord packs': 'chord pack', bounces: 'bounce'};
function bigSize(n) { return n >= 1073741824 ? (n / 1073741824).toFixed(1) + ' GB' : sizeText(n); }
async function backupLook() {
  const b = $('withBounces').checked ? 1 : 0;
  let p;
  try { const r = await fetch(base + '/backup/plan?bounces=' + b, {cache: 'no-store'}); if (!r.ok) throw 0; p = await r.json(); } catch (e) { $('backupSays').textContent = 'The handheld is not answering.'; $('backupGo').disabled = true; return; }
  if (b != ($('withBounces').checked ? 1 : 0)) return; // (ticked again meanwhile: that answer is on its way)
  const words = p.kinds.filter(k => k.kind != 'settings').map(k => k.files + ' ' + (k.files == 1 ? ONE[k.kind] || k.kind : k.kind));
  $('backupSays').textContent = (words.length ? words.join(', ') : 'Nothing of yours yet but the settings') + ': ' + bigSize(p.bytes);
  $('bounceSize').textContent = !b && p.bouncesLeft.files ? '(' + p.bouncesLeft.files + ', ' + bigSize(p.bouncesLeft.bytes) + ' more)' : '';
  $('backupGo').disabled = false;
}
$('withBounces').onchange = backupLook;
$('backupGo').onclick = () => {
  const d = new Date(), two = n => String(n).padStart(2, '0'); // the date is this computer's: the handheld's clock may be wrong
  const a = el('a');
  a.href = base + '/backup?bounces=' + ($('withBounces').checked ? 1 : 0) + '&date=' + d.getFullYear() + '-' + two(d.getMonth() + 1) + '-' + two(d.getDate());
  document.body.append(a); a.click(); a.remove();
  $('backupSays').textContent = 'On its way: your browser shows it as a download. Keep the WiFi page on until it is done.';
  setTimeout(backupLook, 15000);
};
// ---- RESTORE: a backup read here, in the browser, a block at a time; only what is chosen is sent back ----
// restore-reader.js: everything to the end marker is pure (no DOM, no fetch) and tested from node (tests/wifi_restore.js).
const CRC_TABLE = (() => { const t = new Uint32Array(256); for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; } return t; })();
function crc32(bytes, crc) { // the handheld's crc32Of: the CRC-32 zip and PNG use, carried on from `crc`
  let c = ~(crc || 0) >>> 0;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 255] ^ (c >>> 8);
  return (~c) >>> 0;
}
function utf8(u8) { return new TextDecoder().decode(u8); }
function nbytes(s) { return new TextEncoder().encode(s).length; }
function tarText(h, from, len) { let end = from; while (end < from + len && h[end]) end++; return utf8(h.subarray(from, end)); }
function tarNumber(h, from, len) { // octal, or GNU's base-256 for a big one (its first byte's top bit set)
  if (h[from] & 0x80) { let n = h[from] & 0x3f; for (let i = from + 1; i < from + len; i++) n = n * 256 + h[i]; return n; }
  const t = tarText(h, from, len).trim();
  return t ? parseInt(t, 8) : 0;
}
function paxRecords(u8) { // "LEN key=value\n" after "LEN key=value\n"
  const out = {}, text = utf8(u8);
  let at = 0;
  while (at < text.length) {
    const sp = text.indexOf(' ', at); if (sp < 0) break;
    const len = parseInt(text.slice(at, sp), 10); if (!(len > 0)) break;
    const rec = new TextEncoder().encode(text.slice(at)).subarray(0, len), line = utf8(rec);
    const eq = line.indexOf('=');
    if (eq > 0) out[line.slice(line.indexOf(' ') + 1, eq)] = line.slice(eq + 1).replace(/\n$/, '');
    at += line.length;
  }
  return out;
}
// The entries of a tar: {name, size, at (where its bytes start), mtime, folder}. `file` is anything with .size and
// .slice(a, b).arrayBuffer() (a File, a Blob): only the headers are read here, 512 bytes each, never the files.
// ustar with pax 'x' headers (the handheld's), GNU 'L' long names (a desk's own tar), a ustar prefix.
async function readTar(file, step) {
  const entries = [];
  let at = 0, pax = null, longName = null;
  while (at + 512 <= file.size) {
    const h = new Uint8Array(await file.slice(at, at + 512).arrayBuffer());
    if (h.every(b => b == 0)) break; // the end
    let sum = 0;
    for (let i = 0; i < 512; i++) sum += i >= 148 && i < 156 ? 32 : h[i];
    if (sum != tarNumber(h, 148, 8)) throw new Error(entries.length ? 'damaged after ' + entries.length + ' files' : 'not a backup (.tar) file');
    const type = h[156] ? String.fromCharCode(h[156]) : '0', data = at + 512;
    let size = tarNumber(h, 124, 12);
    if (type == 'x' || type == 'g' || type == 'L') {
      if (size > 1048576) throw new Error('damaged after ' + entries.length + ' files');
      const body = new Uint8Array(await file.slice(data, data + size).arrayBuffer());
      if (type == 'x') pax = paxRecords(body); else if (type == 'L') longName = tarText(body, 0, body.length);
      at = data + Math.ceil(size / 512) * 512;
      continue;
    }
    let name = tarText(h, 0, 100);
    const prefix = tarText(h, 257, 5) == 'ustar' ? tarText(h, 345, 155) : '';
    if (prefix) name = prefix + '/' + name;
    if (longName != null) name = longName;
    let mtime = tarNumber(h, 136, 12);
    if (pax) { if (pax.path != null) name = pax.path; if (pax.size != null) size = Number(pax.size); if (pax.mtime != null) mtime = Math.floor(Number(pax.mtime)); }
    pax = longName = null;
    if (type == '5') entries.push({name: name.endsWith('/') ? name : name + '/', size: 0, at: data, mtime, folder: true});
    else if (type == '0' || type == '7') entries.push({name, size, at: data, mtime, folder: false});
    // (links and the like: nothing a backup holds)
    at = data + Math.ceil(size / 512) * 512;
    if (data + size > file.size) { entries.pop(); entries.cut = name; break; } // a download cut short: its last file is not whole
    if (step && entries.length % 50 == 0) step(entries.length);
  }
  return entries;
}
// A path inside the backup: "./" and the one folder everything is in (apotheca-backup/, or a copy's own name) taken off.
const TOPS = ['samples', 'songs', 'presets', 'chords', 'bounces', 'settings.txt', 'volume.txt', 'BACKUP.txt', 'CHANGED.txt', 'controls.txt', 'wifi'];
function backupPath(name) {
  let p = name.replace(/^(\.\/)+/, '');
  const first = p.split('/')[0];
  if (!TOPS.includes(first) && p.includes('/')) p = p.slice(first.length + 1);
  else if (!TOPS.includes(first)) p = '';
  return p;
}
// CHANGED.txt names a file per line, "samples/x.wav: grew, ..."; those are not restored. `more`: lines it had no room for.
function changedNames(text) {
  const names = new Set(); let more = 0;
  for (const line of text.split('\n')) {
    const m = /^\.\.\.and (\d+) more/.exec(line);
    if (m) { more = Number(m[1]); continue; }
    const at = line.indexOf(': ');
    if (at > 0 && /\.[A-Za-z0-9]+$/.test(line.slice(0, at))) names.add(line.slice(0, at)); // (a file's name: the sentences above them are not)
  }
  return {names, more};
}
// The handheld's name rules (plainName, safeFileName, safeSamplePath, sampleNameOk), so the table says now what the
// handheld would refuse. The handheld checks every file again as it comes.
function plainOk(n, most) { return !!n && nbytes(n) <= most && !/^[. ]/.test(n) && !n.includes('..') && !/[\x00-\x1f\x7f\/\\:"<>|?*]/.test(n); }
function endsIn(n, end) { return n.length > end.length && n.slice(-end.length).toLowerCase() == end; }
function fileOk(n, end) { return plainOk(n, 60) && endsIn(n, end); }
// What a path is: the handheld's kind (backupKindOf), or '' with `why`. endings: the presets' own (/restore/card).
function restoreKind(path, endings) {
  const parts = path.split('/'), top = parts[0], rest = parts.slice(1).join('/'), one = parts.length == 2;
  if (path == 'BACKUP.txt' || path == 'CHANGED.txt' || path == '' || (parts.length == 2 && !rest && TOPS.includes(top))) return {kind: '', why: 'about'}; // (a part's own folder: a desk's tar has each)
  if (path == 'controls.txt') return {kind: '', why: 'never: the buttons belong to one handheld'};
  if (top == 'wifi') return {kind: '', why: 'never: saved WiFi networks stay on the handheld'};
  if (path == 'settings.txt' || path == 'volume.txt') return {kind: 'settings'};
  if (path.endsWith('/')) {
    const f = rest.slice(0, -1).split('/');
    return top == 'samples' && f.length <= 2 && f.every(x => plainOk(x, 24)) ? {kind: 'folders'} : {kind: '', why: 'not a folder the handheld takes'};
  }
  if (top == 'songs' && one && fileOk(rest, '.song')) return {kind: 'songs'};
  if (top == 'songs' && one && fileOk(rest, '.rev')) return {kind: 'revs'};
  if (top == 'presets' && one && fileOk(rest, '.kit')) return {kind: 'kits'};
  if (top == 'presets' && one && (endings || []).some(e => fileOk(rest, e))) return {kind: 'presets'};
  if (top == 'chords' && one && fileOk(rest, '.json')) return {kind: 'chord packs'};
  if (top == 'bounces' && one && (fileOk(rest, '.wav') || fileOk(rest, '.mid'))) return {kind: 'bounces'};
  if (top == 'samples' && endsIn(rest, '.wav')) {
    const f = rest.split('/'), file = f.pop(), whole = rest.slice(0, -4);
    if (f.length <= 2 && f.every(x => plainOk(x, 24)) && plainOk(file, 60) && nbytes(whole) < 64) return {kind: 'recordings'};
  }
  return {kind: '', why: 'not a file the handheld takes'};
}
const GROUPS = [['recordings', 'Recordings'], ['songs', 'Songs and revs'], ['presets', 'Presets and kits'], ['chords', 'Chord packs'], ['settings', 'Settings'], ['bounces', 'Bounces']];
function groupOf(kind) { return {recordings: 'recordings', folders: 'recordings', songs: 'songs', revs: 'songs', presets: 'presets', kits: 'presets', 'chord packs': 'chords', settings: 'settings', bounces: 'bounces'}[kind]; }
// The backup against the card. card: /restore/card ({files: [[path, size]], folders: [path]}). Each file the
// backup holds is NEW (no file of that name on the card, in any case), DIFFERENT (another size), or CHECK (the
// same size: the page asks the handheld for its CRC, then SAME or DIFFERENT). A folder is NEW or SAME.
// Left out, with why: what is never restored, what the handheld would refuse, what CHANGED.txt names.
function compareBackup(entries, card, changed) {
  const files = new Map(), folders = new Set((card.folders || []).map(f => f.toLowerCase()));
  for (const [path, size] of card.files || []) files.set(path.toLowerCase(), {path, size});
  const items = [], left = [];
  for (const e of entries) {
    const path = backupPath(e.name);
    if (!path) continue;
    const {kind, why} = restoreKind(path, card.endings);
    if (!kind) { if (why != 'about') left.push({path, why}); continue; }
    if (changed && changed.names.has(path)) { left.push({path, why: 'changed while the backup was made'}); continue; }
    const item = {path, kind, group: groupOf(kind), size: e.size, at: e.at, mtime: e.mtime};
    if (kind == 'folders') item.state = folders.has(path.toLowerCase()) ? 'same' : 'new';
    else {
      const c = files.get(path.toLowerCase());
      item.card = c ? c.path : '';
      item.state = !c ? 'new' : c.size != e.size ? 'different' : 'check';
    }
    items.push(item);
  }
  return {items, left};
}
// A name with " (2)" (the next free number) before its ending, kept within `fits`: the name is cut, never the number.
function numbered(stem, end, n, fits, mark) {
  const tail = mark(n) + end;
  let s = [...stem];
  while (s.length && !fits(s.join('').trimEnd() + tail)) s.pop();
  return s.join('').trimEnd() + tail;
}
// What a restore sends: [{item, to, how}] in the backup's order. ticks: the groups ticked; choice for DIFFERENT:
// 'keep' (the card's stays: nothing sent), 'replace' (the backup's in its place, the card's own spelling), 'both'
// (the backup's beside it: recordings, songs, chord packs and bounces as "name (2)"; presets as "NAME 2", the way
// the handheld names them; a kit as the next "kit N"; a rev as its song's next number). Settings ticked and not
// the same are always sent (set as on SET). A song kept both takes its revs along under its new name. No `to`
// is a name the card has or another job has, in any case.
function restoreJobs(items, ticks, choice, card) {
  const taken = new Set((card.files || []).map(f => f[0].toLowerCase()));
  const take = to => { taken.add(to.toLowerCase()); return to; };
  const free = (make) => { for (let n = 2; n < 10000; n++) { const to = make(n); if (!taken.has(to.toLowerCase())) return take(to); } return ''; };
  const split = p => { const i = p.lastIndexOf('/'), dot = p.lastIndexOf('.'); return [p.slice(0, i + 1), p.slice(i + 1, dot), p.slice(dot)]; };
  const paren = n => ' (' + n + ')', spaced = n => ' ' + n;
  const both = item => {
    const [dir, stem, end] = split(item.path);
    if (item.kind == 'kits') return free(n => dir + 'kit ' + n + end);
    if (item.kind == 'presets') return free(n => dir + numbered(stem, end, n, s => nbytes(s) <= 60 && nbytes(s) - end.length <= 24, spaced));
    if (item.kind == 'recordings') return free(n => dir + numbered(stem, end, n, s => nbytes(s) <= 60 && nbytes(dir.slice(8) + s) - 4 < 64, paren));
    return free(n => dir + numbered(stem, end, n, s => nbytes(s) <= 60, paren)); // songs, chord packs, bounces
  };
  const want = item => ticks.has(item.group) && (item.state == 'new' || (item.state == 'different' && (item.kind == 'settings' || choice != 'keep')));
  const jobs = [], songsKept = new Map(); // a song kept both: its stem (lower case) -> the new one
  for (const item of items)
    if (item.kind == 'songs' && want(item) && item.state == 'different' && choice == 'both') {
      const to = both(item);
      if (to) songsKept.set(split(item.path)[1].toLowerCase(), split(to)[1]);
      item.to = to;
    }
  const revOf = p => /^songs\/(.*)\.(\d+)\.rev$/i.exec(p);
  for (const item of items) {
    const rev = item.kind == 'revs' ? revOf(item.path) : null, kept = rev ? songsKept.get(rev[1].toLowerCase()) : undefined;
    if (kept != null && ticks.has('songs')) { jobs.push({item, to: take('songs/' + kept + '.' + rev[2] + '.rev'), how: 'new'}); continue; } // with its song, under its new name
    if (!want(item)) continue;
    if (item.state == 'new') { jobs.push({item, to: take(item.path), how: 'new'}); continue; }
    if (item.kind == 'settings' || choice == 'replace') { jobs.push({item, to: item.card || item.path, how: 'replace'}); continue; }
    let to = item.kind == 'songs' ? item.to : '';
    if (rev) {
      let most = 0;
      const head = 'songs/' + rev[1].toLowerCase() + '.';
      for (const t of taken) { const m = t.startsWith(head) && /^(\d+)\.rev$/.exec(t.slice(head.length)); if (m) most = Math.max(most, Number(m[1])); }
      to = take('songs/' + rev[1] + '.' + (most + 1) + '.rev');
    } else if (!to) to = both(item);
    if (to) jobs.push({item, to, how: 'new'});
  }
  return jobs;
}
// end restore-reader.js
// RESTORE's box: reading, the table, then the files going one at a time.
let restoring = null; // {file, items, left, card, cut, more, stop, xhr}
const STATE = {new: 'New', same: 'Same', different: 'Different'};
function restoreBox(title) { const box = $('restore'); box.textContent = ''; box.append(el('h3', '', title)); box.classList.remove('hid'); return box; }
function restoreClose() { if (restoring && restoring.running) return; $('restore').classList.add('hid'); $('restore').textContent = ''; restoring = null; }
$('restorePick').onclick = () => $('restoreFile').click();
$('restoreFile').onchange = () => { const f = $('restoreFile').files[0]; $('restoreFile').value = ''; if (f) restoreRead(f); };
async function restoreRead(file) {
  restoring = {file, stop: false};
  const box = restoreBox('Restore: ' + file.name), says = el('p', '', 'Reading the backup...'), no = el('button', '', 'Cancel');
  no.onclick = () => { if (restoring) restoring.stop = true; restoreClose(); };
  box.append(says, no);
  const me = restoring;
  try {
    const entries = await readTar(file, n => { says.textContent = 'Reading the backup: ' + n + ' files so far...'; });
    if (me.stop) return;
    let changed = {names: new Set(), more: 0};
    const said = entries.find(e => backupPath(e.name) == 'CHANGED.txt');
    if (said && said.size <= 65536) changed = changedNames(utf8(new Uint8Array(await file.slice(said.at, said.at + said.size).arrayBuffer())));
    says.textContent = 'Looking at the card...';
    const r = await fetch(base + '/restore/card', {cache: 'no-store'});
    if (!r.ok) throw new Error((await r.text()).trim() || 'the handheld would not say what it has');
    const card = await r.json();
    if (me.stop) return;
    const {items, left} = compareBackup(entries, card, changed);
    Object.assign(me, {items, left, card, cut: entries.cut, more: changed.more});
    // The same size: the same bytes? Read here from the backup, and on the handheld from the card.
    const checks = items.filter(i => i.state == 'check');
    for (let k = 0; k < checks.length && !me.stop; k++) {
      const item = checks[k];
      says.textContent = 'Checking what is the same: ' + (k + 1) + ' of ' + checks.length + ' (' + item.path + ')';
      let crc = 0;
      for (let at = 0; at < item.size; at += 1048576) crc = crc32(new Uint8Array(await file.slice(item.at + at, item.at + Math.min(item.size, at + 1048576)).arrayBuffer()), crc);
      let theirs = null;
      try { const s = await fetch(base + '/restore/sum?path=' + encodeURIComponent(item.card), {cache: 'no-store'}); if (s.ok) theirs = await s.json(); } catch (e) {}
      item.state = theirs && theirs.size == item.size && parseInt(theirs.crc, 16) == crc ? 'same' : 'different';
    }
    if (!me.stop) restoreTable();
  } catch (e) {
    if (me.stop) return;
    says.textContent = 'Could not read it: ' + (e && e.message ? e.message : 'no answer from the handheld') + '.';
    says.className = 'warn';
    no.textContent = 'Close';
  }
}
function restoreTable() {
  const me = restoring, box = restoreBox('Restore: ' + me.file.name);
  const has = new Set(me.items.map(i => i.group)), ticks = new Set(has); // every kind the backup has, ticked (bounces too: they are in it only because they were asked for)
  box.append(el('p', '', 'What the backup holds against what is on the card. Only what is ticked, and new or chosen, is sent. Nothing on the card is deleted.'));
  if (me.cut) box.append(el('p', 'warn', 'The file is cut short (a download not finished?): what came after ' + me.cut + ' is not in it.'));
  const table = el('table', 'rtable'), headRow = el('tr');
  for (const h of ['', 'Kind', 'New', 'Same', 'Different']) headRow.append(el('th', '', h));
  table.append(headRow);
  for (const [group, title] of GROUPS) {
    if (!has.has(group)) continue;
    const mine = me.items.filter(i => i.group == group), tr = el('tr'), tick = el('input'), cell = el('td');
    tick.type = 'checkbox'; tick.checked = true; tick.dataset.group = group; tick.setAttribute('aria-label', title);
    tick.onchange = () => { if (tick.checked) ticks.add(group); else ticks.delete(group); sum(); };
    cell.append(tick); tr.append(cell, el('td', 'kind', title));
    for (const state of ['new', 'same', 'different']) {
      const these = mine.filter(i => i.state == state), files = these.filter(i => i.kind != 'folders');
      const words = these.length ? files.length + (these.length > files.length ? ' + ' + (these.length - files.length) + ' folder' + (these.length - files.length == 1 ? '' : 's') : '') + (state != 'same' && files.length ? ' · ' + bigSize(files.reduce((a, i) => a + i.size, 0)) : '') : '-';
      tr.append(el('td', 'n ' + state, words));
    }
    table.append(tr);
  }
  box.append(table);
  const different = me.items.filter(i => i.state == 'different' && i.kind != 'settings');
  let choice = 'keep';
  if (different.length) {
    const d = el('details'), s = el('summary', '', different.length + ' different from the card\'s file of that name');
    d.append(s);
    const ul = el('ul'); for (const i of different.slice(0, 300)) ul.append(el('li', '', i.path)); if (different.length > 300) ul.append(el('li', '', '...and ' + (different.length - 300) + ' more'));
    d.append(ul); box.append(d);
    const how = el('div', 'choice'); how.setAttribute('role', 'radiogroup');
    how.append(el('div', 'small', 'Where the card has a different file of that name:'));
    for (const [v, words, note] of [['keep', 'Keep the card\'s', 'the backup\'s is not sent'], ['replace', 'Replace', 'the card\'s version is gone: this cannot be undone'], ['both', 'Keep both', 'the backup\'s comes in beside it, as "name (2)"']]) {
      const lab = el('label', 'pickone' + (v == 'replace' ? ' red' : '')), r = el('input');
      r.type = 'radio'; r.name = 'restoreHow'; r.value = v; r.checked = v == choice;
      r.onchange = () => { choice = v; sum(); };
      lab.append(r, el('b', '', words), el('span', '', ' ' + note)); how.append(lab);
    }
    box.append(how);
  }
  if (me.items.some(i => i.kind == 'settings' && i.state == 'different')) box.append(el('p', 'small', 'Settings ticked: the backup\'s take the place of the handheld\'s, as if set on SET.'));
  const left = me.left.slice();
  if (me.more) left.push({path: me.more + ' more', why: 'changed while the backup was made (CHANGED.txt had no room to name them: they are restored)'});
  if (left.length) {
    const d = el('details'), ul = el('ul');
    d.append(el('summary', '', left.length + ' not restored'));
    for (const l of left.slice(0, 300)) ul.append(el('li', '', l.path + ': ' + l.why));
    d.append(ul); box.append(d);
  }
  const total = el('p', 'total'), line = el('div', 'line'), go = el('button', 'main'), no = el('button', '', 'Cancel');
  go.id = 'restoreGo'; no.onclick = restoreClose;
  line.append(go, no); box.append(total, line);
  function sum() {
    const jobs = restoreJobs(me.items, ticks, choice, me.card), files = jobs.filter(j => j.item.kind != 'folders'), bytes = files.reduce((a, j) => a + j.item.size, 0);
    const tooBig = me.card.free >= 0 && bytes / 1048576 > me.card.free;
    total.textContent = !jobs.length ? 'Nothing to send: the card has all of it.' : 'Sends ' + files.length + ' file' + (files.length == 1 ? '' : 's') + (jobs.length > files.length ? ' and ' + (jobs.length - files.length) + ' folder' + (jobs.length - files.length == 1 ? '' : 's') : '') + ', ' + bigSize(bytes) + (me.card.free >= 0 ? '. Free on the card: ' + bigSize(me.card.free * 1048576) + '.' : '.') + (tooBig ? ' TOO BIG FOR THE CARD.' : '') + (jobs.some(j => j.how == 'replace' && j.item.kind != 'settings') ? ' Replaced files cannot be put back.' : '');
    total.className = 'total' + (tooBig ? ' warn' : '');
    go.textContent = 'Restore' + (jobs.length ? ' ' + jobs.length : '');
    go.className = jobs.some(j => j.how == 'replace' && j.item.kind != 'settings') ? 'sure' : 'main';
    go.disabled = !jobs.length || tooBig;
    go.onclick = () => restoreRun(jobs);
  }
  sum();
}
async function restoreRun(jobs) {
  const me = restoring;
  me.running = true;
  const box = restoreBox('Restoring: ' + me.file.name), says = el('p', '', ''), bar = el('div', 'bar'), fill = el('i'), stop = el('button', '', 'Stop'), done = el('ul', 'rdone');
  bar.append(fill); box.append(says, bar, stop, done);
  const n = note('restore ' + me.file.name, 'waiting', 'busy');
  const all = jobs.reduce((a, j) => a + j.item.size, 0) || 1;
  let sent = 0, good = 0, refused = 0, silent = 0;
  stop.onclick = () => { me.stop = true; if (me.xhr) me.xhr.abort(); };
  const said = (path, state, cls) => { const li = el('li', cls); li.append(el('span', 'what', path), el('span', 'state', state)); done.prepend(li); };
  for (let k = 0; k < jobs.length && !me.stop; k++) {
    const j = jobs[k], it = j.item;
    says.textContent = (k + 1) + ' of ' + jobs.length + ': ' + j.to;
    n.state.textContent = (k + 1) + ' of ' + jobs.length;
    const r = await new Promise(finish => {
      const x = new XMLHttpRequest(); me.xhr = x;
      x.open('PUT', base + '/restore/' + j.to.split('/').map(encodeURIComponent).join('/'));
      if (it.kind != 'settings') x.setRequestHeader('X-Restore', j.how);
      if (it.mtime > 0) x.setRequestHeader('X-Time', String(Math.floor(it.mtime)));
      x.upload.onprogress = e => { if (e.lengthComputable) fill.style.width = Math.round(100 * (sent + e.loaded) / all) + '%'; };
      x.onload = () => finish({ok: x.status == 200, text: x.responseText.trim()});
      x.onerror = x.ontimeout = () => finish({ok: false, text: 'no answer from the handheld'});
      x.onabort = () => finish({ok: false, text: 'stopped: not sent', stopped: true});
      x.send(it.kind == 'folders' ? '' : me.file.slice(it.at, it.at + it.size));
    });
    me.xhr = null;
    sent += it.size; fill.style.width = Math.round(100 * sent / all) + '%';
    if (r.ok) { good++; silent = 0; said(j.to + (j.to != it.path ? ' (from ' + it.path + ')' : ''), r.text, 'ok'); }
    else { refused++; said(j.to, r.stopped ? r.text : 'refused: ' + r.text, 'no'); if (!r.stopped && r.text == 'no answer from the handheld' && ++silent >= 3) me.stop = true; }
  }
  const notSent = jobs.length - good - refused;
  me.running = false;
  says.textContent = good + ' restored' + (refused ? ', ' + refused + ' refused' : '') + (notSent ? ', ' + notSent + ' not sent (' + (silent >= 3 ? 'no answer from the handheld' : 'stopped') + ')' : '') + '.';
  n.li.className = refused || notSent ? 'no' : 'ok';
  n.state.textContent = says.textContent;
  stop.textContent = 'Close'; stop.onclick = restoreClose;
  list();
}
function draw() {
  folderSelect($('into'), $('intoNew').classList.contains('hid') ? into : NEW);
  drawRecordings();
  for (const [kind, id, n] of [['bounces', 'bounces', 'nBounces'], ['songs', 'songs', 'nSongs'], ['chords', 'chords', 'nChords']]) {
    const ul = $(id), names = all[kind] || []; ul.textContent = '';
    $(n).textContent = names.length || '';
    names.forEach((name, i) => ul.append(row(kind, name, name, (all.sizes[kind] || [])[i])));
    if (!names.length) ul.append(el('li', 'none', 'none yet'));
  }
}
function row(kind, name, label, size) {
  const li = el('li', 'row'); li.dataset.kind = kind; li.dataset.name = name;
  if (kind == 'samples') { const tick = el('input', 'pick'); tick.type = 'checkbox'; tick.checked = picked.has(name); tick.title = 'choose it, to move or delete several together'; li.append(tick); }
  if (kind == 'samples' || (kind == 'bounces' && !/\.mid$/i.test(name))) { // (a MIDI file: download only, nothing to play)
    const on = playing == kind + '/' + name;
    li.append(btn(on ? 'stop' : 'play', 'play', on ? 'play on' : 'play'));
  }
  const acts = el('span', 'acts'), get = el('a', 'btn', 'download');
  get.href = urlOf(kind, name); get.download = label;
  acts.append(get);
  if (kind == 'samples') { li.draggable = true; acts.append(btn('rename', 'rename'), btn('move', 'move')); }
  acts.append(btn('delete', 'delete', 'del'));
  li.append(el('span', 'name', label.replace(/\.(wav|song|json|mid)$/i, '')), el('span', 'size', sizeText(size)), acts); // the title, without its ending
  return li;
}
// The folders down the left (each one a place to drop on); the folder picked there on the right, or,
// with something in the find box, every match in every folder, under its folder's name.
function drawRecordings() {
  const groups = new Map([['', []]]), totals = new Map([['', 0]]);
  for (const f of folders()) groups.set(f, []), totals.set(f, 0);
  all.samples.forEach((name, i) => {
    const [f, file] = split(name);
    totals.set(f, totals.get(f) + 1);
    if (!filter || name.toLowerCase().includes(filter)) groups.get(f).push([name, file, (all.sizes.samples || [])[i]]);
  });
  if (shownFolder == null || !groups.has(shownFolder)) shownFolder = '';
  $('nSamples').textContent = all.samples.length || '';
  const pane = document.createDocumentFragment();
  for (const [f, rows] of groups) {
    const b = el('button', 'fold folder' + (f.includes('/') ? ' sub' : '') + (f ? '' : ' loose') + (!filter && f == shownFolder ? ' now' : '') + (filter && !rows.length ? ' none' : ''));
    b.dataset.folder = f; b.dataset.act = 'show'; b.title = f ? 'show ' + f + ', or drop recordings on it' : 'recordings in no folder';
    if (f.includes('/')) b.append(el('span', 'fparent', split(f)[0] + ' /')); // (shown on a narrow screen only: there the list is one row, with no indent)
    b.append(el('span', 'fname', f ? split(f)[1] || f : 'UNSORTED'), el('span', 'count', filter ? rows.length : totals.get(f)));
    pane.append(b);
  }
  pane.append(btn('+ new folder', 'newfolder', 'fold newf'));
  $('folders').textContent = ''; $('folders').append(pane);
  const page = document.createDocumentFragment();
  let shown = 0;
  for (const [f, rows] of groups) {
    if (filter ? !rows.length : f != shownFolder) continue;
    shown += rows.length;
    const sec = el('section', 'folder group'), head = el('div', 'fhead');
    sec.dataset.folder = f;
    head.append(el('span', 'fname' + (f ? '' : ' loose'), f ? f.replace('/', ' / ') : 'UNSORTED'), el('span', 'count', rows.length), btn(rows.length && rows.every(r => picked.has(r[0])) ? 'choose none' : 'choose all', 'all'), btn('add files', 'add'));
    if (subPrefix(f)) head.append(btn('+ new folder', 'newsub')); // inside this one: the name starts there
    if (emptyFolder(f)) head.append(btn('delete folder', 'delfolder', 'del')); // a folder stays when its last recording goes: deleted only on purpose
    sec.append(head);
    const ul = el('ul');
    for (const [name, file, size] of rows) ul.append(row('samples', name, file, size));
    if (!rows.length) ul.append(el('li', 'none', f ? 'nothing in it yet: drop recordings here' : 'none: recordings sent with no folder land here'));
    sec.append(ul);
    page.append(sec);
  }
  if (filter && !shown) page.append(el('div', 'none', 'nothing by that name'));
  const box = $('recordings'); box.textContent = ''; box.append(page);
  bulkBar();
}

// ---- several at once ----
// Tick recordings (or CHOOSE ALL on a folder), then move or delete them together. They go one
// after another, each with its own line in the list, and the page is read again once at the end.
function bulkBar() {
  for (const n of [...picked]) if (!all.samples.includes(n)) picked.delete(n);
  $('bulk').classList.toggle('hid', !picked.size);
  $('nPicked').textContent = picked.size + ' chosen';
  $('bulkDelete').textContent = 'delete'; $('bulkDelete').dataset.sure = '';
  const now = $('bulkTo').value;
  folderSelect($('bulkTo'), $('bulkNew').classList.contains('hid') ? now : NEW);
}
$('bulkTo').onchange = () => { $('bulkNew').classList.toggle('hid', $('bulkTo').value != NEW); if ($('bulkTo').value == NEW) $('bulkNew').focus(); };
$('bulkNone').onclick = () => { picked.clear(); drawRecordings(); };
$('bulkMove').onclick = async () => {
  const f = $('bulkTo').value == NEW ? $('bulkNew').value.trim() : $('bulkTo').value;
  if (f && wrongFolder(f)) { note('folder ' + f, 'refused: ' + wrongFolder(f), 'no'); return; }
  const names = [...picked].sort();
  for (const from of names) {
    const to = (f ? f + '/' : '') + split(from)[1];
    if (to == from) { picked.delete(from); continue; } // already there
    if (tooLong(f, split(from)[1])) { note(from + ' to ' + to, 'refused: ' + tooLong(f, split(from)[1]), 'no'); continue; }
    if (await moveOne(from, to)) picked.delete(from);
  }
  $('bulkNew').value = ''; $('bulkNew').classList.add('hid');
  list();
};
$('bulkDelete').onclick = async () => {
  const b = $('bulkDelete');
  if (!b.dataset.sure) { b.dataset.sure = '1'; b.textContent = 'delete all ' + picked.size; setTimeout(() => { b.dataset.sure = ''; b.textContent = 'delete'; }, 6000); return; }
  for (const name of [...picked].sort()) {
    if (playing == 'samples/' + name) stop();
    const r = await ask('DELETE', 'samples', name);
    note(name, r.ok ? r.text : 'not deleted: ' + r.text, r.ok ? 'ok' : 'no');
    if (r.ok) picked.delete(name);
  }
  list();
};
document.addEventListener('change', e => {
  if (!e.target.classList || !e.target.classList.contains('pick')) return;
  const name = e.target.closest('li').dataset.name;
  if (e.target.checked) picked.add(name); else picked.delete(name);
  // Only the bar and this folder's button change: the list is not drawn again for a tick.
  const sec = e.target.closest('.folder'), ticks = [...sec.querySelectorAll('input.pick')];
  sec.querySelector('[data-act=all]').textContent = ticks.length && ticks.every(t => t.checked) ? 'choose none' : 'choose all';
  bulkBar();
});
$('find').oninput = () => { filter = $('find').value.trim().toLowerCase(); drawRecordings(); };

// ---- sending ----
const queue = []; let busy = false, following = null;
// Where the list goes as files send. view: the list's top and bottom on the screen and how far it is scrolled; row:
// the row sending now; prev: the row that was sending before, or null at the start. Gives the list's new scroll, or
// null to leave it. Once the row sending now has gone past the bottom (every row above it green), the next set comes
// up with it at the top. If the one before was out of sight, the player scrolled away to look: it is left alone.
function pageTo(view, row, prev) {
  if (prev && (prev.bottom <= view.top || prev.top >= view.bottom)) return null;
  if (row.top >= view.top && row.bottom <= view.bottom) return null;
  return Math.max(0, view.scroll + row.top - view.top);
}
function follow(li) {
  const log = $('log'), prev = following && following.isConnected ? following.getBoundingClientRect() : null;
  following = li;
  if (log.scrollHeight <= log.clientHeight) return; // the list does not scroll here: nothing to move
  const v = log.getBoundingClientRect(), to = pageTo({top: v.top, bottom: v.bottom, scroll: log.scrollTop}, li.getBoundingClientRect(), prev);
  if (to != null) log.scrollTop = to; // a jump, not a glide: a glide still moving when the next file starts would read as the player's own scroll
}
function send(files, folder) {
  let shown = false;
  for (const file of files) {
    const kind = kinds[file.name.split('.').pop().toLowerCase()];
    if (!kind) { note(file.name, 'refused: not a .wav, .json or .song', 'no'); continue; }
    const f = kind == 'samples' ? folder : '', name = (f ? f + '/' : '') + file.name;
    const bad = (f && wrongFolder(f) && 'folder: ' + wrongFolder(f)) || wrong(file.name, 60) || tooLong(f, file.name) || (file.size > 30 * 1048576 && 'too big: 30 MB at most');
    if (bad) { note(name, 'refused: ' + bad, 'no'); continue; }
    add(name, urlOf(kind, name), file, (all[kind] || []).includes(name));
    if (kind == 'samples' && !shown && !filter) { shown = true; shownFolder = f; } // the folder they go into, shown as they land
  }
  if (shown) drawRecordings();
}
function add(name, url, file, replaces) {
  const n = note(name, 'waiting', 'busy'), bar = el('div', 'bar'), fill = el('i');
  bar.append(fill); n.li.append(bar); queued(n);
  queue.push({url, file, replaces, n, fill});
  if (!busy) run();
}
async function run() { // one after another: the handheld takes one at a time
  busy = true;
  while (queue.length) {
    const job = queue.shift(), lot = job.lot;
    if (lot && lot.stopped) continue;
    if (lot) lot.n.what.textContent = lot.title + ': ' + (lot.done + lot.failed + 1) + ' of ' + lot.total + ', ' + job.name;
    job.n.state.textContent = 'sending';
    follow(job.n.li);
    const r = await new Promise(done => {
      const x = new XMLHttpRequest();
      x.open('PUT', job.url);
      x.upload.onprogress = e => { if (!e.lengthComputable) return; const p = lot ? Math.round(100 * (lot.sent + e.loaded) / (lot.bytes || 1)) : Math.round(100 * e.loaded / e.total); job.fill.style.width = p + '%'; job.n.state.textContent = lot || p < 100 ? 'sending ' + p + '%' : 'checking'; };
      x.onload = () => done({ok: x.status == 200, text: x.responseText.trim()});
      x.onerror = x.ontimeout = () => done({ok: false, text: 'no answer from the handheld'});
      x.send(job.file);
    });
    if (lot) { // one row for the whole folder; only what was refused gets a row of its own
      lot.sent += job.file.size;
      if (r.ok) lot.done++; else { lot.failed++; note(job.name, 'refused: ' + r.text, 'no'); }
      if (r.text == 'no answer from the handheld' && ++lot.silent >= 3) { lot.stopped = true; lot.failed += lot.total - lot.done - lot.failed; } // the WiFi page went off: not a thousand more tries
      else if (r.ok) lot.silent = 0;
      if (lot.done + lot.failed < lot.total) continue;
      lot.n.what.textContent = lot.title;
      lot.n.li.className = lot.failed ? 'no' : 'ok';
      lot.n.state.textContent = lot.done + ' saved' + (lot.failed ? ', ' + lot.failed + (lot.stopped ? ' not sent: no answer from the handheld' : ' refused') : '');
      job.fill.style.width = '100%';
      if (lot.stop) lot.stop.remove();
      continue;
    }
    job.fill.style.width = '100%';
    job.n.li.className = r.ok ? 'ok' : 'no';
    job.n.state.textContent = r.ok ? r.text + (job.replaces && r.text == 'saved' ? ' (in place of the old one)' : '') : 'refused: ' + r.text;
  }
  busy = false; following = null;
  list();
}
function target() { // the folder chosen under RECORDINGS GO IN, or null if it is not a name that will do
  if ($('into').value != NEW) return $('into').value;
  const f = $('intoNew').value.trim(), bad = f ? wrongFolder(f) : wrong(f, 24);
  if (bad) { note('new folder', bad, 'no'); $('intoNew').focus(); return null; }
  made.add(f); into = f; $('intoNew').value = ''; $('intoNew').classList.add('hid'); draw(); // it is on the card once a file is in it
  return f;
}
let pickFor = null;
$('pick').onclick = () => { pickFor = null; $('files').click(); };
$('files').onchange = () => { const f = pickFor != null ? pickFor : target(); if (f != null) send([...$('files').files], f); $('files').value = ''; };
$('into').onchange = () => { const isNew = $('into').value == NEW; $('intoNew').classList.toggle('hid', !isNew); if (isNew) $('intoNew').focus(); else into = $('into').value; };
$('openUpdate').onclick = () => $('updateBox').classList.remove('hid');
$('closeUpdate').onclick = () => $('updateBox').classList.add('hid');
$('pickUpdate').onclick = () => $('update').click();
$('update').onchange = () => { const file = $('update').files[0]; if (file && file.size > 30 * 1048576) note('update: ' + file.name, 'refused: too big: 30 MB at most', 'no'); else if (file) add('update: ' + file.name, base + '/update/apotheca', file, false); $('update').value = ''; if (file) $('updateBox').classList.add('hid'); };
document.addEventListener('keydown', e => { if (e.key == 'Escape') { $('updateBox').classList.add('hid'); if (!$('restore').classList.contains('hid')) restoreClose(); } });

// ---- a whole folder: every recording in it, however deep ----
// A dropped folder keeps its shape here. Loose files go where RECORDINGS GO IN says. One folder
// goes under its first level (JupiPoly/ with MULTISAMPLES chosen lands MULTISAMPLES/JupiPoly/; with
// MULTISAMPLES/Other chosen, beside Other: never mixed into another folder). Two folders keep both,
// whatever is chosen; three or more flatten the rest into the second with spaces (Pack/Keys/Poly/
// lands Pack/Keys Poly/). Names are made to fit, and nothing is sent until it has been shown.
// plan-folders.js: tidy, fit, bytes, subPrefix and planFolders are pure (no DOM) and tested from node.
function bytes(s) { return new TextEncoder().encode(s).length; }
function tidy(s) { return s.replace(/[\x00-\x1f\x7f\/\\:"<>|?*]/g, ' ').replace(/\.\.+/g, '.').replace(/\s+/g, ' ').replace(/^[. ]+/, '').trim(); }
function fit(s, room) { // to `room` bytes. Whole words go first, from the middle: a pack's names differ at the start and the end ("Kick ... 01")
  s = tidy(s);
  if (bytes(s) <= room) return s;
  const words = s.split(/(?<=[ _\-.])/); // each word keeps the mark after it
  while (words.length > 2 && bytes(words.join('')) > room) words.splice(Math.max(1, words.length - 2), 1);
  s = tidy(words.join(''));
  if (bytes(s) <= room) return s;
  const c = [...s], keep = Math.min(8, Math.floor(room / 3)), end = c.slice(c.length - keep).join(''); // still too long: letters go, the start and the end stay
  let head = c.slice(0, c.length - keep);
  while (head.length && bytes(head.join('').trimEnd() + end) > room) head.pop();
  return tidy(head.join('').trimEnd() + end);
}
// New folders nest one deep: inside the folder showing, where that is a first-level one.
function subPrefix(f) { return f && !f.includes('/') ? f + '/' : ''; }
// entries: [{file, path}], path as on the computer ("Pack/Drums/Kicks/808.wav"). loose: the folder
// here for files that came with no folder of their own (RECORDINGS GO IN: '', 'a' or 'a/b'). have:
// the names already on the handheld.
function planFolders(entries, loose, have) {
  const p = {jobs: [], other: 0, big: [], changed: 0, replaces: 0, tight: false, bytes: 0, folders: new Map()};
  const byDir = new Map();
  for (const e of entries) {
    const parts = e.path.split('/').filter(Boolean), file = parts.pop() || '', dir = parts.join('/');
    if (!/\.wav$/i.test(file) || file.startsWith('._')) { p.other++; continue; }
    if (e.file.size > 30 * 1048576) { p.big.push(e.path); continue; }
    if (!byDir.has(dir)) byDir.set(dir, []);
    byDir.get(dir).push({file: e.file, was: file, path: e.path});
  }
  // Where each folder there lands here. One folder goes under RECORDINGS GO IN's first level (with
  // MULTISAMPLES/Other chosen: beside Other, never mixed into it). Two keep both, whatever is chosen;
  // three or more flatten the rest into the second with spaces. A landing that is taken already in
  // this plan gets a number (landing in a folder on the card instead merges: that is how a set is
  // sent into MULTISAMPLES).
  const first = loose.split('/')[0], one = s => fit(s, 24) || 'imported';
  const landing = d => {
    if (!d) return loose;
    const segs = d.split('/');
    if (segs.length == 1) return first ? first + '/' + one(segs[0]) : one(segs[0]);
    if (segs.length == 2) return one(segs[0]) + '/' + one(segs[1]);
    return one(segs[0]) + '/' + one(segs.slice(1).join(' '));
  };
  const dirs = [...byDir.keys()].sort(), used = new Set(), named = new Map();
  for (const d of dirs) {
    let name = landing(d);
    for (let n = 2, plain = name; name && used.has(name.toLowerCase()); n++) {
      const cut = plain.lastIndexOf('/'), head = cut < 0 ? '' : plain.slice(0, cut + 1), tail = cut < 0 ? plain : plain.slice(cut + 1);
      name = head + fit(tail, 24 - 1 - String(n).length) + ' ' + n;
    }
    if (name) used.add(name.toLowerCase());
    named.set(d, name);
  }
  const taken = new Map(); // folder -> the names in it, in lower case (a card does not tell Kick from kick)
  const old = new Set((have || []).map(n => n.toLowerCase()));
  for (const d of dirs) {
    const folder = named.get(d), key = folder.toLowerCase();
    const room = folder ? Math.min(32, 63 - bytes(folder) - 1) : 56; // the whole name in 63 letters: long folders leave less
    if (room < 32) p.tight = true;
    if (!taken.has(key)) taken.set(key, new Set());
    const names = taken.get(key);
    if (!p.folders.has(folder)) p.folders.set(folder, {from: [], files: []});
    const row = p.folders.get(folder);
    row.from.push(d || '(loose files)');
    for (const f of byDir.get(d).sort((a, b) => a.was.localeCompare(b.was))) {
      const stem = f.was.replace(/\.wav$/i, '');
      let name = fit(stem, room) || 'recording';
      for (let n = 2, plain = name; names.has(name.toLowerCase()); n++) name = fit(plain, room - 1 - String(n).length) + ' ' + n;
      names.add(name.toLowerCase());
      const to = (folder ? folder + '/' : '') + name + '.wav', differs = name != stem, replaces = old.has(to.toLowerCase());
      p.changed += differs; p.replaces += replaces; p.bytes += f.file.size;
      row.files.push({was: f.was, name, differs});
      p.jobs.push({file: f.file, to, folder});
    }
  }
  return p;
}
// end plan-folders.js
function showPlan(p, title) {
  const box = $('plan'), n = p.jobs.length, mb = p.bytes / 1048576;
  box.textContent = '';
  box.append(el('h3', '', title + ': ' + n + ' recording' + (n == 1 ? '' : 's') + ' into ' + p.folders.size + ' folder' + (p.folders.size == 1 ? '' : 's') + ', ' + sizeText(p.bytes)));
  if (all.free >= 0 && mb > all.free) box.append(el('p', 'warn', 'TOO BIG FOR THE CARD: ' + sizeText(p.bytes) + ' to send, ' + all.free + ' MB free. Choose a smaller folder.'));
  else if (all.free >= 0) box.append(el('p', '', 'Free on the card: ' + (all.free >= 1024 ? (all.free / 1024).toFixed(1) + ' GB' : all.free + ' MB') + '.'));
  box.append(el('p', '', 'Folders keep their shape: one goes under RECORDINGS GO IN, two stay as they are, deeper ones flatten with spaces.'));
  if (p.changed) box.append(el('p', 'warn', p.changed + ' name' + (p.changed == 1 ? ' is' : 's are') + ' shortened or tidied to fit (32 letters at most' + (p.tight ? ', fewer with long folders' : '') + '). Open a folder below to see them.'));
  if (p.replaces) box.append(el('p', 'warn', p.replaces + ' will take the place of a recording of the same name already on the handheld.'));
  if (p.other) box.append(el('p', '', p.other + ' other file' + (p.other == 1 ? '' : 's') + ' left out (not .wav).'));
  if (p.big.length) box.append(el('p', 'warn', p.big.length + ' left out, over 30 MB: ' + p.big.slice(0, 5).join(', ') + (p.big.length > 5 ? ', ...' : '')));
  for (const [folder, row] of [...p.folders].sort((a, b) => a[0].localeCompare(b[0]))) {
    const d = el('details'), sum = el('summary'), changed = row.files.filter(f => f.differs).length;
    sum.append(el('b', '', folder ? folder.replace('/', ' / ') : 'UNSORTED'), el('span', '', row.files.length + ' file' + (row.files.length == 1 ? '' : 's') + (changed ? ', ' + changed + ' renamed' : '')), el('span', 'was', '  from ' + row.from.join(', ')));
    d.append(sum);
    d.addEventListener('toggle', () => { // a folder's files are drawn when it is opened: thousands stay quick
      if (!d.open || d.querySelector('ul')) return;
      const ul = el('ul');
      for (const f of row.files) { const li = el('li', '', f.name); if (f.differs) li.append(el('span', 'was', '   was ' + f.was)); ul.append(li); }
      d.append(ul);
    });
    box.append(d);
  }
  const line = el('div', 'line'), go = el('button', 'main', 'Send ' + n), no = el('button', '', 'Cancel');
  line.style.marginTop = '12px';
  go.id = 'planGo'; no.id = 'planNo';
  go.disabled = !n || (all.free >= 0 && mb > all.free);
  go.onclick = () => { box.classList.add('hid'); sendPlan(p, title); };
  no.onclick = () => { box.classList.add('hid'); box.textContent = ''; };
  line.append(go, no); box.append(line);
  box.classList.remove('hid');
  box.scrollTop = 0;
}
function sendPlan(p, title) {
  if (!p.jobs.length) return;
  const n = note(title, 'waiting', 'busy'), bar = el('div', 'bar'), fill = el('i'), stop = el('button', '', 'Stop');
  n.li.append(stop, bar); bar.append(fill); queued(n);
  const lot = {title, total: p.jobs.length, done: 0, failed: 0, silent: 0, bytes: p.bytes, sent: 0, n, stop, stopped: false};
  stop.onclick = () => { // what has gone stays; the rest is not sent
    if (lot.stopped) return;
    lot.stopped = true;
    n.what.textContent = title; n.li.className = 'no'; n.state.textContent = lot.done + ' saved, stopped with ' + (lot.total - lot.done - lot.failed) + ' not sent'; stop.remove();
  };
  for (const j of p.jobs) { queue.push({url: urlOf('samples', j.to), file: j.file, name: j.to, n, fill, lot}); if (j.folder) made.add(j.folder); }
  if (!busy) run();
}
// What was dropped, read to the bottom of every folder in it.
async function readDropped(roots) {
  const out = [];
  async function walk(entry, path) {
    if (entry.isFile) out.push({file: await new Promise((ok, no) => entry.file(ok, no)), path: path + entry.name});
    else if (entry.isDirectory) {
      const reader = entry.createReader();
      for (;;) { const some = await new Promise((ok, no) => reader.readEntries(ok, no)); if (!some.length) break; for (const e of some) await walk(e, path + entry.name + '/'); }
    }
  }
  for (const r of roots) await walk(r, '');
  return out;
}
function looseFolder() {
  if ($('into').value != NEW) return $('into').value;
  const typed = $('intoNew').value.trim();
  return typed && !wrongFolder(typed) ? typed : ''; // a new folder, or a folder/inner, typed but not made yet
}
$('pickFolder').onclick = () => $('dir').click();
$('dir').onchange = () => {
  const files = [...$('dir').files];
  if (files.length) showPlan(planFolders(files.map(f => ({file: f, path: f.webkitRelativePath || f.name})), looseFolder(), all.samples), 'folder ' + (files[0].webkitRelativePath || '').split('/')[0]);
  $('dir').value = '';
};

// ---- dropping: files from the computer, or a recording dragged to another folder ----
let over = null;
function mark(e) { if (over) over.classList.remove('over'); over = e; if (over) over.classList.add('over'); }
function ours(e) { return [...e.dataTransfer.types].some(t => t == 'Files' || t == 'text/x-recording'); }
document.addEventListener('dragstart', e => { const li = e.target.closest && e.target.closest('li.row'); if (li && li.dataset.kind == 'samples') { e.dataTransfer.setData('text/x-recording', li.dataset.name); e.dataTransfer.effectAllowed = 'move'; } });
document.addEventListener('dragover', e => { if (!ours(e)) return; e.preventDefault(); const moving = !e.dataTransfer.types.includes('Files'); mark(e.target.closest('.folder') || (moving ? null : $('drop'))); });
document.addEventListener('dragleave', e => { if (!e.relatedTarget) mark(null); });
document.addEventListener('drop', e => {
  if (!ours(e)) return;
  e.preventDefault(); mark(null);
  const sec = e.target.closest('.folder'), from = e.dataTransfer.getData('text/x-recording');
  if (from) { if (sec && sec.dataset.folder != split(from)[0]) move(from, (sec.dataset.folder ? sec.dataset.folder + '/' : '') + split(from)[1]); return; }
  // A folder among what was dropped: all of it is read, planned and shown before anything is sent.
  const roots = [...(e.dataTransfer.items || [])].map(i => i.webkitGetAsEntry && i.webkitGetAsEntry()).filter(Boolean);
  if (roots.some(r => r.isDirectory)) {
    const loose = sec ? sec.dataset.folder : looseFolder(), dirs = roots.filter(r => r.isDirectory);
    readDropped(roots).then(got => showPlan(planFolders(got, loose, all.samples), dirs.length == 1 ? 'folder ' + dirs[0].name : dirs.length + ' folders'), () => note('the folder', 'could not be read by the browser', 'no'));
    return;
  }
  const f = sec ? sec.dataset.folder : target();
  if (f != null) send([...e.dataTransfer.files], f);
});

// ---- play, delete, rename, move ----
function stop() { if (audio) { audio.pause(); URL.revokeObjectURL(audio.src); audio = null; } playing = ''; for (const b of document.querySelectorAll('button.play')) { b.textContent = 'play'; b.className = 'play'; } }
async function play(b, kind, name) {
  const key = kind + '/' + name, was = playing;
  stop();
  if (was == key) return;
  playing = key; b.textContent = '...';
  try {
    const got = await fetch(urlOf(kind, name));
    if (!got.ok) throw 0;
    const sound = new Blob([await got.arrayBuffer()], {type: 'audio/wav'}); // fetched whole, so every browser plays it
    if (playing != key) return;
    audio = new Audio(URL.createObjectURL(sound));
    audio.onended = stop;
    await audio.play();
    for (const p of document.querySelectorAll('button.play')) { const li = p.closest('li'); if (li.dataset.kind + '/' + li.dataset.name == key) { p.textContent = 'stop'; p.className = 'play on'; } }
  } catch (e) { if (playing == key) { stop(); note(name, 'this browser cannot play it', 'no'); } }
}
async function ask(method, kind, name, headers) {
  try { const r = await fetch(urlOf(kind, name), {method, headers}); return {ok: r.ok, text: (await r.text()).trim()}; }
  catch (e) { return {ok: false, text: 'no answer from the handheld'}; }
}
async function deleteFile(kind, name) {
  if (playing == kind + '/' + name) stop();
  const r = await ask('DELETE', kind, name);
  note(name, r.ok ? r.text : 'not deleted: ' + r.text, r.ok ? 'ok' : 'no');
  list();
}
async function moveOne(from, to) { // one move, and its line in the list; true if it went
  if (playing == 'samples/' + from) stop();
  const r = await ask('POST', 'samples', from, {'X-To': to.split('/').map(encodeURIComponent).join('/')});
  note(from + ' to ' + to, r.ok ? r.text : 'refused: ' + r.text, r.ok ? 'ok' : 'no');
  return r.ok;
}
async function move(from, to) { await moveOne(from, to); list(); }
function edit(li, moving) { // one small form for both: the name, and the folder
  const old = li.querySelector('.edit'); if (old) { old.remove(); return; }
  for (const e of document.querySelectorAll('.edit')) e.remove();
  const [f, file] = split(li.dataset.name), dot = file.lastIndexOf('.');
  const box = el('div', 'edit'), name = el('input'), sel = el('select'), fresh = el('input', 'hid'), save = btn('save', '', 'main'), cancel = btn('cancel', '');
  name.type = fresh.type = 'text'; name.value = file.slice(0, dot); name.maxLength = 56; fresh.maxLength = 49; fresh.placeholder = 'new folder, or folder/inner';
  folderSelect(sel, f);
  sel.onchange = () => { fresh.classList.toggle('hid', sel.value != NEW); if (sel.value == NEW) fresh.focus(); };
  const go = () => {
    const folder = sel.value == NEW ? fresh.value.trim() : sel.value, to = name.value.trim() + file.slice(dot);
    const bad = (folder && wrongFolder(folder) && 'folder: ' + wrongFolder(folder)) || wrong(to, 60) || tooLong(folder, to);
    if (bad) { note(li.dataset.name, bad, 'no'); return; }
    const whole = (folder ? folder + '/' : '') + to;
    if (whole == li.dataset.name) { box.remove(); return; }
    move(li.dataset.name, whole);
  };
  save.onclick = go; cancel.onclick = () => box.remove();
  box.onkeydown = e => { if (e.key == 'Enter') go(); if (e.key == 'Escape') box.remove(); };
  box.append(name, sel, fresh, save, cancel); li.append(box);
  li.draggable = false; // so the words in the box can be picked out with the mouse
  if (moving) sel.focus(); else { name.focus(); name.select(); }
}
// A new folder from the list of folders: named here, shown, and made on the card when the first recording lands in it.
function newFolder(b, prefix) {
  const box = el('div', 'edit'), name = el('input'), ok = btn('make', '', 'main'), no = btn('cancel', '');
  name.type = 'text'; name.maxLength = 49; name.placeholder = 'new folder, or folder/inner';
  if (prefix) name.value = prefix;
  const go = () => {
    const f = name.value.trim(), bad = f ? wrongFolder(f) : 'it needs a name';
    if (bad) { note('new folder', bad, 'no'); name.focus(); return; }
    made.add(f); shownFolder = f; draw();
  };
  ok.onclick = go; no.onclick = () => box.replaceWith(b);
  box.onkeydown = e => { if (e.key == 'Enter') go(); if (e.key == 'Escape') box.replaceWith(b); };
  box.append(name, ok, no); b.replaceWith(box); name.focus();
  if (prefix) name.setSelectionRange(name.value.length, name.value.length); // after PROPHET/: type brass
}
document.addEventListener('click', e => {
  const t = e.target.closest('[data-act]'); if (!t || !t.dataset.act) return;
  const li = t.closest('li.row'), sec = t.closest('.folder'), act = t.dataset.act;
  if (act == 'show') { shownFolder = sec.dataset.folder; if (filter) { filter = ''; $('find').value = ''; } drawRecordings(); $('recordings').scrollTop = 0; return; }
  if (act == 'newfolder') { newFolder(t); return; }
  if (act == 'newsub') { newFolder(t, sec.dataset.folder + '/'); return; }
  if (act == 'add') { e.stopPropagation(); pickFor = sec.dataset.folder; $('files').click(); return; }
  if (act == 'all') { // every recording in this folder (as the find box has narrowed it), or none of them
    const f = sec.dataset.folder, names = all.samples.filter(n => split(n)[0] == f && (!filter || n.toLowerCase().includes(filter)));
    const every = names.length && names.every(n => picked.has(n));
    for (const n of names) if (every) picked.delete(n); else picked.add(n);
    drawRecordings(); return;
  }
  if (act == 'delfolder') { // asks once more, there in its heading
    t.textContent = 'delete it'; t.className = 'sure'; t.dataset.act = 'surefolder';
    const keep = btn('keep', 'keepfolder'); t.after(keep);
    setTimeout(() => { if (t.isConnected && t.dataset.act == 'surefolder') { t.textContent = 'delete folder'; t.className = 'del'; t.dataset.act = 'delfolder'; keep.remove(); } }, 6000);
    return;
  }
  if (act == 'keepfolder') { const d = t.previousSibling; d.textContent = 'delete folder'; d.className = 'del'; d.dataset.act = 'delfolder'; t.remove(); return; }
  if (act == 'surefolder') { removeFolder(sec.dataset.folder); return; }
  if (!li) return;
  const kind = li.dataset.kind, name = li.dataset.name;
  if (act == 'play') play(t, kind, name);
  if (act == 'rename' || act == 'move') edit(li, act == 'move');
  if (act == 'delete') { // asks once more, there in the row
    t.textContent = 'delete it'; t.className = 'sure'; t.dataset.act = 'sure';
    const keep = btn('keep', 'keep'); t.after(keep);
    setTimeout(() => { if (t.isConnected && t.dataset.act == 'sure') { t.textContent = 'delete'; t.className = 'del'; t.dataset.act = 'delete'; keep.remove(); } }, 6000);
  }
  if (act == 'keep') { const d = t.previousSibling; d.textContent = 'delete'; d.className = 'del'; d.dataset.act = 'delete'; t.remove(); }
  if (act == 'sure') deleteFile(kind, name);
});
// SONGS, BOUNCES and CHORD PACKS share a plate, one at a time (the one last looked at is kept, in this browser).
function tab(name) {
  for (const b of document.querySelectorAll('[data-tab]')) b.setAttribute('aria-selected', b.dataset.tab == name);
  for (const p of document.querySelectorAll('[data-pane]')) p.hidden = p.dataset.pane != name;
  try { localStorage.setItem('apotheca.tab', name); } catch (e) {}
}
for (const b of document.querySelectorAll('[data-tab]')) b.onclick = () => tab(b.dataset.tab);
let lastTab = 'songs'; try { lastTab = localStorage.getItem('apotheca.tab') || 'songs'; } catch (e) {}
tab(['songs', 'bounces', 'chords'].includes(lastTab) ? lastTab : 'songs');
list();
</script></body></html>
)page";

// The SPEED TEST's page: /bench's rows as they come, in plates.
const char* const kSpeedPage = R"page(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Apotheca speed test</title>
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 40'%3E%3Ccircle cx='20' cy='20' r='18' fill='%2317120d' stroke='%23c9a15a' stroke-width='3'/%3E%3Cpath d='M20 9 30 28H10z' fill='none' stroke='%23e3c47f' stroke-width='3'/%3E%3C/svg%3E">
<style>@@LOOK@@
.wrap{padding:14px 16px 24px}
.status{display:flex;flex-wrap:wrap;align-items:center;gap:8px 14px;margin-bottom:14px}
.status .what{font-size:16px;letter-spacing:.08em;text-transform:uppercase}
.status .say{margin:0}
#rows{columns:3 380px;column-gap:14px}
.part{break-inside:avoid;margin:0 0 14px;padding:12px 14px}
.part h2{font-weight:normal;font-size:14px;letter-spacing:.12em;text-transform:uppercase;color:var(--brass2);margin:0 0 8px;padding-bottom:6px;border-bottom:1px solid rgba(201,161,90,.32)}
.part table{width:100%;border-collapse:collapse;font-size:15px}
.part td{font-family:var(--data);padding:3px 0;border-bottom:1px solid rgba(75,61,47,.5);vertical-align:top}
.part td+td{text-align:right;color:var(--teal);padding-left:12px;white-space:nowrap}
.part p{margin:2px 0;font:15px var(--data);color:var(--text);white-space:pre-wrap}
.top nav{margin-left:auto}
</style></head><body>
<header class="top">
 <a class="brand" id="home" href="#">@@BRAND@@<span class="page">SPEED TEST</span></a>
 <div class="chips"><span class="chip" id="version"></span></div>
 <nav><a class="btn" id="files" href="#">Files</a><a class="btn" id="save" href="#" download="apotheca speed test.txt">Save as text</a></nav>
</header>
<div class="wrap">
 <div class="status"><span class="lamp busy" id="lamp"></span><span class="what" id="what">timing</span><p class="say" id="says"></p></div>
 <div id="rows"></div>
</div>
<script>@@FONT@@
// The speed test's rows as they are timed (/bench sends them a line at a time), put in plates: a line
// that does not start with a space and ends in ":" begins a part; an indented one is a row, its name
// and its numbers cut where two spaces or more stand between them.
const base = location.pathname.replace(/\/speed\/?$/, '');
const $ = id => document.getElementById(id);
$('home').href = $('files').href = base + '/';
let said = ''; // every line as it came, for SAVE AS TEXT (a second /bench would time it all again)
$('save').onclick = () => { $('save').href = URL.createObjectURL(new Blob([said], {type: 'text/plain'})); };
function el(tag, cls, text) { const e = document.createElement(tag); if (cls) e.className = cls; if (text != null) e.textContent = text; return e; }
let part = null, lines = 0;
function partOf(title) { const p = el('section', 'plate part'); p.append(el('h2', '', title)); part = p; $('rows').append(p); return p; }
function line(s) {
  said += s + '\n';
  if (!s.trim()) return;
  lines++;
  if (lines == 1 && /^Apotheca build /.test(s)) { $('version').textContent = s.replace(/^Apotheca build /, 'build '); return; }
  if (s == '(done)') { $('lamp').className = 'lamp ok'; $('what').textContent = 'done'; $('says').textContent = ''; return; }
  if (/^\(.*\)$/.test(s)) { $('lamp').className = 'lamp no'; $('what').textContent = s.slice(1, -1); $('says').textContent = ''; return; }
  if (/^The rows come/.test(s)) { $('says').textContent = s; return; }
  if (!/^\s/.test(s) && /:$/.test(s)) { partOf(s.slice(0, -1)); return; }
  const p = part || partOf('the device');
  const m = /^\s+(.*?\S)\s{2,}(\S.*)$/.exec(s);
  if (m) { let t = p.querySelector('table'); if (!t) p.append(t = el('table')); const tr = el('tr'); tr.append(el('td', '', m[1]), el('td', '', m[2])); t.append(tr); }
  else p.append(el('p', '', s.trim()));
}
(async () => {
  try {
    const r = await fetch(base + '/bench', {cache: 'no-store'});
    const reader = r.body.getReader(), words = new TextDecoder();
    let held = '';
    for (;;) {
      const {done, value} = await reader.read();
      if (done) break;
      held += words.decode(value, {stream: true});
      const cut = held.split('\n'); held = cut.pop();
      cut.forEach(line);
    }
    line(held);
    if ($('lamp').classList.contains('busy')) { $('lamp').className = 'lamp no'; $('what').textContent = 'the speed test did not finish'; }
  } catch (e) { $('lamp').className = 'lamp no'; $('what').textContent = 'no answer from the handheld'; }
})();
</script></body></html>
)page";

// The door: a browser at the address with no number, or a wrong one, is asked for it (still a 403).
const char* const kDoorPage = R"page(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Apotheca</title>
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 40'%3E%3Ccircle cx='20' cy='20' r='18' fill='%2317120d' stroke='%23c9a15a' stroke-width='3'/%3E%3Cpath d='M20 9 30 28H10z' fill='none' stroke='%23e3c47f' stroke-width='3'/%3E%3C/svg%3E">
<style>@@LOOK@@
body{min-height:100vh;display:flex;align-items:center;justify-content:center;padding:16px}
.door{width:min(440px,100%);text-align:center;padding:26px 24px 22px}
.door .brand{justify-content:center;margin-bottom:18px}
.door .brand .emblem{width:54px;height:54px}
.door p{margin:8px 0;font-size:16px}
form{display:flex;gap:8px;justify-content:center;margin:18px 0 8px}
#pin{width:7.5em;font-size:26px;letter-spacing:.3em;text-align:center;padding:6px 4px 6px 12px}
#wrongNumber{color:var(--warn)}
</style></head><body>
<main class="plate door">
 <div class="brand">@@BRAND@@</div>
 <p id="wrongNumber" hidden>That number is not the one on the screen.</p>
 <p>Open the address shown on the Apotheca screen, with its four-digit number.</p>
 <form id="go"><input id="pin" type="text" inputmode="numeric" pattern="[0-9]*" maxlength="4" autocomplete="off" aria-label="the four-digit number" placeholder="0000" autofocus><button class="main">Open</button></form>
 <p class="say">The number is on the handheld, after the address (SET, WIFI PAGE). Five wrong numbers and the page waits a minute.</p>
</main>
<script>
// (No lettering loaded here: asking for /NUMBER/font.ttf with a wrong number would count as another try.)
// A number in the address that was not the right one: said so. (The server counts it; this only reads the address.)
if (/^\/\d+\/?$/.test(location.pathname)) document.getElementById('wrongNumber').hidden = false;
document.getElementById('go').onsubmit = e => {
  e.preventDefault();
  const n = document.getElementById('pin').value.replace(/\D/g, '');
  if (n.length) location.href = '/' + n + '/';
};
</script></body></html>
)page";

// Each page with its look filled in, once (a function's own static is made once, whichever thread asks first).
const std::string& pageWithLook(int which) {
    static const std::string pages[] = {withWebLook(kPage), withWebLook(kSpeedPage), withWebLook(kDoorPage), withWebLook(kDesignPage)};
    return pages[which];
}
enum { kFilesPage, kSpeedTestPage, kDoorWayPage, kDesignerPage };

bool sendAll(int fd, const char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t sent = ::send(fd, data, size, MSG_NOSIGNAL);
        if (sent <= 0) return false;
        data += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
}

// `keep`: the browser may keep it (the lettering: the same bytes every time); everything else is asked for afresh.
void reply(int fd, const char* status, const char* type, const std::string& body, bool keep = false) {
    char head[256];
    const int n = std::snprintf(head, sizeof head,
                                "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\nCache-Control: %s\r\n\r\n", status,
                                type, body.size(), keep ? "private, max-age=31536000, immutable" : "no-store");
    if (sendAll(fd, head, static_cast<std::size_t>(n))) sendAll(fd, body.data(), body.size());
}

std::string unescape(const std::string& in) { // %20 and the like
    std::string out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size() + 0 && std::isxdigit(static_cast<unsigned char>(in[i + 1])) && std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
            out += static_cast<char>(std::strtol(in.substr(i + 1, 2).c_str(), nullptr, 16));
            i += 2;
        } else {
            out += in[i];
        }
    }
    return out;
}

std::vector<std::string> filesEnding(const std::string& folder, const std::string& ending) {
    std::vector<std::string> names;
    if (DIR* dir = folder.empty() ? nullptr : opendir(folder.c_str())) {
        while (const dirent* entry = readdir(dir)) {
            const std::string file = entry->d_name;
            if (!safeFileName(file, ending).empty()) names.push_back(file);
        }
        closedir(dir);
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool exists(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

std::string jsonList(const std::vector<std::string>& names) {
    std::string out = "[";
    for (std::size_t i = 0; i < names.size(); ++i) {
        out += i ? ",\"" : "\"";
        for (char c : names[i]) {
            if (c == '"' || c == '\\') out += '\\';
            out += c;
        }
        out += "\"";
    }
    return out + "]";
}

// How big each of these files is, in bytes, in the same order.
std::string jsonSizes(const std::string& folder, const std::vector<std::string>& names) {
    std::string out = "[";
    for (std::size_t i = 0; i < names.size(); ++i) {
        struct stat info;
        const bool there = stat((folder + "/" + names[i]).c_str(), &info) == 0;
        out += (i ? "," : "") + std::to_string(there ? static_cast<long long>(info.st_size) : 0LL);
    }
    return out + "]";
}

// Megabytes left on the card these folders are on; -1 if that cannot be told.
long long megabytesFree(const std::string& folder) {
    struct statvfs card;
    if (folder.empty() || statvfs(folder.c_str(), &card) != 0) return -1;
    return static_cast<long long>(static_cast<unsigned long long>(card.f_bavail) * card.f_frsize / (1024ull * 1024ull));
}

// A file that is really there, as itself: not a link to somewhere else, and
// (for "folder/name" or "folder/inner/name") not inside a link either. Only such a file is deleted or moved.
bool realFile(const std::string& folder, const std::string& name) {
    struct stat info;
    for (std::size_t slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1))
        if (lstat((folder + "/" + name.substr(0, slash)).c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) return false;
    return lstat((folder + "/" + name).c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

// The folders a recording's name asks for, made if they are not there (the outer one first), and
// each one made just now kept in `made`. False if one of them is not a folder that can be used (a link, a file).
// A folder that loses its last recording is KEPT (owner, 2026-11-15: "Keep them"), as on the
// handheld: a folder goes only when it is deleted on purpose (DELETE /folders/...).
bool foldersMade(const std::string& folder, const std::string& name, std::vector<std::string>& made) {
    for (std::size_t slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1)) {
        const std::string inside = folder + "/" + name.substr(0, slash);
        struct stat there;
        if (mkdir(inside.c_str(), 0755) == 0) made.push_back(inside); // (fine if it is already there)
        if (lstat(inside.c_str(), &there) != 0 || !S_ISDIR(there.st_mode)) return false;
    }
    return true;
}
// What was refused does not leave the folders made for it on the way (the inner first); a folder
// that was there before is never touched.
void dropMade(const std::vector<std::string>& made) {
    for (std::size_t i = made.size(); i-- > 0;) rmdir(made[i].c_str()); // does nothing while anything is in it
}

// A folder of the recordings by its whole name ("kicks", "drums/kicks"), two deep at most, each part
// a plain name: "" if it is not one this takes.
std::string safeFolderPath(const std::string& fromAddress) {
    const std::string name = unescape(fromAddress);
    std::size_t parts = 0;
    for (std::size_t from = 0; from <= name.size();) {
        const std::size_t end = std::min(name.find('/', from), name.size());
        if (!plainName(name.substr(from, end - from), 24) || ++parts > 2) return "";
        from = end + 1;
    }
    return name;
}

// A song deleted from the page goes where one deleted on the handheld goes:
// into "deleted" in the song folder, with its revs (binSong in song_file.cpp).
// It is deleted if the song itself has gone from the folder (a rev that would not move stays behind).
bool binSongFile(const std::string& folder, const std::string& file) {
    binSong(folder, file.substr(0, file.size() - 5));
    struct stat info;
    return lstat((folder + "/" + file).c_str(), &info) != 0;
}

// What a request says after `name` in its headers ("x-to"), or "" if it does not say.
std::string headerValue(const std::string& head, const std::string& name) {
    std::string lower = head;
    for (char& c : lower) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    const std::size_t at = lower.find("\r\n" + name + ":");
    if (at == std::string::npos) return "";
    std::size_t from = at + name.size() + 3, to = head.find("\r\n", from);
    if (to == std::string::npos) to = head.size();
    while (from < to && head[from] == ' ') ++from;
    while (to > from && head[to - 1] == ' ') --to;
    return head.substr(from, to - from);
}

// A value in an address's query ("bounces=1&date=2026-12-01"), as written: "" if it is not there.
std::string queryValue(const std::string& query, const std::string& name) {
    for (std::size_t from = 0; from <= query.size();) {
        const std::size_t end = std::min(query.find('&', from), query.size());
        const std::string pair = query.substr(from, end - from);
        if (pair.compare(0, name.size() + 1, name + "=") == 0) return pair.substr(name.size() + 1);
        from = end + 1;
    }
    return "";
}

// "2026-12-01": four digits, two, two, with a month and a day that can be.
bool dateOk(const std::string& d) {
    if (d.size() != 10 || d[4] != '-' || d[7] != '-') return false;
    for (std::size_t i : {0, 1, 2, 3, 5, 6, 8, 9})
        if (d[i] < '0' || d[i] > '9') return false;
    const int month = std::atoi(d.substr(5, 2).c_str()), day = std::atoi(d.substr(8, 2).c_str());
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

} // namespace

bool isProgramForThisMachine(const std::string& b) {
#if defined(__aarch64__)
    const unsigned machine = 183; // 64-bit ARM: the handheld
#elif defined(__x86_64__)
    const unsigned machine = 62;  // a desk computer, for testing
#else
    const unsigned machine = 0;   // unknown here: nothing is accepted
#endif
    if (b.size() < 64u * 1024u) return false; // Apotheca is hundreds of kilobytes
    const auto byte = [&](std::size_t i) { return static_cast<unsigned>(static_cast<unsigned char>(b[i])); };
    if (byte(0) != 0x7F || b[1] != 'E' || b[2] != 'L' || b[3] != 'F') return false; // the format Linux programs are in
    if (byte(4) != 2 || byte(5) != 1) return false;                                 // 64-bit, low byte first
    const unsigned type = byte(16) | byte(17) << 8, made = byte(18) | byte(19) << 8;
    return machine != 0 && made == machine && (type == 2 || type == 3);            // a program, for this processor
}

// A name with nothing in it that could reach outside its folder or upset a card's file system.
bool plainName(const std::string& name, std::size_t longest) {
    if (name.empty() || name.size() > longest || name[0] == '.' || name[0] == ' ') return false;
    for (char c : name)
        if (static_cast<unsigned char>(c) < 32 || c == 127 || c == '/' || c == '\\' || c == ':' || c == '"' || c == '<' || c == '>' || c == '|' || c == '?' || c == '*') return false;
    return name.find("..") == std::string::npos;
}

std::string safeFileName(const std::string& fromAddress, const std::string& ending) {
    const std::string name = unescape(fromAddress);
    if (name.size() <= ending.size() || !plainName(name, 60)) return "";
    std::string end = name.substr(name.size() - ending.size());
    for (char& c : end) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return end == ending ? name : "";
}

// A recording may be in a folder, or in a folder in a folder: "kicks/808.wav",
// "drums/kicks/808.wav" (two levels and no further). Each folder and the file
// are held to the same rules, and the whole of it, without its ending, must be a
// name a song can keep (sampleNameOk: kSampleNameRoom). "" if it is not such a name.
std::string safeSamplePath(const std::string& fromAddress) {
    const std::string name = unescape(fromAddress);
    const std::size_t slash = name.rfind('/');
    if (slash == std::string::npos) return safeFileName(fromAddress, ".wav");
    const std::string folders = name.substr(0, slash), file = name.substr(slash + 1);
    for (std::size_t from = 0; from <= folders.size();) {
        const std::size_t end = std::min(folders.find('/', from), folders.size());
        if (!plainName(folders.substr(from, end - from), 24)) return "";
        from = end + 1;
    }
    if (file.size() <= 4 || !plainName(file, 60)) return ""; // (as long as a loose one: the handheld carries any recording into a folder, and the whole is held below)
    std::string end = file.substr(file.size() - 4);
    for (char& c : end) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return end == ".wav" && sampleNameOk(name.substr(0, name.size() - 4)) ? name : ""; // (which is also what holds it to two folders)
}

namespace {
std::vector<std::string> plainFoldersIn(const std::string& folder) {
    std::vector<std::string> folders;
    if (DIR* dir = folder.empty() ? nullptr : opendir(folder.c_str())) {
        while (const dirent* entry = readdir(dir)) {
            struct stat info;
            const std::string name = entry->d_name;
            if (plainName(name, 24) && stat((folder + "/" + name).c_str(), &info) == 0 && S_ISDIR(info.st_mode)) folders.push_back(name);
        }
        closedir(dir);
    }
    std::sort(folders.begin(), folders.end());
    return folders;
}
} // namespace

// The folders inside the recordings, empty ones too: each, then the folders inside it ("drums", "drums/kicks").
std::vector<std::string> foldersIn(const std::string& folder) {
    std::vector<std::string> folders;
    for (const std::string& inside : plainFoldersIn(folder)) {
        folders.push_back(inside);
        for (const std::string& under : plainFoldersIn(folder + "/" + inside)) folders.push_back(inside + "/" + under);
    }
    return folders;
}

// The recordings: the loose ones, then those in each folder as "folder/name.wav" (and "folder/inner/name.wav").
std::vector<std::string> recordingsIn(const std::string& folder) {
    std::vector<std::string> names = filesEnding(folder, ".wav");
    for (const std::string& inside : foldersIn(folder))
        for (const std::string& file : filesEnding(folder + "/" + inside, ".wav"))
            if (file.size() <= 60 && sampleNameOk(inside + "/" + file.substr(0, file.size() - 4))) names.push_back(inside + "/" + file); // (only what the page could ask for by name)
    return names;
}

// A chord pack on the card that is a shipped one's copy (the card image and the port put them there):
// its JSON with the spaces between its parts taken out, as tools/chord_packs.py compiles it in, is a
// shipped one's text. Not the player's, so not in a backup (a later build's own pack is not put back
// over by an old copy).
bool isShippedPackCopy(const std::string& text) {
    std::string tight;
    bool inside = false, escaped = false;
    for (char c : text) {
        if (inside) {
            tight += c;
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') inside = false;
        } else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            tight += c;
            if (c == '"') inside = true;
        }
    }
    for (const std::string& shipped : shippedPackTexts())
        if (tight == shipped) return true;
    return false;
}

namespace {
bool endsWithCase(const std::string& s, const std::string& end) {
    if (s.size() < end.size()) return false;
    for (std::size_t i = 0; i < end.size(); ++i) {
        char c = s[s.size() - end.size() + i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if (c != end[i]) return false;
    }
    return true;
}
} // namespace

// BACK UP's parts, in the order sent: the small files first (the songs, a moment after the save
// asked for), then the recordings, then the bounces. The rules are the page's own: only what the
// page could have sent or fetched by that name.
std::vector<backup::Part> backupParts(const std::string& songs, const std::string& presets, const std::string& chords, const std::string& program,
                                      const std::string& samples, const std::string& bounces, std::mutex* songLock) {
    std::vector<backup::Part> parts;
    backup::Part p;
    p.folder = songs, p.as = "songs", p.lock = songLock;
    p.kindOf = [](const std::string& f) { return safeFileName(f, ".song") == f ? "songs" : safeFileName(f, ".rev") == f ? "revs" : ""; };
    parts.push_back(p);
    p = backup::Part();
    p.folder = presets, p.as = "presets";
    p.kindOf = [](const std::string& f) -> std::string {
        if (safeFileName(f, ".kit") == f) return "kits";
        if (safeFileName(f, ".sampler") == f) return "presets";
        for (int i = 0; i < kInstrumentCount; ++i)
            if (kInstruments[i].presetEnding && safeFileName(f, kInstruments[i].presetEnding) == f) return "presets";
        return "";
    };
    parts.push_back(p);
    p = backup::Part();
    p.folder = chords, p.as = "chords";
    p.kindOf = [](const std::string& f) { return safeFileName(f, ".json") == f ? "chord packs" : ""; };
    p.quietlyOut = [](const std::string&, const std::string& onCard) {
        struct stat info;
        if (stat(onCard.c_str(), &info) != 0 || info.st_size > 1024 * 1024) return false; // (no shipped pack is near a megabyte)
        std::string text;
        return readTextFile(onCard, text) && isShippedPackCopy(text);
    };
    parts.push_back(p);
    p = backup::Part();
    p.folder = program, p.quiet = true; // the program's own folder: only these two, never controls.txt
    p.kindOf = [](const std::string& f) { return f == "settings.txt" || f == "volume.txt" ? "settings" : ""; };
    parts.push_back(p);
    p = backup::Part();
    p.folder = samples, p.as = "samples", p.depth = 2, p.folders = true;
    p.kindOf = [](const std::string& f) { return endsWithCase(f, ".wav") && safeSamplePath(f) == f ? "recordings" : ""; };
    p.folderOk = [](const std::string& f) {
        const std::size_t slash = f.rfind('/');
        return plainName(slash == std::string::npos ? f : f.substr(slash + 1), 24);
    };
    parts.push_back(p);
    p = backup::Part();
    p.folder = bounces, p.as = "bounces"; // ("" when not asked for: a part with no folder gives nothing)
    p.kindOf = [](const std::string& f) { return safeFileName(f, ".wav") == f || safeFileName(f, ".mid") == f ? "bounces" : ""; };
    parts.push_back(p);
    return parts;
}

std::string backupKindOf(const std::string& path) {
    if (path.empty() || path.size() > 512) return "";
    if (path.back() == '/') { // a folder: only the recordings' own, one or two deep (the backup keeps them, empty ones too)
        if (path.size() <= 9 || path.compare(0, 8, "samples/") != 0) return "";
        const std::string inside = path.substr(8, path.size() - 9);
        return safeFolderPath(inside) == inside ? "folders" : "";
    }
    const std::size_t slash = path.find('/');
    const std::string as = slash == std::string::npos ? "" : path.substr(0, slash), rest = slash == std::string::npos ? path : path.substr(slash + 1);
    // The backup's own parts and rules: a restore writes only what a backup could hold. The program's part takes
    // settings.txt and volume.txt and nothing else (never controls.txt), and no part is "wifi" (never the saved
    // networks, with their passwords: owner, 2026-12-01).
    for (const backup::Part& part : backupParts("-", "-", "-", "-", "-", "-", nullptr))
        if (part.as == as && part.kindOf) return part.kindOf(rest);
    return "";
}

bool pageCanBeReachedOn(const std::string& name) {
    // The phone's: pdp_ip is mobile data, utun and ipsec are VPN tunnels, awdl and llw AirDrop's own link, anpi the
    // phone's link to a Mac. Its WiFi is en0. No Linux interface is named so: the handheld's choice is as before.
    for (const char* skipped : {"pdp_ip", "utun", "ipsec", "awdl", "llw", "anpi"})
        if (name.compare(0, std::strlen(skipped), skipped) == 0) return false;
    return true;
}

std::string withoutProgramParts(const std::string& page) {
    std::string bare = page;
    const struct { const char* was; const char* is; } hidden[] = {
        {"<a class=\"btn\" id=\"bench\"", "<a class=\"btn hid\" id=\"bench\""},
        {"<button id=\"openUpdate\" class=\"violet\">", "<button id=\"openUpdate\" class=\"violet hid\">"},
    };
    for (const auto& h : hidden) {
        const std::size_t at = bare.find(h.was);
        if (at != std::string::npos) bare.replace(at, std::strlen(h.was), h.is);
    }
    return bare;
}

unsigned crc32Of(const void* data, std::size_t size, unsigned crc) {
    static const struct Table {
        unsigned t[256];
        Table() {
            for (unsigned n = 0; n < 256; ++n) {
                unsigned c = n;
                for (int k = 0; k < 8; ++k) c = c & 1u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                t[n] = c;
            }
        }
    } table;
    const unsigned char* b = static_cast<const unsigned char*>(data);
    crc = ~crc;
    for (std::size_t i = 0; i < size; ++i) crc = table.t[(crc ^ b[i]) & 0xFFu] ^ (crc >> 8);
    return ~crc;
}

bool settingsTextOk(const std::string& text) {
    if (text.empty() || text.size() > 4096) return false;
    for (std::size_t from = 0; from < text.size();) {
        std::size_t end = text.find('\n', from);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(from, end - from);
        from = end + 1;
        if (line.empty()) continue;
        const std::size_t space = line.find(' ');
        if (space == 0 || space == std::string::npos || space > 24) return false;
        for (std::size_t i = 0; i < space; ++i)
            if (line[i] < 'a' || line[i] > 'z') return false;
        std::size_t at = space + 1;
        if (at < line.size() && line[at] == '-') ++at;
        if (at >= line.size() || line.size() - at > 6) return false;
        for (; at < line.size(); ++at)
            if (line[at] < '0' || line[at] > '9') return false;
    }
    return true;
}

bool volumeTextOk(const std::string& text) {
    std::string digits = text;
    if (!digits.empty() && digits.back() == '\n') digits.pop_back();
    if (digits.empty() || digits.size() > 3) return false;
    for (char c : digits)
        if (c < '0' || c > '9') return false;
    return std::atoi(digits.c_str()) <= 100;
}

int Transfer::saveWaitMs = 10000;

float Transfer::backupPart() const {
    if (!backingUp_.load()) return -1.f;
    const unsigned long long total = backupTotal_.load();
    return total == 0 ? 0.f : static_cast<float>(static_cast<double>(backupSent_.load()) / static_cast<double>(total));
}

std::string Transfer::backupPlanJson(bool bounces) {
    std::vector<backup::Part> parts = backupParts(songs_, presets_, chords_, program_, samples_, bounces_, &songFiles_);
    backup::Plan left; // what ticking "include bounces" would add, when it is not ticked
    if (!bounces && !bounces_.empty()) left = backup::planBackup({parts.back()}), parts.pop_back();
    const backup::Plan plan = backup::planBackup(parts);
    std::string out = "{\"kinds\":[";
    for (std::size_t i = 0; i < plan.counts.size(); ++i)
        out += (i ? "," : "") + std::string("{\"kind\":\"") + plan.counts[i].kind + "\",\"files\":" + std::to_string(plan.counts[i].files) + ",\"bytes\":" + std::to_string(plan.counts[i].bytes) + "}";
    // "bytes": the tar's length near enough (BACKUP.txt's own text changes it by a few bytes).
    const std::string said = backup::backupText(plan, kVersion, "0000-00-00", {});
    out += "],\"folders\":" + std::to_string(plan.folders) + ",\"leftOut\":" + std::to_string(plan.leftOut.size()) + ",\"bytes\":" + std::to_string(plan.tarBytes(said)) +
           ",\"build\":\"" + std::string(kVersion) + "\",\"bouncesLeft\":{\"files\":" + std::to_string(left.items.size()) + ",\"bytes\":" + std::to_string(left.fileBytes()) + "}}";
    return out;
}

void Transfer::sendBackup(int fd, bool bounces, std::string date) {
    // What is owed first: the open song and the settings, written by the app thread (it is the one that
    // has them). Asked, and waited for a while; a handheld that does not answer is said in BACKUP.txt.
    const unsigned asked = saveAsked_.fetch_add(1) + 1;
    const auto from = std::chrono::steady_clock::now();
    bool answered = false;
    while (!stopped()) {
        if (static_cast<int>(saveDone_.load() - asked) >= 0) {
            answered = true;
            break;
        }
        if (std::chrono::steady_clock::now() - from >= std::chrono::milliseconds(saveWaitMs)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::vector<std::string> notes;
    if (!bounces) notes.push_back("Bounces were left out (the box was not ticked).");
    if (!answered) notes.push_back("The handheld did not answer in time when asked to save: the open song may be missing its last few seconds.");
    const backup::Plan plan = backup::planBackup(backupParts(songs_, presets_, chords_, program_, samples_, bounces ? bounces_ : "", &songFiles_));
    const std::string said = backup::backupText(plan, kVersion, date, notes);
    const unsigned long long total = plan.tarBytes(said);
    backupTotal_.store(total);
    char head[512];
    const int n = std::snprintf(head, sizeof head,
                                "HTTP/1.1 200 OK\r\nContent-Type: application/x-tar\r\nContent-Length: %llu\r\nContent-Disposition: attachment; filename=\"apotheca-backup-%s-build%s.tar\"\r\n"
                                "Connection: close\r\nCache-Control: no-store\r\n\r\n",
                                total, date.c_str(), kVersion);
    if (!stopped() && sendAll(fd, head, static_cast<std::size_t>(n)))
        backup::writeTar(plan, said, [fd](const char* data, std::size_t size) { return sendAll(fd, data, size); }, &stopping_, &backupSent_);
    shutdown(fd, SHUT_WR);
    timeval brief = {0, 200000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &brief, sizeof brief);
    char rest[512];
    for (int i = 0; i < 5 && !stopped() && recv(fd, rest, sizeof rest, 0) > 0; ++i) {}
    {
        std::lock_guard<std::mutex> lock(servingMutex_);
        backupConnection_ = -1;
        close(fd);
    }
    backingUp_.store(false);
}

// ---- RESTORE ----
namespace {
// A name taken in `folder`, in any case ("Kick.wav" takes "kick.wav": a card may not tell them apart).
bool takenAnyCase(const std::string& folder, const std::string& name) {
    const std::size_t slash = name.rfind('/');
    const std::string where = slash == std::string::npos ? folder : folder + "/" + name.substr(0, slash), leaf = slash == std::string::npos ? name : name.substr(slash + 1);
    const auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        return s;
    };
    const std::string want = lower(leaf);
    bool taken = false;
    if (DIR* dir = opendir(where.c_str())) {
        while (const dirent* entry = readdir(dir))
            if (lower(entry->d_name) == want) taken = true;
        closedir(dir);
    }
    return taken;
}
// The folder a file was renamed into, written to the card now (as writeTextFile does).
void syncFolderOf(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    const int dir = open(slash == std::string::npos ? "." : path.substr(0, slash).c_str(), O_RDONLY | O_CLOEXEC);
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
}
bool fileStarts(const std::string& path, const char* head) {
    const std::size_t n = std::strlen(head);
    std::string got(n, '\0');
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    const bool ok = std::fread(&got[0], 1, n, f) == n;
    std::fclose(f);
    return ok && got == head;
}
std::string jsonText(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}
} // namespace

std::vector<backup::Part> Transfer::restoreParts() {
    std::vector<backup::Part> parts = backupParts(songs_, presets_, chords_, program_, samples_, bounces_, &songFiles_);
    for (backup::Part& part : parts) part.quietlyOut = nullptr; // a shipped pack's copy on the card is still a file of that name
    return parts;
}

std::string Transfer::restoreCardJson() {
    const backup::Plan plan = backup::planBackup(restoreParts());
    std::string files = "[", folders = "[";
    for (const backup::Item& item : plan.items) {
        if (item.source.empty()) folders += (folders.size() > 1 ? "," : "") + jsonText(item.path);
        else files += (files.size() > 1 ? ",[" : "[") + jsonText(item.path) + "," + std::to_string(item.size) + "]";
    }
    std::string endings = "[\".sampler\",\".kit\"";
    for (int i = 0; i < kInstrumentCount; ++i)
        if (kInstruments[i].presetEnding) endings += "," + jsonText(kInstruments[i].presetEnding);
    std::string open;
    {
        std::lock_guard<std::mutex> hold(openMutex_);
        open = openSong_;
    }
    return "{\"build\":\"" + std::string(kVersion) + "\",\"free\":" + std::to_string(megabytesFree(exists(samples_) ? samples_ : songs_)) + ",\"open\":" + jsonText(open) +
           ",\"endings\":" + endings + "],\"files\":" + files + "],\"folders\":" + folders + "]}";
}

void Transfer::answerRestore(int fd, const std::string& method, const std::string& path, const std::string& query, const std::string& head, std::string body,
                             std::chrono::steady_clock::time_point started) {
    // Where a path inside the backup is on the card: its part's folder and the name inside it.
    const auto placeOf = [&](const std::string& inside, std::string& folder, std::string& name) {
        const std::size_t slash = inside.find('/');
        const std::string as = slash == std::string::npos ? "" : inside.substr(0, slash);
        name = slash == std::string::npos ? inside : inside.substr(slash + 1);
        folder = as.empty() ? program_ : as == "samples" ? samples_ : as == "songs" ? songs_ : as == "presets" ? presets_ : as == "chords" ? chords_ : as == "bounces" ? bounces_ : "";
        return !folder.empty();
    };
    const auto openSongIs = [&](const std::string& file) { // the song open on the handheld (case not counted)
        std::string open;
        {
            std::lock_guard<std::mutex> hold(openMutex_);
            open = openSong_.empty() ? "" : openSong_ + ".song";
        }
        std::string a = file;
        for (char& c : a) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        for (char& c : open) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        return !open.empty() && a == open;
    };

    if (path == "/restore/card") {
        if (method != "GET") return reply(fd, "405 Not Allowed", "text/plain", "only GET\n");
        return reply(fd, "200 OK", "application/json", restoreCardJson());
    }
    if (path == "/restore/sum") { // SAME or not: the card's file, read here (the server's thread, never the app's)
        if (method != "GET") return reply(fd, "405 Not Allowed", "text/plain", "only GET\n");
        const std::string inside = unescape(queryValue(query, "path")), kind = backupKindOf(inside);
        std::string folder, name;
        if (kind.empty() || kind == "folders" || !placeOf(inside, folder, name)) return reply(fd, "400 Bad Request", "text/plain", "not a file a backup holds\n");
        if (!realFile(folder, name)) return reply(fd, "404 Not Found", "text/plain", "no such file\n");
        int file = -1;
        {
            std::unique_lock<std::mutex> songs(songFiles_, std::defer_lock);
            if (kind == "songs" || kind == "revs") songs.lock(); // only to open it: a song is renamed over whole
            file = open((folder + "/" + name).c_str(), O_RDONLY | O_CLOEXEC);
        }
        if (file < 0) return reply(fd, "404 Not Found", "text/plain", "no such file\n");
        std::unique_ptr<char[]> buffer(new char[backup::kBlock]);
        unsigned crc = 0;
        unsigned long long size = 0;
        for (;;) {
            if (stopped()) {
                close(file);
                return;
            }
            const ssize_t got = read(file, buffer.get(), backup::kBlock);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) break;
            crc = crc32Of(buffer.get(), static_cast<std::size_t>(got), crc);
            size += static_cast<unsigned long long>(got);
        }
#ifdef POSIX_FADV_DONTNEED
        posix_fadvise(file, 0, 0, POSIX_FADV_DONTNEED);
#endif
        close(file);
        char text[64];
        std::snprintf(text, sizeof text, "{\"size\":%llu,\"crc\":\"%08x\"}", size, crc);
        return reply(fd, "200 OK", "application/json", text);
    }
    if (path.size() <= 9 || path.compare(0, 9, "/restore/") != 0) return reply(fd, "404 Not Found", "text/plain", "no such thing\n");
    if (method != "PUT") return reply(fd, "405 Not Allowed", "text/plain", "only PUT\n");
    const std::string inside = unescape(path.substr(9)), kind = backupKindOf(inside);
    if (kind.empty()) {
        // Never, whatever a tar holds: the buttons belong to one handheld, and the saved networks (with their
        // passwords) stay on the handheld that joined them (owner, 2026-12-01).
        if (inside == "controls.txt") return reply(fd, "403 Never", "text/plain", "never restored: the buttons belong to one handheld\n");
        if (inside.compare(0, 5, "wifi/") == 0) return reply(fd, "403 Never", "text/plain", "never restored: saved WiFi networks stay on the handheld\n");
        return reply(fd, "400 Bad Request", "text/plain", "not a file a backup holds\n");
    }
    if (kind == "folders") {
        if (samples_.empty()) return reply(fd, "400 Bad Request", "text/plain", "nowhere to put it on this handheld\n");
        mkdir(samples_.c_str(), 0755);
        std::vector<std::string> made;
        if (!foldersMade(samples_, inside.substr(8) + "x", made)) {
            dropMade(made);
            return reply(fd, "400 Bad Request", "text/plain", "not a folder this can use\n");
        }
        if (made.empty()) return reply(fd, "200 OK", "text/plain", "there already\n");
        foldersReceived_.fetch_add(1); // (before received_: the session reads that first)
        received_.fetch_add(1);
        return reply(fd, "200 OK", "text/plain", "made\n");
    }
    // How big it says it is.
    std::string lower = head;
    for (char& c : lower) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    const std::size_t at = lower.find("\r\ncontent-length:");
    if (at == std::string::npos) return reply(fd, "411 Length Required", "text/plain", "how big is it?\n");
    const unsigned long long length = std::strtoull(lower.c_str() + at + 17, nullptr, 10);
    const bool continuing = lower.find("\r\nexpect: 100-continue") != std::string::npos;
    const auto tooSlowFor = [&](unsigned long long bytes) {
        const long long most = requestMs + static_cast<long long>(bytes * 1000ull / kSlowestBytesPerSecond); // a big file has its time, a trickle does not
        return stopped() || std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count() > most;
    };
    char block[2048];

    // Settings: never written here. The app thread takes them and sets each as SET does (Session::update).
    if (kind == "settings") {
        if (length > 4096) return reply(fd, "413 Too Large", "text/plain", "too big for settings\n");
        if (continuing) sendAll(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
        if (body.size() > length) body.resize(static_cast<std::size_t>(length));
        while (body.size() < length && !tooSlowFor(0)) {
            const ssize_t got = recv(fd, block, sizeof block, 0);
            if (got <= 0) return;
            body.append(block, std::min(static_cast<std::size_t>(got), static_cast<std::size_t>(length) - body.size()));
        }
        if (body.size() < length) return;
        if (!(inside == "settings.txt" ? settingsTextOk(body) : volumeTextOk(body))) return reply(fd, "400 Bad Request", "text/plain", "not the handheld's settings\n");
        {
            std::lock_guard<std::mutex> lock(changesMutex_);
            if (settingsSent_.size() < 16) settingsSent_.push_back({inside, body});
        }
        settingsArrived_.fetch_add(1);
        received_.fetch_add(1);
        return reply(fd, "200 OK", "text/plain", "sent: the handheld takes them at once\n");
    }

    const std::string how = headerValue(head, "x-restore");
    if (how != "new" && how != "replace") return reply(fd, "400 Bad Request", "text/plain", "X-Restore: new or replace\n");
    std::string folder, name;
    if (!placeOf(inside, folder, name)) return reply(fd, "400 Bad Request", "text/plain", "nowhere to put it on this handheld\n");
    const bool sound = kind == "recordings" || kind == "bounces", wav = endsWithCase(name, ".wav");
    if (length > (sound ? kLargestRestore : static_cast<unsigned long long>(kLargestFile)))
        return reply(fd, "413 Too Large", "text/plain", sound ? "too big: 2 GB at most\n" : "too big: 30 MB at most\n");
    mkdir(folder.c_str(), 0755); // (fine if it is there)
    const long long freeMb = megabytesFree(folder);
    if (freeMb >= 0 && static_cast<long long>(length / (1024ull * 1024ull)) + 16 > freeMb) {
        char text[96];
        std::snprintf(text, sizeof text, "not enough room on the card: %lld MB free\n", freeMb);
        return reply(fd, "507 No Room", "text/plain", text);
    }
    // THE MEMORY GUARD: a recording up to the upload cap is checked as a dropped one is, read whole (its sound
    // as floats too, about twice its bytes again); the rest is checked from its start alone, or is small text.
    const bool whole = kind == "recordings" && length <= kLargestFile;
    const unsigned long long held = whole ? length * 3 : sound ? 0 : length;
    if (!roomToTake(static_cast<long long>(held))) return reply(fd, "503 No Memory", "text/plain", noMemoryWords().c_str());
    const std::string file = folder + "/" + name, part = file + ".restore.part";
    if (how == "new" && takenAnyCase(folder, name)) return reply(fd, "409 Taken", "text/plain", "there is one of that name already\n");
    if (kind == "songs" && openSongIs(name)) return reply(fd, "409 Open", "text/plain", "that song is open on the handheld\n");
    std::vector<std::string> made;
    if (!foldersMade(folder, name, made)) {
        dropMade(made);
        return reply(fd, "400 Bad Request", "text/plain", "not a folder this can use\n");
    }
    if (continuing) sendAll(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);

    // Written beside its place, a block at a time: never whole in memory, and never over the card's own file
    // until it has all come and been checked.
    const int out = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (out < 0) {
        dropMade(made);
        return reply(fd, "500 Could Not Save", "text/plain", "could not save it: is the card full?\n");
    }
    const auto giveUp = [&] { // nothing of it is kept
        close(out);
        unlink(part.c_str());
        dropMade(made);
    };
    const auto put = [&](const char* data, std::size_t size) {
        while (size > 0) {
            const ssize_t n = write(out, data, size);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            data += n;
            size -= static_cast<std::size_t>(n);
        }
        return true;
    };
    if (body.size() > length) body.resize(static_cast<std::size_t>(length));
    unsigned long long came = body.size();
    bool written = put(body.data(), body.size());
    std::string().swap(body);
    std::unique_ptr<char[]> buffer(new char[backup::kBlock]);
    while (written && came < length) {
        if (tooSlowFor(length)) return giveUp();
        const ssize_t got = recv(fd, buffer.get(), static_cast<std::size_t>(std::min<unsigned long long>(backup::kBlock, length - came)), 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return giveUp(); // cut off (the page stopped it, the WiFi went): nothing is kept
        written = put(buffer.get(), static_cast<std::size_t>(got));
        came += static_cast<unsigned long long>(got);
    }
    written = written && fsync(out) == 0;
    if (close(out) != 0) written = false;
    if (!written) {
        unlink(part.c_str());
        dropMade(made);
        return reply(fd, "500 Could Not Save", "text/plain", "could not save it: is the card full?\n");
    }

    // Is it what it says it is? The same checks as its kind's file on the card.
    bool good = false;
    const char* refused = "not a file this can read\n";
    if (kind == "recordings" && whole) {
        std::string bytes;
        std::vector<float> heard;
        good = readTextFile(part, bytes) && parseWav(bytes, heard) && !heard.empty();
        refused = "not a WAV file this can read\n";
    } else if (sound && wav) { // a frozen track past the cap, a bounce: from its start alone
        WavSize w;
        good = wavSize(part, w) && w.frames > 0;
        refused = "not a WAV file this can read\n";
    } else if (sound) {
        good = fileStarts(part, "MThd");
        refused = "not a MIDI file\n";
    } else {
        std::string text;
        const bool read = readTextFile(part, text);
        if (kind == "songs" || kind == "revs") good = read && isSongText(text), refused = "not an Apotheca song\n";
        else if (kind == "chord packs") {
            ChordPack pack;
            good = read && parseChordPack(text, pack);
            refused = "not a chord pack\n";
        } else if (kind == "kits") good = read && text.compare(0, 12, "apotheca-kit") == 0, refused = "not an Apotheca kit\n";
        else if (endsWithCase(name, ".sampler")) good = read && text.compare(0, 16, "apotheca-sampler") == 0, refused = "not an Apotheca preset\n";
        else good = read && text.compare(0, 15, "apotheca-preset") == 0, refused = "not an Apotheca preset\n";
    }
    if (!good) {
        unlink(part.c_str());
        dropMade(made);
        return reply(fd, "400 Bad Request", "text/plain", refused);
    }

    // Into its place: a rename, so the card's file is whole before and whole after.
    std::unique_lock<std::mutex> songs(songFiles_, std::defer_lock);
    if (kind == "songs" || kind == "revs") songs.lock(); // not while the session writes or goes through them
    const char* taken = nullptr;
    if (how == "new" && takenAnyCase(folder, name)) taken = "409 Taken"; // (made while it came)
    else if (kind == "songs" && openSongIs(name)) taken = "409 Open";
    if (taken) {
        if (songs.owns_lock()) songs.unlock();
        unlink(part.c_str());
        dropMade(made);
        return reply(fd, taken, "text/plain", taken[4] == 'T' ? "there is one of that name already\n" : "that song is open on the handheld\n");
    }
    const bool replacing = exists(file);
    const bool moved = std::rename(part.c_str(), file.c_str()) == 0;
    if (moved) syncFolderOf(file);
    if (songs.owns_lock()) songs.unlock();
    if (!moved) {
        unlink(part.c_str());
        dropMade(made);
        return reply(fd, "500 Could Not Save", "text/plain", "could not save it: is the card full?\n");
    }
    // Its date as the backup has it (the song list goes newest first: restored songs keep their order).
    const std::string when = headerValue(head, "x-time");
    if (!when.empty() && when.size() <= 11 && when.find_first_not_of("0123456789") == std::string::npos) {
        utimbuf times;
        times.actime = times.modtime = static_cast<time_t>(std::atoll(when.c_str()));
        utime(file.c_str(), &times);
    }
    // Told as a file sent is told: before received_ (the session reads the counters, then the list).
    if (kind == "recordings") noteChange("", name);
    if (kind == "chord packs") chordsReceived_.fetch_add(1);
    if (kind == "presets" || kind == "kits") presetsReceived_.fetch_add(1);
    if (kind == "songs" || kind == "revs") songsReceived_.fetch_add(1);
    received_.fetch_add(1);
    reply(fd, "200 OK", "text/plain", replacing ? "restored in place of the card's\n" : "restored\n");
}

std::vector<Transfer::SettingsSent> Transfer::takeSettings() {
    std::lock_guard<std::mutex> lock(changesMutex_);
    std::vector<SettingsSent> taken;
    taken.swap(settingsSent_);
    return taken;
}

bool Transfer::renameBroken = false;
std::string Transfer::benchCommand;

std::string Transfer::selfCommand(const std::string& args) {
    char path[4096];
#ifdef __APPLE__
    std::uint32_t size = sizeof path; // no /proc: the loader tells where this program is
    const ssize_t got = _NSGetExecutablePath(path, &size) == 0 ? static_cast<ssize_t>(std::strlen(path)) : -1;
#else
    const ssize_t got = readlink("/proc/self/exe", path, sizeof path - 1);
#endif
    if (got <= 0) return "";
    std::string quoted = "'";
    for (const char c : std::string(path, static_cast<std::size_t>(got))) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return quoted + "' " + args;
}

void Transfer::noteChange(const std::string& fromFile, const std::string& toFile) {
    const auto bare = [](const std::string& file) { return file.empty() ? file : file.substr(0, file.size() - 4); }; // every one ends ".wav"
    std::lock_guard<std::mutex> lock(changesMutex_);
    if (changes_.size() < 4096) changes_.push_back({bare(fromFile), bare(toFile)}); // nobody is reading (it cannot happen while the program runs): do not grow for ever
}

std::vector<Transfer::Change> Transfer::takeChanges() {
    std::lock_guard<std::mutex> lock(changesMutex_);
    std::vector<Change> taken;
    taken.swap(changes_);
    return taken;
}

int Transfer::lockoutMs = 60000;
int Transfer::requestMs = 120000;

void Transfer::setOpenSong(const std::string& name) {
    std::lock_guard<std::mutex> hold(openMutex_);
    openSong_ = name;
}

std::string Transfer::folderFor(const std::string& kind) const { return kind == "samples" ? samples_ : kind == "songs" ? songs_ : kind == "chords" ? chords_ : kind == "bounces" ? bounces_ : ""; }

bool Transfer::start(const std::string& sampleFolder, const std::string& songFolder, const std::string& chordFolder, int port, unsigned seed) {
    stop();
    samples_ = sampleFolder;
    songs_ = songFolder;
    chords_ = chordFolder;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    fcntl(fd, F_SETFD, FD_CLOEXEC); // a program started from here (a speed test, the WiFi's) does not keep port 80
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in where = {};
    where.sin_family = AF_INET;
    where.sin_addr.s_addr = htonl(INADDR_ANY);
    where.sin_port = htons(static_cast<uint16_t>(port));
    socklen_t size = sizeof where;
    if (bind(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) != 0 || listen(fd, 16) != 0 ||
        getsockname(fd, reinterpret_cast<sockaddr*>(&where), &size) != 0) {
        close(fd);
        return false;
    }
    port_ = ntohs(where.sin_port);
    seed = seed * 1664525u + 1013904223u;
    char pin[8];
    std::snprintf(pin, sizeof pin, "%04u", (seed >> 8) % 10000u);
    pin_ = pin;
    wrong_ = 0; // a new number: the count starts again
    lastWrongMs_ = 0;
    lockedUntilMs_ = 0;
    stopping_.store(false);
    listening_ = fd;
    thread_ = std::thread([this] { serve(); });
    return true;
}

void Transfer::stop() {
    if (listening_ < 0) return;
    stopping_.store(true);
    {
        // A request under way ends now: its receives and sends come back at once, and a speed test
        // is ended. (The server looks at `stopping_` five times a second besides.)
        std::lock_guard<std::mutex> lock(servingMutex_);
        if (serving_ >= 0) shutdown(serving_, SHUT_RDWR);
        if (backupConnection_ >= 0) shutdown(backupConnection_, SHUT_RDWR); // (a backup going out ends at its next block)
        if (const int group = benchGroup_.load()) kill(-group, SIGTERM);
    }
    if (thread_.joinable()) thread_.join();
    if (backupThread_.joinable()) backupThread_.join();
    close(listening_);
    listening_ = -1;
}

std::string Transfer::address() const {
    std::string host;
    ifaddrs* all = nullptr;
    if (getifaddrs(&all) == 0) {
        for (ifaddrs* a = all; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
            const in_addr ip = reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr;
            if ((ntohl(ip.s_addr) >> 24) == 127) continue; // this machine talking to itself
            if (!pageCanBeReachedOn(a->ifa_name ? a->ifa_name : "")) continue; // (the phone's mobile data, a VPN)
            char text[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &ip, text, sizeof text)) host = text;
            break;
        }
        freeifaddrs(all);
    }
    return host + (port_ == 80 ? "" : ":" + std::to_string(port_)) + "/" + pin_; // (a browser asks port 80 itself)
}

void Transfer::serve() {
    // Connections are taken as they come and kept, quiet, until each says something: a browser opens
    // spare ones and may say nothing on them for seconds (Chrome's and Safari's "preconnect"), and the
    // request it does send must not wait behind one (2026-12-06, "page won't load": it waited five
    // seconds a spare). Requests are still answered one at a time, as an upload always was.
    struct Quiet {
        int fd;
        std::chrono::steady_clock::time_point since;
    };
    std::vector<Quiet> quiet;
    const auto letGo = [](int fd) {
        shutdown(fd, SHUT_RDWR);
        close(fd);
    };
    while (!stopping_.load()) {
        std::vector<pollfd> watching(1 + quiet.size());
        watching[0] = {listening_, POLLIN, 0};
        for (std::size_t i = 0; i < quiet.size(); ++i) watching[i + 1] = {quiet[i].fd, POLLIN, 0};
        if (poll(watching.data(), watching.size(), 200) < 0) continue;
        const auto now = std::chrono::steady_clock::now();
        // The one that spoke first (or hung up) is answered; the rest wait their turn.
        int ready = -1;
        for (std::size_t i = 0; i < quiet.size() && ready < 0; ++i)
            if (watching[i + 1].revents & (POLLIN | POLLHUP | POLLERR)) {
                ready = quiet[i].fd;
                quiet.erase(quiet.begin() + static_cast<std::ptrdiff_t>(i));
            }
        // Spares quiet too long go (a browser opens another when it needs one).
        for (std::size_t i = 0; i < quiet.size();)
            if (now - quiet[i].since > std::chrono::seconds(kQuietSeconds)) {
                letGo(quiet[i].fd);
                quiet.erase(quiet.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        if (watching[0].revents & POLLIN) {
            const int connection = accept(listening_, nullptr, nullptr);
            if (connection >= 0) {
                fcntl(connection, F_SETFD, FD_CLOEXEC); // (not handed to a speed test or the WiFi's programs)
                if (quiet.size() >= static_cast<std::size_t>(kQuietMost)) { // a crowd: the oldest goes
                    letGo(quiet.front().fd);
                    quiet.erase(quiet.begin());
                }
                quiet.push_back({connection, now});
            }
        }
        if (ready >= 0) serveOne(ready);
    }
    for (const Quiet& q : quiet) letGo(q.fd);
}

void Transfer::serveOne(int connection) {
    timeval patience = {5, 0}; // a browser that goes quiet mid-request does not hold the door
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
    setsockopt(connection, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof patience);
    {
        std::lock_guard<std::mutex> lock(servingMutex_);
        serving_ = connection;
        if (stopped()) shutdown(connection, SHUT_RDWR); // `stop` came between: nothing to wait for
    }
    handedOff_ = -1;
    try {
        answer(connection);
    } catch (const std::bad_alloc&) { // out of RAM mid-request: the door shuts, the song plays on
    } catch (...) {
    }
    if (handedOff_ == connection) { // a backup: its own thread sends it, and shuts it
        std::lock_guard<std::mutex> lock(servingMutex_);
        serving_ = -1;
        return;
    }
    shutdown(connection, SHUT_WR);
    // Let the browser finish reading before the door shuts: a second at most and 64 KB at most,
    // so a client that keeps sending cannot hold the server (or `stop`) for good.
    timeval brief = {0, 200000};
    setsockopt(connection, SOL_SOCKET, SO_RCVTIMEO, &brief, sizeof brief);
    const auto drainFrom = std::chrono::steady_clock::now();
    char rest[512];
    std::size_t drained = 0;
    while (!stopped() && drained < 65536 && std::chrono::steady_clock::now() - drainFrom < std::chrono::seconds(1)) {
        const ssize_t got = recv(connection, rest, sizeof rest, 0);
        if (got <= 0) break;
        drained += static_cast<std::size_t>(got);
    }
    {
        std::lock_guard<std::mutex> lock(servingMutex_);
        serving_ = -1;
        close(connection);
    }
}

void Transfer::answer(int fd) {
    // One request may take this long altogether (a trickle of bytes must not hold the door forever).
    const auto started = std::chrono::steady_clock::now();
    const auto tooSlow = [&] {
        return stopped() || std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count() > requestMs;
    };
    // The request line and headers: up to 8 KB, ending in a blank line.
    std::string head;
    std::size_t end = std::string::npos;
    char block[2048];
    while (end == std::string::npos && head.size() < 8192 && !tooSlow()) {
        const ssize_t got = recv(fd, block, sizeof block, 0);
        if (got <= 0) return;
        head.append(block, static_cast<std::size_t>(got));
        end = head.find("\r\n\r\n");
    }
    if (tooSlow()) return;
    if (end == std::string::npos) return reply(fd, "431 Too Much", "text/plain", "too much before the file\n");
    std::string body = head.substr(end + 4); // the start of the file, if one is coming
    head.resize(end);

    const std::size_t space = head.find(' '), space2 = head.find(' ', space + 1);
    if (space == std::string::npos || space2 == std::string::npos) return reply(fd, "400 Bad Request", "text/plain", "not a request\n");
    const std::string method = head.substr(0, space);
    std::string path = head.substr(space + 1, space2 - space - 1), query;
    if (const std::size_t ask = path.find('?'); ask != std::string::npos) query = path.substr(ask + 1), path.resize(ask);

    // The number from the device's screen comes first, or nothing is said. Too many wrong ones
    // (from anyone: guessing is guessing) and nothing is said to anyone for a minute.
    const long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (nowMs < lockedUntilMs_) return reply(fd, "429 Too Many", "text/plain", kTooManyWrong);
    const std::string door = "/" + pin_;
    if (path.compare(0, door.size(), door) != 0 || (path.size() > door.size() && path[door.size()] != '/')) {
        // Only a number counts as a try: a browser asks for /favicon.ico by itself.
        const std::size_t ends = path.find('/', 1);
        const std::string first = path.substr(1, ends == std::string::npos ? std::string::npos : ends - 1);
        // A right number in between does not start the count again (the owner's page asks with it
        // all the time, and a guesser beside it would never be stopped); a quiet minute does. So
        // the most tries are kWrongMost a minute, either way.
        if (!first.empty() && first.find_first_not_of("0123456789") == std::string::npos) {
            if (nowMs - lastWrongMs_ >= lockoutMs) wrong_ = 0;
            lastWrongMs_ = nowMs;
            if (++wrong_ >= kWrongMost) {
                wrong_ = 0;
                lockedUntilMs_ = nowMs + lockoutMs;
                return reply(fd, "429 Too Many", "text/plain", kTooManyWrong);
            }
        }
        // A browser at the bare address, or at a wrong number and nothing after it, gets the door: a box for the
        // number (still 403, and counted as above). Anything else gets the sentence alone.
        const bool askNumber = method == "GET" && (path == "/" || (!first.empty() && first.find_first_not_of("0123456789") == std::string::npos &&
                                                               (ends == std::string::npos || ends + 1 == path.size())));
        if (askNumber) return reply(fd, "403 Forbidden", "text/html; charset=utf-8", pageWithLook(kDoorWayPage));
        return reply(fd, "403 Forbidden", "text/plain", "Open the address shown on the Apotheca screen, with its four-digit number.\n");
    }
    path = path.substr(door.size());

    if (method == "GET" && (path.empty() || path == "/")) {
        static const std::string bare = withoutProgramParts(pageWithLook(kFilesPage)); // (the phone's: no UPDATE, no SPEED TEST)
        return reply(fd, "200 OK", "text/html; charset=utf-8", programParts_ ? pageWithLook(kFilesPage) : bare);
    }
    // Where the program cannot be run again by itself or put in place (the phone), the SPEED TEST and UPDATE are not here.
    if (!programParts_ && (path == "/speed" || path == "/bench" || path == "/update/apotheca"))
        return reply(fd, "404 Not Found", "text/plain", "not on this device\n");
    if (method == "GET" && path == "/speed") return reply(fd, "200 OK", "text/html; charset=utf-8", pageWithLook(kSpeedTestPage));
    // The device's own lettering, for the pages (web_look.cpp). Kept by the browser: sent once.
    if (method == "GET" && path == "/font.ttf") {
        if (lettering_.empty()) return reply(fd, "404 Not Found", "text/plain", "no lettering here\n");
        return reply(fd, "200 OK", "font/ttf", lettering_, true);
    }
    if (method == "GET" && path == "/list") {
        const std::vector<std::string> samples = recordingsIn(samples_), songs = filesEnding(songs_, ".song"), chords = filesEnding(chords_, ".json");
        std::vector<std::string> bounces = filesEnding(bounces_, ".wav");
        for (const std::string& mid : filesEnding(bounces_, ".mid")) bounces.push_back(mid);
        std::sort(bounces.begin(), bounces.end());
        // "free" is megabytes left on the card; "sizes" are bytes, in the order of the names.
        return reply(fd, "200 OK", "application/json",
                     "{\"version\":\"" + std::string(kVersion) + "\",\"built\":\"" + std::string(kBuilt) + "\",\"free\":" + std::to_string(megabytesFree(exists(samples_) ? samples_ : songs_)) +
                         ",\"folders\":" + jsonList(foldersIn(samples_)) + ",\"sizes\":{\"samples\":" + jsonSizes(samples_, samples) + ",\"songs\":" + jsonSizes(songs_, songs) +
                         ",\"chords\":" + jsonSizes(chords_, chords) + ",\"bounces\":" + jsonSizes(bounces_, bounces) + "},\"samples\":" + jsonList(samples) + ",\"songs\":" + jsonList(songs) +
                         ",\"chords\":" + jsonList(chords) + ",\"bounces\":" + jsonList(bounces) + "}");
    }

    // BACK UP: what is in it, and the tar itself (on a thread of its own: it takes minutes on the handheld).
    if (path == "/backup/plan" || path == "/backup") {
        if (method != "GET") return reply(fd, "405 Not Allowed", "text/plain", "only GET\n");
        const std::string bounces = queryValue(query, "bounces");
        if (bounces != "0" && bounces != "1") return reply(fd, "400 Bad Request", "text/plain", "bounces=0 or bounces=1\n");
        if (path == "/backup/plan") return reply(fd, "200 OK", "application/json", backupPlanJson(bounces == "1"));
        const std::string date = queryValue(query, "date");
        if (!dateOk(date)) return reply(fd, "400 Bad Request", "text/plain", "date=YYYY-MM-DD\n");
        if (backingUp_.load()) return reply(fd, "409 Busy", "text/plain", "a backup is going out already: wait for it to finish\n");
        if (backupThread_.joinable()) backupThread_.join(); // the one before, finished
        timeval patience = {60, 0}; // a browser may stop reading a while (a save-as box): a minute, not five seconds
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof patience);
        {
            std::lock_guard<std::mutex> lock(servingMutex_);
            backupConnection_ = fd;
            if (stopped()) shutdown(fd, SHUT_RDWR);
        }
        backingUp_.store(true);
        backupSent_.store(0), backupTotal_.store(0);
        handedOff_ = fd;
        backupThread_ = std::thread([this, fd, b = bounces == "1", date] { sendBackup(fd, b, date); });
        return;
    }

    // RESTORE: what the card has, a file's sum, and the files the page sends back (answerRestore).
    if (path.compare(0, 9, "/restore/") == 0) return answerRestore(fd, method, path, query, head, std::move(body), started);

    // The sound-designer page and what it says to the program.
    if (path == "/design" || path.compare(0, 8, "/design/") == 0) {
        if (!desk_) return reply(fd, "404 Not Found", "text/plain", "no sound designer here\n");
        if (method == "GET" && path == "/design") return reply(fd, "200 OK", "text/html; charset=utf-8", pageWithLook(kDesignerPage));
        if (method == "GET" && path == "/design/spec") return reply(fd, "200 OK", "application/json", desk_->spec());
        if (method == "GET" && path == "/design/state") return reply(fd, "200 OK", "application/json", desk_->state());
        if (path != "/design/do" || (method != "POST" && method != "PUT")) return reply(fd, "404 Not Found", "text/plain", "no such thing\n");
        // One short line of text.
        std::string lowerHead = head;
        for (char& c : lowerHead) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        const std::size_t where = lowerHead.find("\r\ncontent-length:");
        const unsigned long long size = where == std::string::npos ? 0 : std::strtoull(lowerHead.c_str() + where + 17, nullptr, 10);
        if (size == 0 || size > 200) return reply(fd, "400 Bad Request", "text/plain", "one short line\n");
        if (body.size() > size) body.resize(static_cast<std::size_t>(size));
        while (body.size() < size && !tooSlow()) {
            const ssize_t got = recv(fd, block, sizeof block, 0);
            if (got <= 0) return;
            body.append(block, std::min(static_cast<std::size_t>(got), static_cast<std::size_t>(size) - body.size()));
        }
        for (char c : body)
            if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) return reply(fd, "400 Bad Request", "text/plain", "plain letters only\n");
        return desk_->ask(body) ? reply(fd, "200 OK", "text/plain", "ok\n") : reply(fd, "400 Bad Request", "text/plain", "that makes no sense\n");
    }

    // The speed test: the program run again by itself, only to time things, and what it printed,
    // sent a line at a time as it comes (it runs two minutes or more on the handheld: sent whole at
    // the end, the page stood blank all that while). No length: the closed connection ends it.
    if (method == "GET" && path == "/bench") {
        const char* head = "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n\r\n";
        std::string first = "Apotheca build " + std::string(kVersion) + ", built " + std::string(kBuilt) + "\n" + kBenchSays;
        if (!sendAll(fd, head, std::strlen(head)) || !sendAll(fd, first.data(), first.size())) return;
        const std::string command = benchCommand.empty() ? selfCommand("--bench 2>&1") : benchCommand;
        // Run through /bin/sh in a process group of its own (so `stop` can end it, shell and all),
        // its output read as it comes, and given up on the moment the server is asked to stop.
        int out[2] = {-1, -1};
        pid_t child = 0;
        bool started = !command.empty() && pipe(out) == 0;
        if (started) {
            fcntl(out[0], F_SETFD, FD_CLOEXEC);
            posix_spawn_file_actions_t actions;
            posix_spawn_file_actions_init(&actions);
            posix_spawn_file_actions_adddup2(&actions, out[1], 1);
            posix_spawn_file_actions_addclose(&actions, out[1]);
            posix_spawnattr_t attributes;
            posix_spawnattr_init(&attributes);
            posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
            posix_spawnattr_setpgroup(&attributes, 0);
            std::string shell = "/bin/sh", dashC = "-c", text = command;
            char* argv[] = {&shell[0], &dashC[0], &text[0], nullptr};
            started = posix_spawn(&child, "/bin/sh", &actions, &attributes, argv, environ) == 0;
            posix_spawn_file_actions_destroy(&actions);
            posix_spawnattr_destroy(&attributes);
            close(out[1]);
            if (!started) close(out[0]);
        }
        if (!started) {
            const char* no = "could not start the speed test\n";
            sendAll(fd, no, std::strlen(no));
            return;
        }
        {
            std::lock_guard<std::mutex> lock(servingMutex_);
            benchGroup_.store(child);
            if (stopped()) kill(-child, SIGTERM); // `stop` came between
        }
        char said[1024];
        std::size_t sent = 0;
        bool listening = true;
        for (;;) { // read to the end even if the page went away, so the run is not left stuck
            pollfd ready = {out[0], POLLIN, 0};
            const int seen = poll(&ready, 1, 200); // (`stop` kills the group: the pipe then ends)
            if (seen == 0 || (seen < 0 && errno == EINTR)) continue;
            const ssize_t n = read(out[0], said, sizeof said);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            if (listening && sent < 65536) listening = sendAll(fd, said, static_cast<std::size_t>(n)), sent += static_cast<std::size_t>(n);
        }
        close(out[0]);
        {
            // Let go of the group before it is reaped (unreaped, its number cannot be given to another).
            std::lock_guard<std::mutex> lock(servingMutex_);
            benchGroup_.store(0);
        }
        int status = 0;
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
        const bool finished = WIFEXITED(status) && WEXITSTATUS(status) == 0;
        const char* end = finished ? "(done)\n" : "(the speed test did not finish)\n";
        if (listening) sendAll(fd, end, std::strlen(end));
        return;
    }

    // A new Apotheca: set aside, never installed from here.
    if (path == "/update/apotheca") {
        if (method != "PUT") return reply(fd, "405 Not Allowed", "text/plain", "only PUT\n");
        if (program_.empty()) return reply(fd, "400 Bad Request", "text/plain", "this Apotheca cannot be updated this way\n");
        std::string lowerHead = head;
        for (char& c : lowerHead) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        const std::size_t where = lowerHead.find("\r\ncontent-length:");
        if (where == std::string::npos) return reply(fd, "411 Length Required", "text/plain", "how big is it?\n");
        const unsigned long long size = std::strtoull(lowerHead.c_str() + where + 17, nullptr, 10);
        if (size > kLargestFile) return reply(fd, "413 Too Large", "text/plain", "too big: 30 MB at most\n");
        if (!roomToTake(static_cast<long long>(size))) return reply(fd, "503 No Memory", "text/plain", noMemoryWords().c_str());
        if (lowerHead.find("\r\nexpect: 100-continue") != std::string::npos) sendAll(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
        if (body.size() > size) body.resize(static_cast<std::size_t>(size));
        while (body.size() < size && !tooSlow()) {
            const ssize_t got = recv(fd, block, sizeof block, 0);
            if (got <= 0) return;
            body.append(block, std::min(static_cast<std::size_t>(got), static_cast<std::size_t>(size) - body.size()));
        }
        if (!isProgramForThisMachine(body)) return reply(fd, "400 Bad Request", "text/plain", "not an Apotheca program for this handheld\n");
        if (!writeTextFile(program_ + "/apotheca.pending", body)) return reply(fd, "500 Could Not Save", "text/plain", "could not save it: is the card full?\n");
        updates_.fetch_add(1);
        return reply(fd, "200 OK", "text/plain", "sent. Now accept it on the handheld: hold A.\n");
    }

    // Deleting a folder of the recordings: DELETE /folders/<name> ("kicks", "drums/kicks"). Only an
    // EMPTY one, as hold B on the handheld: anything at all in it (a file that is no recording, a
    // folder) and it stays. Not a link, nor a folder inside one.
    if (path.compare(0, 9, "/folders/") == 0) {
        if (method != "DELETE") return reply(fd, "405 Not Allowed", "text/plain", "folders are only deleted here\n");
        const std::string name = safeFolderPath(path.substr(9));
        if (samples_.empty() || name.empty()) return reply(fd, "400 Bad Request", "text/plain", "not a folder name this takes\n");
        struct stat info;
        for (std::size_t slash = name.find('/'); ; slash = name.find('/', slash + 1)) {
            if (lstat((samples_ + "/" + name.substr(0, slash)).c_str(), &info) != 0 || !S_ISDIR(info.st_mode)) return reply(fd, "404 Not Found", "text/plain", "no such folder\n");
            if (slash == std::string::npos) break;
        }
        if (rmdir((samples_ + "/" + name).c_str()) != 0)
            return errno == ENOTEMPTY || errno == EEXIST ? reply(fd, "409 Not Empty", "text/plain", "not deleted: it is not empty\n")
                                                         : reply(fd, "500 Could Not Delete", "text/plain", "could not delete it\n");
        received_.fetch_add(1);
        return reply(fd, "200 OK", "text/plain", "deleted\n");
    }

    // /samples/<name>.wav, /songs/<name>.song, /chords/<name>.json
    const std::size_t slash = path.find('/', 1);
    const std::string kind = slash == std::string::npos ? "" : path.substr(1, slash - 1);
    const bool mid = kind == "bounces" && path.size() >= 4 && path.compare(path.size() - 4, 4, ".mid") == 0;
    const std::string ending = kind == "samples" ? ".wav" : kind == "bounces" ? (mid ? ".mid" : ".wav") : kind == "songs" ? ".song" : kind == "chords" ? ".json" : "";
    const std::string folder = folderFor(kind);
    // A recording may be in a folder ("samples/kicks/808.wav"); nothing else may.
    const std::string name = ending.empty() ? "" : kind == "samples" ? safeSamplePath(path.substr(slash + 1)) : safeFileName(path.substr(slash + 1), ending);
    if (folder.empty() || name.empty()) return reply(fd, "400 Bad Request", "text/plain", "not a file name this takes\n");
    const std::string file = folder + "/" + name;

    if (method == "GET") {
        struct stat info;
        if (stat(file.c_str(), &info) == 0 && static_cast<unsigned long long>(info.st_size) > kLargestRead)
            return reply(fd, "413 Too Large", "text/plain", "too big to fetch\n");
        std::string contents;
        if (!readTextFile(file, contents)) return reply(fd, "404 Not Found", "text/plain", "no such file\n");
        return reply(fd, "200 OK", ending == ".wav" ? "audio/wav" : "application/octet-stream", contents); // a browser can play a recording
    }

    // Deleting: only a file that is there, by a name that passed the same rules as one sent.
    if (method == "DELETE") {
        if (!realFile(folder, name)) return reply(fd, "404 Not Found", "text/plain", "no such file\n");
        std::unique_lock<std::mutex> songs(songFiles_, std::defer_lock);
        if (kind == "songs") songs.lock(); // not while the session is going through them
        const bool gone = kind == "songs" ? binSongFile(folder, name) : unlink(file.c_str()) == 0;
        if (kind == "songs") songs.unlock();
        if (!gone) return reply(fd, "500 Could Not Delete", "text/plain", "could not delete it\n");
        if (kind == "samples") noteChange(name, ""); // (its folder stays, empty or not)
        if (kind == "chords") chordsReceived_.fetch_add(1); // (before received_: the session reads that first)
        if (kind == "songs") songsReceived_.fetch_add(1);
        received_.fetch_add(1);
        return reply(fd, "200 OK", "text/plain", "deleted\n");
    }

    // Renaming or moving a recording: POST to where it is, with "X-To: <where it goes>"
    // written the way an address is. The new name is held to the rules of one sent.
    if (method == "POST") {
        if (kind != "samples") return reply(fd, "405 Not Allowed", "text/plain", "only recordings are renamed or moved\n");
        const std::string to = safeSamplePath(headerValue(head, "x-to"));
        if (to.empty()) return reply(fd, "400 Bad Request", "text/plain", "not a file name this takes\n");
        if (!realFile(folder, name)) return reply(fd, "404 Not Found", "text/plain", "no such file\n");
        const std::string target = folder + "/" + to;
        struct stat here, there;
        // Nothing is written over. (A card that takes "Kick" and "kick" for one name answers with the file itself.)
        if (lstat(target.c_str(), &there) == 0 && (stat(file.c_str(), &here) != 0 || here.st_ino != there.st_ino || here.st_dev != there.st_dev))
            return reply(fd, "409 Taken", "text/plain", "there is one of that name already\n");
        std::vector<std::string> made;
        if (!foldersMade(folder, to, made)) {
            dropMade(made); // (what was made on the way does not linger)
            return reply(fd, "400 Bad Request", "text/plain", "not a folder this can use\n");
        }
        // Some cards will not rename a file from one folder into another (it was refused on the
        // handheld's own card). Then it is moved the long way: written again where it goes, and
        // the old one taken away only once the new one is safely there.
        if (renameBroken || std::rename(file.c_str(), target.c_str()) != 0) {
            const int why = renameBroken ? EXDEV : errno;
            std::string contents;
            const bool copied = readTextFile(file, contents) && writeTextFile(target, contents);
            if (!copied || unlink(file.c_str()) != 0) {
                if (copied) unlink(target.c_str()); // the old one would not go: do not leave two
                dropMade(made);                     // a folder made for it just now does not linger
                return reply(fd, "500 Could Not Move", "text/plain", std::string("could not move it: ") + std::strerror(copied ? errno : why) + "\n");
            }
        }
        noteChange(name, to); // (the folder it left stays, empty or not)
        received_.fetch_add(1);
        return reply(fd, "200 OK", "text/plain", "moved\n");
    }
    if (method != "PUT") return reply(fd, "405 Not Allowed", "text/plain", "not something this does\n");
    if (kind == "bounces") return reply(fd, "405 Not Allowed", "text/plain", "bounces are only fetched and deleted\n");

    // How big it says it is.
    std::string lower = head;
    for (char& c : lower) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    const std::size_t at = lower.find("\r\ncontent-length:");
    if (at == std::string::npos) return reply(fd, "411 Length Required", "text/plain", "how big is it?\n");
    const unsigned long long length = std::strtoull(lower.c_str() + at + 17, nullptr, 10);
    if (length > kLargestFile) return reply(fd, "413 Too Large", "text/plain", "too big: 30 MB at most\n");
    // THE MEMORY GUARD: the file is held whole while it is checked (a WAV read too: its sound as floats, about
    // twice its bytes again), before any of it is taken.
    if (!roomToTake(static_cast<long long>(length) * (kind == "samples" ? 3 : 1))) return reply(fd, "503 No Memory", "text/plain", noMemoryWords().c_str());
    if (lower.find("\r\nexpect: 100-continue") != std::string::npos) sendAll(fd, "HTTP/1.1 100 Continue\r\n\r\n", 25);
    if (body.size() > length) body.resize(static_cast<std::size_t>(length));
    while (body.size() < length && !tooSlow()) {
        const ssize_t got = recv(fd, block, sizeof block, 0);
        if (got <= 0) return; // gave up part-way: nothing is kept
        body.append(block, std::min(static_cast<std::size_t>(got), static_cast<std::size_t>(length) - body.size()));
    }

    // The song open on the handheld is not written over from here: the autosave would put the
    // handheld's back a moment later, and the one sent would be lost without a word.
    if (kind == "songs") {
        std::string open;
        {
            std::lock_guard<std::mutex> hold(openMutex_);
            open = openSong_.empty() ? "" : openSong_ + ".song";
        }
        std::string a = name, b = open; // a card may not tell "Quiet Road" from "quiet road"
        for (char& c : a) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        for (char& c : b) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        if (!b.empty() && a == b) return reply(fd, "409 Open", "text/plain", "that song is open on the handheld\n");
    }

    // Is it what it says it is?
    bool good = false;
    if (kind == "samples") {
        std::vector<float> sound;
        good = parseWav(body, sound) && !sound.empty();
    } else if (kind == "chords") {
        ChordPack pack;
        good = parseChordPack(body, pack);
    } else {
        // A song is what parseSong would take: its first line (the only thing it refuses one for).
        // Not parsed here (review 2026-11-23): a `preset N` line reads the app's preset lists, which
        // the app thread replaces when a preset is saved, under this thread's feet.
        good = isSongText(body);
    }
    if (!good) {
        return reply(fd, "400 Bad Request", "text/plain",
                     kind == "samples" ? "not a WAV file this can read\n" : kind == "chords" ? "not a chord pack\n" : "not an Apotheca song\n");
    }
    mkdir(folder.c_str(), 0755); // fine if it is already there
    std::vector<std::string> made;
    if (!foldersMade(folder, name, made)) { // and the folders inside it
        dropMade(made);
        return reply(fd, "400 Bad Request", "text/plain", "not a folder this can use\n");
    }
    std::unique_lock<std::mutex> songs(songFiles_, std::defer_lock);
    if (kind == "songs") songs.lock(); // not while the session is going through them
    const bool written = writeTextFile(file, body);
    if (kind == "songs") songs.unlock();
    if (!written) return reply(fd, "500 Could Not Save", "text/plain", "could not save it: is the card full?\n");
    if (kind == "samples") noteChange("", name);
    if (kind == "chords") chordsReceived_.fetch_add(1); // (before received_: the session reads that first)
    if (kind == "songs") songsReceived_.fetch_add(1);
    received_.fetch_add(1);
    reply(fd, "200 OK", "text/plain", "saved\n");
}

} // namespace apotheca
