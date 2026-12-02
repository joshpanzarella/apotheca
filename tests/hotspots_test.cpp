// The interactive manual's hot spots (docs/plans/interactive-manual-plan.md).
//
//   hotspots_test SOURCE_DIR                  the tag registry (ui::tag, ui::hotspotsJson), the checks themselves
//                                             (each planted fault is caught), and the words file
//                                             (docs/manual-hotspots.json) against the manual's own sections
//   hotspots_test views SOURCE_DIR APOTHECA   every screen the words file names, drawn by the program with
//                                             --hotspots and --texts: every part inside the screen, no id twice,
//                                             nested or apart and never hidden, the parts the words file lists for
//                                             the screen and no others, and each part's "shows" text drawn inside it
//
// The site (shapetaker-site, /projects/apotheca/manual) draws the bigger parts first and the smaller on top, so a
// part inside another is clickable where it is; a part must keep at least half of itself clear of smaller ones.

#include <SDL.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "json.hpp"
#include "temp_folder.hpp"
#include "textfit.hpp"
#include "ui.hpp"

using namespace apotheca;
using json::Json;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

namespace {

std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

bool parse(const std::string& text, Json& out) { return json::Reader(text).document(out) && out.type == Json::Object; }

std::string textOf(const Json* j) { return j && j->type == Json::String ? j->text : std::string(); }

// ---- one screen's parts ------------------------------------------------------------------------------------

using Spots = std::vector<ui::HotspotLog::Spot>;

bool overlap(const ui::HotspotLog::Spot& a, const ui::HotspotLog::Spot& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}
bool inside(const ui::HotspotLog::Spot& in, const ui::HotspotLog::Spot& out) {
    return in.x >= out.x && in.y >= out.y && in.x + in.w <= out.x + out.w && in.y + in.h <= out.y + out.h;
}

// What is wrong with the parts as drawn (empty: nothing).
std::vector<std::string> spotFaults(const Spots& spots) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& s : spots) {
        if (s.w <= 0 || s.h <= 0) out.push_back(s.id + ": empty");
        if (s.x < 0 || s.y < 0 || s.x + s.w > ui::kScreenW || s.y + s.h > ui::kScreenH) out.push_back(s.id + ": off the screen");
        if (!seen.insert(s.id).second) out.push_back(s.id + ": twice");
    }
    for (std::size_t i = 0; i < spots.size(); ++i)
        for (std::size_t j = i + 1; j < spots.size(); ++j) {
            const auto &a = spots[i], &b = spots[j];
            if (overlap(a, b) && !inside(a, b) && !inside(b, a)) out.push_back(a.id + " and " + b.id + ": they cross");
        }
    // Clickable: the site lays the smaller parts over the bigger, so a part is its own where no smaller one lies.
    for (const auto& s : spots) {
        if (s.w <= 0 || s.h <= 0) continue;
        long own = 0;
        for (int y = s.y; y < s.y + s.h; ++y)
            for (int x = s.x; x < s.x + s.w; ++x) {
                bool covered = false;
                for (const auto& o : spots)
                    if (&o != &s && o.w * o.h < s.w * s.h && x >= o.x && x < o.x + o.w && y >= o.y && y < o.y + o.h) covered = true;
                own += covered ? 0 : 1;
            }
        if (own * 2 < static_cast<long>(s.w) * s.h) out.push_back(s.id + ": mostly under smaller parts");
    }
    return out;
}

// ---- the words ---------------------------------------------------------------------------------------------

// The manual's headings, as GitHub makes their anchors: lower case, letters, digits, spaces made hyphens, the rest
// dropped. Each with its text, up to the next heading as high or higher (the top heading's up to the first one).
std::map<std::string, std::string> manualSections(const std::string& manual) {
    std::map<std::string, std::string> out;
    std::vector<std::pair<int, std::string>> open; // level, anchor
    std::istringstream in(manual);
    std::string line;
    while (std::getline(in, line)) {
        int level = 0;
        while (level < static_cast<int>(line.size()) && line[level] == '#') ++level;
        if (level > 0 && level < static_cast<int>(line.size()) && line[level] == ' ') {
            std::string anchor;
            for (std::size_t i = level + 1; i < line.size(); ++i) {
                const unsigned char c = static_cast<unsigned char>(line[i]);
                if (std::isalnum(c)) anchor += static_cast<char>(std::tolower(c));
                else if (c == ' ' || c == '-') anchor += '-';
            }
            while (!open.empty() && (open.back().first >= level || open.back().first == 1)) open.pop_back();
            open.push_back({level, anchor});
            out[anchor];
            continue;
        }
        for (const auto& o : open) out[o.second] += line + "\n";
    }
    return out;
}

// Does the manual's section say the button? A letter key (A, B, X, Y) in capitals as a word, a direction or the
// stick in any case, SEL as SEL or SELECT; a held one as "hold K" or "K held".
bool saysWord(const std::string& text, const std::string& word, bool anyCase) {
    const auto low = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const std::string t = anyCase ? low(text) : text, w = anyCase ? low(word) : word;
    for (std::size_t at = t.find(w); at != std::string::npos; at = t.find(w, at + 1)) {
        const bool before = at == 0 || !std::isalnum(static_cast<unsigned char>(t[at - 1]));
        const std::size_t end = at + w.size();
        const bool after = end >= t.size() || !std::isalnum(static_cast<unsigned char>(t[end]));
        if (before && after) return true;
    }
    return false;
}
std::vector<std::string> buttonFaults(const std::string& chip, const std::string& section) {
    std::vector<std::string> out;
    std::string text;
    for (char c : section)
        if (c != '*' && c != '`') text += c;
    std::istringstream words(chip);
    std::string word;
    while (words >> word) {
        if (word == "+" || word == "/") continue;
        const bool held = word.compare(0, 4, "HLD-") == 0;
        const std::string key = held ? word.substr(4) : word;
        // A direction, and the stick, are said in any case ("push the stick left").
        const bool direction = key == "UP" || key == "DOWN" || key == "LEFT" || key == "RIGHT" || key == "STICK";
        std::vector<std::string> names{key};
        if (key == "SEL") names.push_back("SELECT");
        bool said = false;
        for (const std::string& name : names) {
            if (held) said = said || saysWord(text, "hold " + name, false) || saysWord(text, "Hold " + name, false) || saysWord(text, name + " held", false);
            else said = said || saysWord(text, name, direction);
        }
        if (!said) out.push_back(chip + ": the manual's section does not say " + word);
    }
    return out;
}

// The rules every text a player reads keeps (ctest -R words holds the app's to them): SEL, never SELECT spelled
// out on a chip; the word is delete; no maker's or model's name.
std::vector<std::string> wordFaults(const std::string& text) {
    std::vector<std::string> out;
    std::string low;
    for (char c : text) low += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const char* bad : {"erase", "erases", "erased", "erasing", "remove", "removes", "removed", "removing", "rub out", "rubs out"})
        if (saysWord(low, bad, true)) out.push_back(std::string("not the word (delete, or empty): ") + bad);
    for (const char* maker : {"roland", "jx3p", "jx-3p", "juno", "yamaha", "dx7", "dx-7", "tb-303", "tb303", "anbernic", "rg40xxv"})
        if (low.find(maker) != std::string::npos) out.push_back(std::string("a maker's or a model's name: ") + maker);
    return out;
}

// Everything wrong with the words file (and the clips it names, read from `clips`: the names there).
std::vector<std::string> wordsFaults(const Json& words, const std::map<std::string, std::string>& manual, const std::set<std::string>& clips) {
    std::vector<std::string> out;
    const Json* parts = words.get("parts");
    const Json* screens = words.get("screens");
    if (!parts || parts->type != Json::Object || !screens || screens->type != Json::Array || screens->items.empty()) return {"no parts or no screens"};
    std::set<std::string> named;
    for (const auto& field : parts->fields) {
        const std::string& id = field.first;
        const Json& p = field.second;
        const auto fault = [&](const std::string& what) { out.push_back(id + ": " + what); };
        const std::string title = textOf(p.get("title")), overview = textOf(p.get("overview")), tip = textOf(p.get("tip")), anchor = textOf(p.get("manual"));
        if (title.empty()) fault("no title");
        for (char c : title)
            if (std::islower(static_cast<unsigned char>(c))) { fault("a title is in capitals, as the device writes"); break; }
        // Two or three short sentences, at most one: an overview is read at a glance.
        int sentences = 0;
        for (std::size_t i = 0; i < overview.size(); ++i)
            if ((overview[i] == '.' || overview[i] == '!' || overview[i] == '?') && (i + 1 == overview.size() || overview[i + 1] == ' ')) ++sentences;
        if (sentences < 1 || sentences > 3 || overview.size() > 240) fault("the overview is one to three short sentences");
        if (tip.empty()) fault("no tip");
        const Json* buttons = p.get("buttons");
        if (!buttons || buttons->type != Json::Array || buttons->items.empty()) fault("no buttons");
        const auto section = manual.find(anchor.size() > 1 && anchor[0] == '#' ? anchor.substr(1) : std::string("?"));
        if (section == manual.end()) fault("the manual has no heading " + anchor);
        std::string all = title + " " + overview + " " + tip;
        if (buttons && buttons->type == Json::Array)
            for (const Json& b : buttons->items) {
                const std::string key = textOf(b.get("key")), does = textOf(b.get("does"));
                if (key.empty() || does.empty()) fault("a button with no key or no words");
                // Written as the hint bar draws its chip: SELECT is SEL, HOLD A is HLD-A (keyShown leaves it as it is).
                if (ui::keyShown(key.c_str()) != key) fault("the chip " + key + " is drawn " + ui::keyShown(key.c_str()));
                if (section != manual.end())
                    for (const std::string& f : buttonFaults(key, section->second)) fault(f);
                all += " " + does;
            }
        for (const std::string& f : wordFaults(all)) fault(f);
        if (saysWord(all, "SELECT", true)) fault("the device writes SEL");
        const std::string clip = textOf(p.get("clip"));
        if (!clip.empty()) {
            named.insert(clip);
            if (!clips.count(clip)) fault("no clips/" + clip + ".clip");
        }
    }
    for (const std::string& clip : clips)
        if (!named.count(clip)) out.push_back("clips/" + clip + ".clip: no part plays it");
    // Each screen: its words, and every part it lists has words (its own, SCREEN:ID, or the shared ID).
    std::set<std::string> ids;
    for (const Json& screen : screens->items) {
        const std::string id = textOf(screen.get("id"));
        if (id.empty() || !ids.insert(id).second) out.push_back("a screen with no id, or one twice: " + id);
        if (textOf(screen.get("view")).empty() || textOf(screen.get("title")).empty() || textOf(screen.get("about")).empty() || textOf(screen.get("group")).empty())
            out.push_back(id + ": a screen needs its view, title, group and about");
        // (The site shows a screen's title on its button: in capitals, as the device writes.)
        for (char c : textOf(screen.get("title")) + textOf(screen.get("group")))
            if (std::islower(static_cast<unsigned char>(c))) { out.push_back(id + ": a screen's title and group are in capitals"); break; }
        // "samples": drawn with the manual's recordings (assets/manual-samples): true or left out.
        if (const Json* samples = screen.get("samples"))
            if (samples->type != Json::Bool || samples->number != 1) out.push_back(id + ": samples is true or left out");
        for (const std::string& f : wordFaults(textOf(screen.get("about")))) out.push_back(id + ": " + f);
        const Json* list = screen.get("parts");
        if (!list || list->type != Json::Array || list->items.empty()) out.push_back(id + ": no parts listed");
        else
            for (const Json& part : list->items)
                if (!parts->get((id + ":" + part.text).c_str()) && !parts->get(part.text.c_str())) out.push_back(id + ": " + part.text + " has no words");
    }
    // A screen's own words for a shared part are for a screen there is.
    for (const auto& field : parts->fields) {
        const std::size_t colon = field.first.find(':');
        if (colon != std::string::npos && !ids.count(field.first.substr(0, colon))) out.push_back(field.first + ": no such screen");
    }
    return out;
}

std::set<std::string> manualClips(const std::string& source) {
    std::set<std::string> out;
    // The clips the manual's parts play are clips/manual-*.clip; listed by ls, the test's one look at the folder.
    FILE* ls = popen(("ls '" + source + "/clips' 2>/dev/null").c_str(), "r");
    if (!ls) return out;
    char line[256];
    while (std::fgets(line, sizeof line, ls)) {
        std::string name(line);
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
        if (name.compare(0, 7, "manual-") == 0 && name.size() > 5 && name.compare(name.size() - 5, 5, ".clip") == 0) out.insert(name.substr(0, name.size() - 5));
    }
    pclose(ls);
    return out;
}

// ---- the tests ---------------------------------------------------------------------------------------------

void testTheRegistry() {
    // Off (the handheld, every frame): a tag keeps nothing.
    CHECK(!ui::tagging());
    ui::tag("song.cells", 1, 2, 3, 4);
    ui::HotspotLog log;
    CHECK(log.spots.empty());
    // On: each tag, in the order drawn, as given.
    ui::gHotspots = &log;
    CHECK(ui::tagging());
    ui::tag("song.cells", 1, 2, 3, 4);
    ui::tag("hints", 0, 456, 640, 24);
    ui::gHotspots = nullptr;
    CHECK(log.spots.size() == 2);
    CHECK(log.spots.size() == 2 && log.spots[0].id == "song.cells" && log.spots[0].x == 1 && log.spots[0].y == 2 && log.spots[0].w == 3 && log.spots[0].h == 4);
    CHECK(log.spots.size() == 2 && log.spots[1].id == "hints" && log.spots[1].y == 456);
    ui::tag("hints", 0, 0, 1, 1);
    CHECK(log.spots.size() == 2); // (off again)
    // As JSON, read back by the reader the site's data is checked with.
    const std::string text = ui::hotspotsJson(log, "song", "SONG");
    Json doc;
    CHECK(parse(text, doc));
    CHECK(textOf(doc.get("view")) == "song" && textOf(doc.get("tab")) == "SONG");
    CHECK(doc.get("width") && doc.get("width")->number == 640 && doc.get("height") && doc.get("height")->number == 480);
    const Json* spots = doc.get("hotspots");
    CHECK(spots && spots->items.size() == 2);
    if (spots && spots->items.size() == 2) {
        CHECK(textOf(spots->items[1].get("id")) == "hints");
        const Json* rect = spots->items[0].get("rect");
        CHECK(rect && rect->items.size() == 4 && rect->items[0].number == 1 && rect->items[1].number == 2 && rect->items[2].number == 3 && rect->items[3].number == 4);
    }
    // A name with a quote or a backslash is still JSON; none at all is an empty list.
    ui::HotspotLog odd;
    odd.spots.push_back({"a\"b\\c", 0, 0, 1, 1});
    Json read;
    CHECK(parse(ui::hotspotsJson(odd, "v\"", "T"), read) && read.get("hotspots") && read.get("hotspots")->items.size() == 1 &&
          textOf(read.get("hotspots")->items[0].get("id")) == "a\"b\\c" && textOf(read.get("view")) == "v\"");
    Json none;
    CHECK(parse(ui::hotspotsJson(ui::HotspotLog{}, "v", "T"), none) && none.get("hotspots") && none.get("hotspots")->items.empty());
}

// Each rule catches what it is for (a check that cannot fail checks nothing).
void testTheChecksCatchEachFault() {
    const Spots fine{{"a", 0, 0, 100, 100}, {"b", 10, 10, 20, 20}, {"c", 200, 0, 50, 50}};
    CHECK(spotFaults(fine).empty());
    const auto caught = [](const Spots& spots, const char* words) {
        for (const std::string& f : spotFaults(spots))
            if (f.find(words) != std::string::npos) return true;
        return false;
    };
    CHECK(caught({{"a", 0, 0, 10, 10}, {"a", 20, 0, 10, 10}}, "twice"));
    CHECK(caught({{"a", 635, 0, 10, 10}}, "off the screen"));
    CHECK(caught({{"a", 0, 475, 10, 10}}, "off the screen"));
    CHECK(caught({{"a", -1, 0, 10, 10}}, "off the screen"));
    CHECK(caught({{"a", 0, 0, 0, 10}}, "empty"));
    CHECK(caught({{"a", 0, 0, 100, 100}, {"b", 90, 90, 20, 20}}, "cross"));
    CHECK(caught({{"a", 0, 0, 100, 100}, {"b", 0, 0, 100, 60}}, "under smaller")); // 40% of a left its own
    CHECK(!caught({{"a", 0, 0, 100, 100}, {"b", 0, 0, 100, 50}}, "under smaller")); // half: still its own
    CHECK(caught({{"a", 0, 0, 100, 100}, {"b", 0, 0, 50, 100}, {"c", 50, 0, 50, 2}}, "under smaller"));
    // The manual's sections and their buttons.
    const auto sections = manualSections("# Top\nintro A\n## SONG\nHold **A** and B.\n### The mixer: a track's LEVEL\nX held, up / down.\n## Other\nY here\n");
    CHECK(sections.count("top") && sections.count("song") && sections.count("the-mixer-a-tracks-level") && sections.count("other"));
    CHECK(sections.count("top") && sections.at("top") == "intro A\n");
    CHECK(sections.count("song") && sections.at("song").find("X held") != std::string::npos && sections.at("song").find("Y here") == std::string::npos);
    CHECK(buttonFaults("HLD-A", sections.at("song")).empty());
    CHECK(buttonFaults("B", sections.at("song")).empty());
    CHECK(buttonFaults("HLD-X + UP / DOWN", sections.at("song")).empty());
    CHECK(!buttonFaults("Y", sections.at("song")).empty());
    CHECK(!buttonFaults("HLD-B", sections.at("song")).empty());
    CHECK(!buttonFaults("A", "a word, not the button\n").empty()); // (a letter key in capitals only)
    CHECK(buttonFaults("SEL", "SELECT + B\n").empty());
    CHECK(buttonFaults("STICK LEFT RIGHT", "Push the stick left or right.\n").empty()); // (the stick in any case)
    CHECK(!buttonFaults("STICK UP", "Push the D-pad up.\n").empty());
    CHECK(!wordFaults("B removes it").empty() && !wordFaults("after a Yamaha").empty() && wordFaults("B deletes it").empty());
    // The words file: a whole small one passes; each fault planted in it is caught.
    const std::string good =
        "{\"screens\": [{\"id\": \"song\", \"view\": \"song\", \"title\": \"SONG\", \"group\": \"SONG\", \"samples\": true, \"about\": \"Scenes.\", \"parts\": [\"song.cells\", \"hints\"]}],"
        " \"parts\": {\"song.cells\": {\"title\": \"CELLS\", \"overview\": \"A cell.\", \"buttons\": [{\"key\": \"HLD-A\", \"does\": \"bars\"}], \"tip\": \"Tip.\", \"manual\": \"#song\", \"clip\": \"manual-x\"},"
        " \"hints\": {\"title\": \"HINTS\", \"overview\": \"The bar.\", \"buttons\": [{\"key\": \"B\", \"does\": \"go back\"}], \"tip\": \"Tip.\", \"manual\": \"#song\"}}}";
    const std::set<std::string> clips{"manual-x"};
    Json doc;
    CHECK(parse(good, doc) && wordsFaults(doc, sections, clips).empty());
    const auto plant = [&](const std::string& from, const std::string& to, const std::set<std::string>& withClips) {
        std::string bad = good;
        const std::size_t at = bad.find(from);
        if (at == std::string::npos) return false;
        bad.replace(at, from.size(), to);
        Json d;
        return parse(bad, d) && !wordsFaults(d, sections, withClips).empty();
    };
    CHECK(plant("\"hints\"]", "\"hints\", \"song.heads\"]", clips)); // a part with no words
    CHECK(plant("#song\", \"clip", "#nowhere\", \"clip", clips));    // a manual link to no heading
    CHECK(plant("\"HLD-A\"", "\"HOLD A\"", clips));                   // a chip not as the bar draws it
    CHECK(plant("\"key\": \"B\"", "\"key\": \"Y\"", clips));          // a button the manual's section does not say
    CHECK(plant("\"go back\"", "\"remove it\"", clips));              // not the word
    CHECK(plant("A cell.", "A cell. Two. Three. Four.", clips));       // too long an overview
    CHECK(plant("\"CELLS\"", "\"Cells\"", clips));                     // a title not in capitals
    CHECK(plant("manual-x", "manual-y", clips));                       // a clip with no script
    CHECK(plant("\"Tip.\"", "\"\"", clips));                           // no tip
    CHECK(plant("\"go back\"", "\"SELECT\"", clips));                  // SEL
    CHECK(plant("\"group\": \"SONG\", ", "", clips));                     // a screen with no group
    CHECK(plant("\"group\": \"SONG\"", "\"group\": \"Song\"", clips));     // a group not in capitals
    CHECK(plant("\"title\": \"SONG\", \"group", "\"title\": \"Song\", \"group", clips)); // a screen's title not in capitals
    CHECK(plant("\"samples\": true", "\"samples\": \"yes\"", clips));     // samples is true or left out
    CHECK(plant("\"samples\": true", "\"samples\": false", clips));
    std::set<std::string> extra = clips;
    extra.insert("manual-unused");
    CHECK(parse(good, doc) && !wordsFaults(doc, sections, extra).empty()); // a clip no part plays
}

void testTheWordsFile(const std::string& source) {
    Json words;
    CHECK(parse(readAll(source + "/docs/manual-hotspots.json"), words));
    const std::string manual = readAll(source + "/docs/manual.md");
    CHECK(manual.size() > 100000);
    const auto sections = manualSections(manual);
    const std::set<std::string> clips = manualClips(source);
    CHECK(!clips.empty());
    for (const std::string& f : wordsFaults(words, sections, clips)) {
        std::printf("    %s\n", f.c_str());
        ++failures;
    }
}

// The program draws each screen; its parts are held to the rules and to the words file.
void testTheScreens(const std::string& source, const std::string& program, int part) {
    Json words;
    CHECK(parse(readAll(source + "/docs/manual-hotspots.json"), words));
    const Json* screens = words.get("screens");
    const Json* parts = words.get("parts");
    if (!screens || !parts) return;
    const std::string folder = tempFolder("hotspots");
    int index = 0;
    int each = 0;
    for (const Json& screen : screens->items) {
        if (part != 0 && each++ % 2 != part - 1) continue; // (hotspotviews1 and 2: every other screen)
        const std::string id = textOf(screen.get("id")), view = textOf(screen.get("view"));
        const std::string spotsFile = folder + "/spots" + std::to_string(index), texts = folder + "/texts" + std::to_string(index),
                          songs = folder + "/songs" + std::to_string(index);
        ++index;
        CHECK(std::system(("mkdir -p '" + songs + "'").c_str()) == 0);
        // A screen with "samples" is drawn with the manual's own recordings (assets/manual-samples), as the website's is.
        const Json* samples = screen.get("samples");
        const std::string withSamples = samples && samples->type == Json::Bool && samples->number == 1 ? " --samples '" + source + "/assets/manual-samples'" : std::string();
        const std::string command = "SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy '" + program + "' --demo --view " + view + withSamples + " --songs '" + songs + "' --hotspots '" +
                                    spotsFile + "' --texts '" + texts + "' > /dev/null 2>&1";
        CHECK(std::system(command.c_str()) == 0);
        Json drawn;
        if (!parse(readAll(spotsFile), drawn)) {
            std::printf("    %s: no hot spots written\n", id.c_str());
            ++failures;
            continue;
        }
        CHECK(textOf(drawn.get("view")) == view);
        CHECK(textOf(drawn.get("tab")) == textOf(screen.get("tab")));
        Spots spots;
        if (const Json* list = drawn.get("hotspots"))
            for (const Json& s : list->items) {
                const Json* r = s.get("rect");
                if (!r || r->items.size() != 4) continue;
                spots.push_back({textOf(s.get("id")), static_cast<int>(r->items[0].number), static_cast<int>(r->items[1].number), static_cast<int>(r->items[2].number),
                                 static_cast<int>(r->items[3].number)});
            }
        for (const std::string& f : spotFaults(spots)) {
            std::printf("    %s: %s\n", id.c_str(), f.c_str());
            ++failures;
        }
        // The parts drawn are the parts listed: no more (no words), no fewer (a tag lost).
        std::set<std::string> listed, got;
        if (const Json* list = screen.get("parts"))
            for (const Json& p : list->items) listed.insert(p.text);
        for (const auto& s : spots) got.insert(s.id);
        for (const std::string& p : listed)
            if (!got.count(p)) std::printf("    %s: %s is listed and not drawn\n", id.c_str(), p.c_str()), ++failures;
        for (const std::string& p : got)
            if (!listed.count(p)) std::printf("    %s: %s is drawn and not listed\n", id.c_str(), p.c_str()), ++failures;
        // Each part with a "shows" has that text drawn in it, at LARGE (the still's size): the part is where it says.
        textfit::Frame frames[4];
        CHECK(textfit::readFrames(texts.c_str(), frames) == 4);
        for (const auto& s : spots) {
            const Json* p = parts->get((id + ":" + s.id).c_str());
            if (!p) p = parts->get(s.id.c_str());
            const std::string shows = p ? textOf(p->get("shows")) : std::string();
            if (shows.empty()) continue;
            bool found = false;
            for (const textfit::Text& t : frames[kTextLarge].texts) {
                const float cx = t.x + t.w / 2.f, cy = t.y + t.h / 2.f;
                if (t.words == shows && cx >= s.x && cx < s.x + s.w && cy >= s.y && cy < s.y + s.h) found = true;
            }
            if (!found) std::printf("    %s: %s does not show \"%s\"\n", id.c_str(), s.id.c_str(), shows.c_str()), ++failures;
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 4 && std::string(argv[1]) == "views") {
        testTheScreens(argv[2], argv[3], argc >= 5 ? std::atoi(argv[4]) : 0);
    } else if (argc >= 2) {
        testTheRegistry();
        testTheChecksCatchEachFault();
        testTheWordsFile(argv[1]);
    } else {
        std::printf("usage: hotspots_test SOURCE_DIR | hotspots_test views SOURCE_DIR APOTHECA\n");
        return 2;
    }
    if (failures == 0) std::printf("hotspots: all passed\n");
    else std::printf("hotspots: %d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
