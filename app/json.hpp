#pragma once
// Just enough JSON: the chord packs (chords.cpp) and the interactive manual's words (tests/hotspots_test.cpp).
// Moved here from chords.cpp on 2026-12-01, unchanged. A u escape reads as '?' (a name needs none).

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace apotheca {
namespace json {

struct Json {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;

    const Json* get(const char* key) const {
        for (const auto& f : fields)
            if (f.first == key) return &f.second;
        return nullptr;
    }
    bool isWhole() const { return type == Number && number == std::floor(number) && std::fabs(number) < 1e6; }
};

class Reader {
public:
    explicit Reader(const std::string& text) : s_(text) {}
    bool document(Json& out) {
        if (!value(out, 0)) return false;
        space();
        return at_ == s_.size();
    }

private:
    static constexpr int kDeepest = 32;
    static constexpr std::size_t kMostNodes = 65536; // past this many values it is no chord pack (a file of small ones must not eat the RAM)
    std::size_t nodes_ = 0;
    void space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\n' || s_[at_] == '\r' || s_[at_] == '\t')) ++at_;
    }
    bool word(const char* w) {
        const std::size_t n = std::strlen(w);
        if (s_.compare(at_, n, w) != 0) return false;
        at_ += n;
        return true;
    }
    bool string(std::string& out) {
        if (at_ >= s_.size() || s_[at_] != '"') return false;
        for (++at_; at_ < s_.size(); ++at_) {
            const char c = s_[at_];
            if (c == '"') { ++at_; return true; }
            if (c != '\\') { out += c; continue; }
            if (++at_ >= s_.size()) return false;
            const char e = s_[at_];
            if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r' || e == 'b' || e == 'f') out += ' ';
            else if (e == 'u') { // not needed for names; keep the place
                if (at_ + 4 >= s_.size()) return false;
                at_ += 4;
                out += '?';
            } else out += e; // \" \\ \/
        }
        return false;
    }
    bool value(Json& out, int depth) {
        if (depth > kDeepest || ++nodes_ > kMostNodes) return false;
        space();
        if (at_ >= s_.size()) return false;
        const char c = s_[at_];
        if (c == '{') {
            out.type = Json::Object;
            ++at_;
            space();
            if (at_ < s_.size() && s_[at_] == '}') { ++at_; return true; }
            for (;;) {
                space();
                std::string key;
                if (!string(key)) return false;
                space();
                if (at_ >= s_.size() || s_[at_++] != ':') return false;
                out.fields.emplace_back(key, Json());
                if (!value(out.fields.back().second, depth + 1)) return false;
                space();
                if (at_ >= s_.size()) return false;
                if (s_[at_] == ',') { ++at_; continue; }
                return s_[at_++] == '}';
            }
        }
        if (c == '[') {
            out.type = Json::Array;
            ++at_;
            space();
            if (at_ < s_.size() && s_[at_] == ']') { ++at_; return true; }
            for (;;) {
                out.items.emplace_back();
                if (!value(out.items.back(), depth + 1)) return false;
                space();
                if (at_ >= s_.size()) return false;
                if (s_[at_] == ',') { ++at_; continue; }
                return s_[at_++] == ']';
            }
        }
        if (c == '"') { out.type = Json::String; return string(out.text); }
        if (word("true")) { out.type = Json::Bool; out.number = 1; return true; }
        if (word("false")) { out.type = Json::Bool; return true; }
        if (word("null")) return true;
        const char* start = s_.c_str() + at_;
        char* end = nullptr;
        out.number = std::strtod(start, &end);
        if (end == start || !(c == '-' || (c >= '0' && c <= '9'))) return false;
        out.type = Json::Number;
        at_ += static_cast<std::size_t>(end - start);
        return true;
    }

    const std::string& s_;
    std::size_t at_ = 0;
};

} // namespace json
} // namespace apotheca
