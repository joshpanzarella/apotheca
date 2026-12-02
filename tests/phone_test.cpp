// The phone's platform half, tested on the desk (iPhone plan, batch 0): where the files are (places.hpp), the
// controller read by position (ControlMap::byPosition, with SDL's own make-believe gamepad), the four-shoulder panic
// through it, the program sent away and brought back and its sound taken (app_life.hpp), and the WiFi page without
// UPDATE and SPEED TEST (Transfer::setProgramParts). Nothing here is iOS: the phone's own calls (app/ios/) only
// hand these the news.

#include <SDL.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "app.hpp"
#include "app_life.hpp"
#include "controls.hpp"
#include "input.hpp"
#include "joysticks.hpp"
#include "places.hpp"
#include "platform.hpp"
#include "song_file.hpp"
#include "temp_folder.hpp"
#include "text.hpp"
#include "transfer.hpp"

using namespace apotheca;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

bool isFolder(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}
bool exists(const std::string& path) {
    struct stat info;
    return stat(path.c_str(), &info) == 0;
}

SDL_Event padButton(int button, bool down) {
    SDL_Event e = {};
    e.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    e.cbutton.button = static_cast<Uint8>(button);
    return e;
}
SDL_Event padAxis(int axis, int value) {
    SDL_Event e = {};
    e.type = SDL_CONTROLLERAXISMOTION;
    e.caxis.axis = static_cast<Uint8>(axis);
    e.caxis.value = static_cast<Sint16>(value);
    return e;
}
// What one event pressed or let go of: the button, or Button::None.
Button pressOf(Input& input, const SDL_Event& e, bool* down = nullptr) {
    ButtonEvent got;
    if (!input.handle(e, got)) return Button::None;
    if (down) *down = got.down;
    return got.button;
}

} // namespace

// ---- where the files are ----------------------------------------------------------------

// The handheld and a desk: everything beside the program, at the very paths main.cpp made by hand before.
void testBesideTheProgram() {
    const Places p = placesBeside("/mnt/apps/apotheca/");
    CHECK(p.program == "/mnt/apps/apotheca/" && p.data == p.program && !p.apart() && p.updates);
    CHECK(p.songs() == "/mnt/apps/apotheca/songs" && p.samples() == "/mnt/apps/apotheca/samples");
    CHECK(p.presets() == "/mnt/apps/apotheca/presets" && p.bounces() == "/mnt/apps/apotheca/bounces");
    CHECK(p.logs() == "/mnt/apps/apotheca/logs" && p.controls() == "/mnt/apps/apotheca/controls.txt");
    CHECK(p.settings() == "/mnt/apps/apotheca"); // (Session::useProgramFolder: no "/" at its end)
    // No chords/ there: the source tree's, as a program run from a build folder found them.
    CHECK(p.chords() == "/mnt/apps/apotheca/../assets/chords");
    const std::string root = tempFolder("places");
    const Places here = placesBeside(root + "/");
    mkdir((root + "/chords").c_str(), 0755);
    CHECK(here.chords() == root + "/chords");
    // Beside the program nothing is set up: the handheld's folders are made where they always were.
    CHECK(settleData(here) == 0 && !exists(root + "/songs") && !exists(root + "/samples"));
    // No answer from SDL: the working folder, as before.
    CHECK(placesBeside("").songs() == "songs" && placesBeside("").controls() == "controls.txt");
}

// The phone: the program in its bundle, the player's files in Documents, set up on the first start with what the
// port ships beside the program; never over anything there, and a pack deleted stays deleted.
void testApartFromTheProgram() {
    const std::string root = tempFolder("places");
    const std::string bundle = root + "/Apotheca.app", documents = root + "/Documents", caches = root + "/Library/Caches";
    mkdir(bundle.c_str(), 0755);
    mkdir((bundle + "/chords").c_str(), 0755);
    mkdir((root + "/Library").c_str(), 0755);
    writeTextFile(bundle + "/chords/ember.json", "{\"name\": \"Ember\"}");
    writeTextFile(bundle + "/chords/velvet.json", "{\"name\": \"Velvet\"}");
    writeTextFile(bundle + "/chords/notes.txt", "not a pack");
    const Places p = placesApart(bundle, documents, caches);
    CHECK(p.program == bundle + "/" && p.data == documents + "/" && p.caches == caches + "/");
    CHECK(p.apart() && !p.updates);
    CHECK(p.songs() == documents + "/songs" && p.controls() == documents + "/controls.txt" && p.settings() == documents);
    CHECK(p.chords() == bundle + "/../assets/chords"); // (before the first start: nothing in Documents yet)
    CHECK(settleData(p) == 3); // two packs and the README
    for (const char* folder : {"/songs", "/samples", "/presets", "/bounces", "/logs", "/chords"}) CHECK(isFolder(documents + folder));
    CHECK(isFolder(caches));
    std::string text;
    CHECK(readTextFile(documents + "/chords/ember.json", text) && text == "{\"name\": \"Ember\"}");
    CHECK(exists(documents + "/chords/velvet.json") && !exists(documents + "/chords/notes.txt"));
    CHECK(readTextFile(documents + "/samples/README.txt", text) && text == kSamplesReadme);
    CHECK(p.chords() == documents + "/chords");
    // A second start: nothing written again; a pack the player deleted stays deleted, and their README is theirs.
    std::remove((documents + "/chords/ember.json").c_str());
    writeTextFile(documents + "/samples/README.txt", "mine");
    CHECK(settleData(p) == 0);
    CHECK(!exists(documents + "/chords/ember.json"));
    CHECK(readTextFile(documents + "/samples/README.txt", text) && text == "mine");
    // No caches folder given: the data's.
    CHECK(placesApart(bundle, documents, "").caches == documents + "/");
    // A folder given with its "/" already is not given a second.
    CHECK(placesApart(bundle + "/", documents + "/", caches + "/").data == documents + "/");
    // The README's words are the port's (scripts/build-handheld.sh writes the same).
    std::string script;
    CHECK(readTextFile(std::string(APOTHECA_SOURCE_DIR) + "/scripts/build-handheld.sh", script));
    CHECK(script.find("Put .wav files here. Each can go on a drum lane: DEVICE screen of a drum track.\\nUp to ten seconds of each is used.\\n") != std::string::npos);
    // This desk is no phone: the program's own answer is beside the program.
    CHECK(!platform::kPhone && !platform::places().apart() && platform::places().updates && platform::windowFlags() == 0);
}

// ---- the controller, by position --------------------------------------------------------

// Every control of the phone's controller lands on the handheld's key in the same place (input.cpp's fromPad,
// the RG40XXV's letters): read through a map, as controls.txt is.
void testTheControllerByPosition() {
    const ControlMap map = ControlMap::byPosition();
    CHECK(map.usesPad());
    ControlMap read;
    CHECK(read.parse(map.text()) && read.text() == map.text() && read.usesPad()); // kept in controls.txt and read back
    CHECK(map.text().find("A pad 1 0 0\n") != std::string::npos && map.text().find("L2 padaxis 4 1 0\n") != std::string::npos);
    CHECK(map.text().find("MENU none") != std::string::npos);
    Input input;
    input.useMap(&read);
    const struct { int pad; Button key; } buttons[] = {
        {SDL_CONTROLLER_BUTTON_B, Button::A},      // right
        {SDL_CONTROLLER_BUTTON_A, Button::B},      // bottom
        {SDL_CONTROLLER_BUTTON_Y, Button::X},      // top
        {SDL_CONTROLLER_BUTTON_X, Button::Y},      // left
        {SDL_CONTROLLER_BUTTON_DPAD_UP, Button::Up}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, Button::Down},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, Button::Left}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, Button::Right},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, Button::L1}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, Button::R1},
        {SDL_CONTROLLER_BUTTON_START, Button::Start}, // MENU, the right small button
        {SDL_CONTROLLER_BUTTON_BACK, Button::Select}, // OPTIONS, the left
        {SDL_CONTROLLER_BUTTON_LEFTSTICK, Button::L3}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, Button::R3},
    };
    for (const auto& b : buttons) {
        bool down = false;
        CHECK(pressOf(input, padButton(b.pad, true), &down) == b.key && down && input.held(b.key));
        CHECK(pressOf(input, padButton(b.pad, false), &down) == b.key && !down && !input.held(b.key));
    }
    // The home button is iOS's: nothing; and with no MENU the help card is SEL held (App::update).
    CHECK(pressOf(input, padButton(SDL_CONTROLLER_BUTTON_GUIDE, true)) == Button::None);
    CHECK(pressOf(input, padButton(SDL_CONTROLLER_BUTTON_MISC1, true)) == Button::None); // (the share button)
    CHECK(!input.has(Button::Menu) && input.has(Button::A) && input.has(Button::L2));
    // The triggers: a pull past half presses; it lets go under a quarter, so a half pull cannot chatter.
    for (const auto& t : {std::make_pair(SDL_CONTROLLER_AXIS_TRIGGERLEFT, Button::L2), std::make_pair(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, Button::R2)}) {
        CHECK(pressOf(input, padAxis(t.first, 15000)) == Button::None && !input.held(t.second));
        CHECK(pressOf(input, padAxis(t.first, 17000)) == t.second && input.held(t.second));
        CHECK(pressOf(input, padAxis(t.first, 10000)) == Button::None && input.held(t.second));
        CHECK(pressOf(input, padAxis(t.first, 8000)) == t.second && !input.held(t.second));
        CHECK(pressOf(input, padAxis(t.first, 0)) == Button::None);
    }
    // The left stick is THE stick; the right stick moves nothing.
    pressOf(input, padAxis(SDL_CONTROLLER_AXIS_LEFTX, 32767));
    pressOf(input, padAxis(SDL_CONTROLLER_AXIS_LEFTY, -32767));
    CHECK(input.stickX() > 0.99f && input.stickY() < -0.99f);
    pressOf(input, padAxis(SDL_CONTROLLER_AXIS_LEFTX, 0));
    pressOf(input, padAxis(SDL_CONTROLLER_AXIS_LEFTY, 0));
    pressOf(input, padAxis(SDL_CONTROLLER_AXIS_RIGHTX, 32767));
    CHECK(input.stickX() == 0.f && input.stickY() == 0.f);
    // The raw joystick under the pad says the same presses again: they are not read twice.
    SDL_Event raw = {};
    raw.type = SDL_JOYBUTTONDOWN;
    raw.jbutton.button = 1;
    CHECK(pressOf(input, raw) == Button::None);
    raw = {};
    raw.type = SDL_JOYAXISMOTION;
    raw.jaxis.axis = 4;
    raw.jaxis.value = 32767;
    CHECK(pressOf(input, raw) == Button::None && !input.held(Button::L2));
    // A learned map's stick on joystick axes 0 and 1 is not moved by the gamepad's axes of the same numbers.
    {
        ControlMap rawMap = map;
        rawMap.stickRight.kind = rawMap.stickDown.kind = RawControl::JoyAxis;
        Input rawInput;
        rawInput.useMap(&rawMap);
        pressOf(rawInput, padAxis(SDL_CONTROLLER_AXIS_LEFTX, 32767));
        pressOf(rawInput, padAxis(SDL_CONTROLLER_AXIS_LEFTY, 32767));
        CHECK(rawInput.stickX() == 0.f && rawInput.stickY() == 0.f);
    }
    // The keyboard stand-ins still work beside it (a desk).
    SDL_Event key = {};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_x;
    CHECK(pressOf(input, key) == Button::A);
    // A learned map (the handheld's) uses no pad: main.cpp opens its joysticks raw, as before.
    ControlMap handheld;
    std::string firmware;
    CHECK(readTextFile(std::string(APOTHECA_SOURCE_DIR) + "/os/board/rg40xxv/rootfs-overlay/usr/share/apotheca/controls-rg40xxv.txt", firmware));
    CHECK(handheld.parse(firmware) && !handheld.usesPad());
    // One control read through the gamepad is enough for the gamepad to be opened: a button, a trigger, the stick.
    for (const std::string& line : {std::string("L1 pad 9 0 0"), std::string("L2 padaxis 4 1 0"), std::string("STICK-DOWN padaxis 1 1 0")}) {
        ControlMap mixed;
        CHECK(mixed.parse(firmware + line + "\n") && mixed.usesPad());
    }
    // The handheld's map says its face buttons are where byPosition puts the pad's: the same four positions
    // (SDL numbers the RG40XXV's buttons B 0, A 1, Y 2, X 3: south, east, north, west by BTN_ order, as the pad's
    // A, B, Y, X are; firmware-plan.md).
    const int east = SDL_CONTROLLER_BUTTON_B, south = SDL_CONTROLLER_BUTTON_A, north = SDL_CONTROLLER_BUTTON_Y, west = SDL_CONTROLLER_BUTTON_X;
    CHECK(map.button[static_cast<int>(Button::A)].index == east && map.button[static_cast<int>(Button::B)].index == south);
    CHECK(map.button[static_cast<int>(Button::X)].index == north && map.button[static_cast<int>(Button::Y)].index == west);
    // What a hand-edited controls.txt may not say: a pad button or axis SDL has not got, an axis with no way.
    std::string edited = map.text();
    ControlMap wrong;
    CHECK(!wrong.parse(edited.replace(edited.find("A pad 1"), 7, "A pad 99"))); // (A gone: no use)
    edited = map.text();
    CHECK(wrong.parse(edited.replace(edited.find("L2 padaxis 4 1"), 14, "L2 padaxis 4 0")) && wrong.button[static_cast<int>(Button::L2)].kind == RawControl::None);
    edited = map.text();
    CHECK(wrong.parse(edited.replace(edited.find("L2 padaxis 4"), 12, "L2 padaxis 9")) && wrong.button[static_cast<int>(Button::L2)].kind == RawControl::None);
    // Moved by hand: Y to the right stick pressed in.
    edited = map.text();
    ControlMap moved;
    edited.replace(edited.find("Y pad 2"), 7, "Y pad 8");
    CHECK(moved.parse(edited.replace(edited.find("R3 pad 8"), 8, "R3 none 0")));
    Input mine;
    mine.useMap(&moved);
    CHECK(pressOf(mine, padButton(SDL_CONTROLLER_BUTTON_RIGHTSTICK, true)) == Button::Y);
    RawControl one, two;
    one.kind = two.kind = RawControl::PadButton, one.index = two.index = 3, two.value = 1;
    CHECK(one.same(two)); // (a button has no way)
    one.kind = two.kind = RawControl::PadAxis;
    CHECK(!one.same(two));
}

// SDL's own make-believe gamepad, read the way main.cpp reads the phone's: opened as a gamepad (not raw), its
// events through the map by position.
void testAMakeBelieveController() {
#if SDL_VERSION_ATLEAST(2, 0, 14)
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        std::printf("  (no joysticks here: %s)\n", SDL_GetError());
        return;
    }
    const ControlMap map = ControlMap::byPosition();
    Joysticks sticks;
    sticks.raw = !map.usesPad(); // main.cpp's rule
    CHECK(!sticks.raw);
    SDL_Event e;
    SDL_PumpEvents();
    while (SDL_PollEvent(&e)) sticks.handle(e);
    const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 15, 1);
    CHECK(index >= 0);
    SDL_PumpEvents();
    bool added = false;
    while (SDL_PollEvent(&e)) added = sticks.handle(e) == Joysticks::Change::Added || added;
    CHECK(added && sticks.pad != nullptr && sticks.opened.empty());
    if (sticks.pad) {
        Input input;
        input.useMap(&map);
        SDL_Joystick* stick = SDL_GameControllerGetJoystick(sticks.pad);
        const auto read = [&](std::vector<ButtonEvent>& got) {
            SDL_PumpEvents();
            while (SDL_PollEvent(&e)) {
                ButtonEvent press;
                if (input.handle(e, press)) got.push_back(press);
            }
        };
        const auto bindOf = [&](SDL_GameControllerButton b) { return SDL_GameControllerGetBindForButton(sticks.pad, b); };
        const struct { SDL_GameControllerButton pad; Button key; } face[] = {
            {SDL_CONTROLLER_BUTTON_B, Button::A}, {SDL_CONTROLLER_BUTTON_A, Button::B},
            {SDL_CONTROLLER_BUTTON_Y, Button::X}, {SDL_CONTROLLER_BUTTON_X, Button::Y},
            {SDL_CONTROLLER_BUTTON_START, Button::Start}, {SDL_CONTROLLER_BUTTON_BACK, Button::Select},
        };
        for (const auto& f : face) {
            const SDL_GameControllerButtonBind bind = bindOf(f.pad);
            CHECK(bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON);
            std::vector<ButtonEvent> got;
            SDL_JoystickSetVirtualButton(stick, bind.value.button, 1);
            read(got);
            CHECK(got.size() == 1 && got[0].button == f.key && got[0].down); // once, not twice (the raw joystick's too)
            got.clear();
            SDL_JoystickSetVirtualButton(stick, bind.value.button, 0);
            read(got);
            CHECK(got.size() == 1 && got[0].button == f.key && !got[0].down);
        }
        // A trigger pulled all the way, and let go.
        const SDL_GameControllerButtonBind left = SDL_GameControllerGetBindForAxis(sticks.pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        CHECK(left.bindType == SDL_CONTROLLER_BINDTYPE_AXIS);
        std::vector<ButtonEvent> got;
        SDL_JoystickSetVirtualAxis(stick, left.value.axis, 32767);
        read(got);
        CHECK(got.size() == 1 && got[0].button == Button::L2 && got[0].down);
        got.clear();
        SDL_JoystickSetVirtualAxis(stick, left.value.axis, -32768); // (a virtual trigger's rest: SDL reads it as 0)
        read(got);
        CHECK(got.size() == 1 && got[0].button == Button::L2 && !got[0].down);
        sticks.closeAll();
    }
    SDL_JoystickDetachVirtual(index);
    SDL_PumpEvents();
    while (SDL_PollEvent(&e)) {}
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS);
#endif
}

// The four shoulders at once are the panic, with the triggers analog: it begins as the fourth goes down, and goes
// when one is let go.
void testThePanicThroughTheController() {
    std::unique_ptr<Engine> engine(new Engine);
    App app(*engine);
    const ControlMap map = ControlMap::byPosition();
    Input input;
    input.useMap(&map);
    Uint32 clock = 1000;
    const auto feed = [&](const SDL_Event& e) {
        ButtonEvent press;
        if (input.handle(e, press)) app.onButton(press, input);
        app.update(input, clock += 16);
    };
    feed(padButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, true));
    feed(padButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, true));
    feed(padAxis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 30000));
    CHECK(!app.panicNoteShowing()); // three of the four
    feed(padAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 12000));
    CHECK(!app.panicNoteShowing()); // a light touch is no press
    feed(padAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 25000));
    CHECK(app.panicNoteShowing() && input.held(Button::L1) && input.held(Button::R1) && input.held(Button::L2) && input.held(Button::R2));
    feed(padAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 0));
    feed(padAxis(SDL_CONTROLLER_AXIS_TRIGGERLEFT, 0));
    feed(padButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, false));
    feed(padButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, false));
    CHECK(app.panicNoteShowing()); // (the notice stays a moment after)
}

// ---- sent away, brought back -------------------------------------------------------------

void testWhatEachNewsDoes() {
    AppLife life;
    LifeSteps s = life.take(LifeNews::Leaving);
    CHECK(s.save && !s.stopSong && !s.finishRecording && !s.pauseSound && !life.away()); // (Control Centre: plays on)
    s = life.take(LifeNews::Away);
    CHECK(s.save && s.stopSong && s.finishRecording && s.pauseSound && !s.resumeSound && life.away());
    s = life.take(LifeNews::Away); // said twice: paused once
    CHECK(s.save && !s.pauseSound && life.away());
    s = life.take(LifeNews::Back);
    CHECK(s.resumeSound && s.redraw && !s.save && !life.away());
    s = life.take(LifeNews::Back); // back without having been away: nothing to let go
    CHECK(!s.resumeSound && s.redraw);
    s = life.take(LifeNews::Ending);
    CHECK(s.save && s.finishRecording && !s.pauseSound);
    s = life.take(LifeNews::LowMemory);
    CHECK(s.save && !s.stopSong && !s.finishRecording);
    s = life.take(LifeNews::SoundTaken);
    CHECK(s.stopSong && s.finishRecording && !s.pauseSound && !s.save && life.soundTaken());
    s = life.take(LifeNews::SoundGiven);
    CHECK(!s.stopSong && !s.resumeSound && !life.soundTaken()); // (SDL starts its own queue; the song waits for START)
    s = life.take(LifeNews::OutGone);
    CHECK(s.stopSong && !s.finishRecording && !s.save);
    s = life.take(LifeNews::None);
    CHECK(!s.save && !s.stopSong && !s.finishRecording && !s.pauseSound && !s.resumeSound && !s.redraw);

    // SDL's events, and the program's own type for the audio session's news.
    SDL_Event e = {};
    const struct { Uint32 type; LifeNews news; } sdl[] = {
        {SDL_APP_WILLENTERBACKGROUND, LifeNews::Leaving}, {SDL_APP_DIDENTERBACKGROUND, LifeNews::Away},
        {SDL_APP_DIDENTERFOREGROUND, LifeNews::Back}, {SDL_APP_TERMINATING, LifeNews::Ending},
        {SDL_APP_LOWMEMORY, LifeNews::LowMemory}, {SDL_APP_WILLENTERFOREGROUND, LifeNews::None}, {SDL_KEYDOWN, LifeNews::None},
    };
    for (const auto& row : sdl) {
        e.type = row.type;
        CHECK(lifeNewsOf(e, 0) == row.news);
    }
    const Uint32 own = SDL_USEREVENT + 3;
    e = {};
    e.type = own;
    for (const auto& row : {std::make_pair(SoundNews::Taken, LifeNews::SoundTaken), std::make_pair(SoundNews::Given, LifeNews::SoundGiven),
                            std::make_pair(SoundNews::OutGone, LifeNews::OutGone), std::make_pair(SoundNews::None, LifeNews::None)}) {
        e.user.code = static_cast<Sint32>(row.first);
        CHECK(lifeNewsOf(e, own) == row.second);
        CHECK(lifeNewsOf(e, 0) == LifeNews::None);        // (no type registered: nothing is news)
        CHECK(lifeNewsOf(e, own + 1) == LifeNews::None);  // (another program event)
    }
    e.user.code = 77;
    CHECK(lifeNewsOf(e, own) == LifeNews::None);
    for (LifeNews n : {LifeNews::None, LifeNews::Leaving, LifeNews::Away, LifeNews::Back, LifeNews::Ending, LifeNews::LowMemory,
                       LifeNews::SoundTaken, LifeNews::SoundGiven, LifeNews::OutGone})
        CHECK(std::strlen(lifeWords(n)) > 0 && std::strcmp(lifeWords(n), "?") != 0);
}

// The watch on a real App: sent to the background while playing, the song is stopped and on the card (as the
// firmware's power-off saves it); SDL's filter takes SDL's news and leaves everything else to the queue; the
// audio session's news is read in the loop.
void testTheWatchOnTheApp() {
    const std::string folder = tempFolder("life");
    std::unique_ptr<Engine> engine(new Engine);
    App app(*engine);
    Session& session = app.session();
    session.useSongFolder(folder, 5);
    const SDL_AudioDeviceID none = 0;
    const Uint32 own = SDL_USEREVENT + 5;
    LifeWatch watch(app, &none, own);
    Input input;
    app.update(input, 1000);
    app.drums().setStep(0, 3, 0.8f);
    session.togglePlay(false);
    CHECK(app.project().playing && app.project().playLoop);
    SDL_Event e = {};
    e.type = SDL_APP_DIDENTERBACKGROUND;
    CHECK(LifeWatch::filter(&watch, &e) == 0); // handled, not queued
    CHECK(!app.project().playing && app.project().playLoop && watch.away()); // stopped as START stops: the loop kept
    {
        std::unique_ptr<Engine> again(new Engine);
        App opened(*again);
        opened.session().useSongFolder(folder, 9);
        CHECK(opened.drums().level(0, 3) > 0.7f); // the hit is on the card
    }
    e.type = SDL_APP_DIDENTERFOREGROUND;
    CHECK(LifeWatch::filter(&watch, &e) == 0 && !watch.away() && watch.takeRedraw() && !watch.takeRedraw());
    // Everything else goes on to the queue, the audio session's news too (it may come from another thread).
    e = {};
    e.type = SDL_KEYDOWN;
    CHECK(LifeWatch::filter(&watch, &e) == 1);
    e.type = own;
    e.user.code = static_cast<Sint32>(SoundNews::Taken);
    session.togglePlay(true);
    CHECK(app.project().playing);
    CHECK(LifeWatch::filter(&watch, &e) == 1 && app.project().playing);
    CHECK(watch.handle(e) && !app.project().playing && !app.project().playLoop); // ...and in the loop: stopped (the song kept)
    session.togglePlay(false);
    e.user.code = static_cast<Sint32>(SoundNews::OutGone);
    CHECK(watch.handle(e) && !app.project().playing);
    e.type = SDL_KEYDOWN;
    CHECK(!watch.handle(e));
    CHECK(LifeWatch::filter(nullptr, &e) == 1);
    // A change and then the end: on the card.
    app.drums().setStep(1, 5, 0.6f);
    e = {};
    e.type = SDL_APP_TERMINATING;
    CHECK(LifeWatch::filter(&watch, &e) == 0);
    {
        std::unique_ptr<Engine> again(new Engine);
        App opened(*again);
        opened.session().useSongFolder(folder, 9);
        CHECK(opened.drums().level(1, 5) > 0.5f);
    }
    // ...and low memory saves too.
    app.drums().setStep(2, 7, 0.9f);
    e.type = SDL_APP_LOWMEMORY;
    CHECK(LifeWatch::filter(&watch, &e) == 0);
    {
        std::unique_ptr<Engine> again(new Engine);
        App opened(*again);
        opened.session().useSongFolder(folder, 9);
        CHECK(opened.drums().level(2, 7) > 0.8f);
    }
}

// The sound device is paused while away and let go when back (SDL's dummy sound here).
void testTheSoundIsPausedWhileAway() {
    SDL_SetHint(SDL_HINT_AUDIODRIVER, "dummy");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::printf("  (no sound here: %s)\n", SDL_GetError());
        return;
    }
    SDL_AudioSpec want = {}, have = {};
    want.freq = 48000, want.format = AUDIO_F32SYS, want.channels = 2, want.samples = 384;
    want.callback = [](void*, Uint8* stream, int bytes) { std::memset(stream, 0, static_cast<std::size_t>(bytes)); };
    SDL_AudioDeviceID device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    CHECK(device != 0);
    if (device) {
        SDL_PauseAudioDevice(device, 0);
        std::unique_ptr<Engine> engine(new Engine);
        App app(*engine);
        LifeWatch watch(app, &device, 0);
        SDL_Event e = {};
        e.type = SDL_APP_DIDENTERBACKGROUND;
        watch.handle(e);
        CHECK(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PAUSED);
        e.type = SDL_APP_DIDENTERFOREGROUND;
        watch.handle(e);
        CHECK(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PLAYING);
        e.type = SDL_APP_WILLENTERBACKGROUND; // (only leaving: it plays on)
        watch.handle(e);
        CHECK(SDL_GetAudioDeviceStatus(device) == SDL_AUDIO_PLAYING);
        SDL_CloseAudioDevice(device);
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

// ---- what drops out on the phone ----------------------------------------------------------

namespace {
struct Answer {
    int status = 0;
    std::string body;
};
Answer ask(int port, const std::string& request) {
    Answer answer;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in where = {};
    where.sin_family = AF_INET;
    where.sin_port = htons(static_cast<uint16_t>(port));
    inet_pton(AF_INET, "127.0.0.1", &where.sin_addr);
    if (connect(fd, reinterpret_cast<sockaddr*>(&where), sizeof where) != 0) {
        close(fd);
        return answer;
    }
    send(fd, request.data(), request.size(), MSG_NOSIGNAL);
    shutdown(fd, SHUT_WR);
    std::string all;
    char block[4096];
    for (ssize_t n = recv(fd, block, sizeof block, 0); n > 0; n = recv(fd, block, sizeof block, 0)) all.append(block, static_cast<std::size_t>(n));
    close(fd);
    if (all.size() > 12) answer.status = std::atoi(all.c_str() + 9);
    const std::size_t blank = all.find("\r\n\r\n");
    if (blank != std::string::npos) answer.body = all.substr(blank + 4);
    return answer;
}
int portOf(const std::string& address) {
    const std::size_t colon = address.find(':'), slash = address.find('/');
    return colon == std::string::npos || colon > slash ? 80 : std::atoi(address.c_str() + colon + 1);
}
} // namespace

// The WiFi page on the phone: no UPDATE and no SPEED TEST shown, and both refused; everything else as before.
void testThePageWithoutTheProgramParts() {
    const std::string root = tempFolder("phonepage");
    for (const bool phone : {false, true}) {
        std::unique_ptr<Engine> engine(new Engine);
        App app(*engine);
        Session& session = app.session();
        session.useSongFolder(root + "/songs", 3);
        session.useSampleFolder(root + "/samples");
        session.useProgramFolder(root);
        if (phone) session.noProgramParts();
        CHECK(session.toggleTransfer(5));
        const std::string address = session.transferAddress();
        const int port = portOf(address);
        const std::string door = address.substr(address.find('/'));
        const Answer page = ask(port, "GET " + door + "/ HTTP/1.1\r\nHost: x\r\n\r\n");
        CHECK(page.status == 200);
        CHECK((page.body.find("<a class=\"btn\" id=\"bench\"") != std::string::npos) == !phone);
        CHECK((page.body.find("<a class=\"btn hid\" id=\"bench\"") != std::string::npos) == phone);
        CHECK((page.body.find("<button id=\"openUpdate\" class=\"violet hid\">") != std::string::npos) == phone);
        CHECK(page.body.find("id=\"updateBox\"") != std::string::npos); // (the box stays, shut: nothing opens it)
        const int refused = 404;
        CHECK((ask(port, "GET " + door + "/speed HTTP/1.1\r\nHost: x\r\n\r\n").status == refused) == phone);
        CHECK(ask(port, "PUT " + door + "/update/apotheca HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\n\r\nx").status == (phone ? refused : 400));
        if (phone) CHECK(ask(port, "GET " + door + "/bench HTTP/1.1\r\nHost: x\r\n\r\n").status == refused);
        // Everything else is as it was: the files page's list answers.
        CHECK(ask(port, "GET " + door + "/list HTTP/1.1\r\nHost: x\r\n\r\n").status == 200);
        // Without the door's number, still refused first.
        CHECK(ask(port, "GET /speed HTTP/1.1\r\nHost: x\r\n\r\n").status == 403);
        session.toggleTransfer(5);
    }
    // The page as written has both parts to hide (a page changed under it would hide nothing, and say nothing).
    const std::string page = "<nav><a class=\"btn\" id=\"bench\" href=\"#\">Speed test</a><button id=\"openUpdate\" class=\"violet\">Update</button></nav>";
    CHECK(withoutProgramParts(page) == "<nav><a class=\"btn hid\" id=\"bench\" href=\"#\">Speed test</a><button id=\"openUpdate\" class=\"violet hid\">Update</button></nav>");
    CHECK(withoutProgramParts("nothing to hide") == "nothing to hide");
    // The page's address: the phone's WiFi (en0) or the handheld's (wlan0); never mobile data, a VPN or AirDrop's link.
    for (const char* name : {"en0", "en1", "wlan0", "eth0", "bridge100", "lo"}) CHECK(pageCanBeReachedOn(name));
    for (const char* name : {"pdp_ip0", "pdp_ip1", "utun0", "utun3", "ipsec0", "awdl0", "llw0", "anpi0"}) CHECK(!pageCanBeReachedOn(name));
}

// No QUIT on the phone's help card (iOS: a program never ends itself); the handheld's card keeps it.
void testNoQuitOnThePhone() {
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* r = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    std::unique_ptr<Fonts> fonts(new Fonts);
    if (!r || !fonts->load(r, loadFontFile(), kTextLarge)) {
        std::printf("  (no lettering here: the help card not drawn)\n");
        CHECK(false);
        return;
    }
    for (const bool here : {true, false}) {
        std::unique_ptr<Engine> engine(new Engine);
        App app(*engine);
        app.setQuitHere(here);
        CHECK(app.quitHere() == here);
        Input input;
        Uint32 clock = 1000;
        app.update(input, clock);
        SDL_Event e = {};
        e.type = SDL_KEYDOWN;
        e.key.keysym.sym = SDLK_TAB; // MENU (the desk's stand-in): the card
        ButtonEvent press;
        if (input.handle(e, press)) app.onButton(press, input);
        app.update(input, clock += 16);
        CHECK(app.helpShowing());
        DrawLog log;
        gDrawLog = &log;
        app.draw(r, *fonts);
        gDrawLog = nullptr;
        bool quit = false, play = false;
        for (const DrawLog::Text& t : log.texts) {
            quit = quit || t.words == App::quitWords(false);
            play = play || t.words == "PLAY";
        }
        CHECK(play && quit == here);
    }
    fonts.reset();
    SDL_DestroyRenderer(r);
    SDL_FreeSurface(surface);
}

int main() {
    testBesideTheProgram();
    testApartFromTheProgram();
    testTheControllerByPosition();
    testAMakeBelieveController();
    testThePanicThroughTheController();
    testWhatEachNewsDoes();
    testTheWatchOnTheApp();
    testTheSoundIsPausedWhileAway();
    testThePageWithoutTheProgramParts();
    testNoQuitOnThePhone();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("phone tests passed\n");
    return 0;
}
