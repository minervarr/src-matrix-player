#include "core/lyrics.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string_view>

#include "json.hpp"

namespace fs = std::filesystem;

namespace {

std::string trimCopy(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return std::string(s.substr(a, b - a));
}

bool parseTimestamp(const std::string& tag, int64_t& ms) {
    // mm:ss.xx / mm:ss.xxx / mm:ss:xx / m:ss.xx
    const size_t colon = tag.find(':');
    if (colon == std::string::npos || colon == 0) return false;
    for (size_t i = 0; i < colon; i++)
        if (!std::isdigit((unsigned char)tag[i])) return false;
    long long min = 0;
    for (size_t i = 0; i < colon; i++) min = min * 10 + (tag[i] - '0');
    size_t p = colon + 1;
    size_t secStart = p;
    while (p < tag.size() && std::isdigit((unsigned char)tag[p])) p++;
    if (p - secStart != 2) return false;
    long long sec = (tag[secStart] - '0') * 10 + (tag[secStart + 1] - '0');
    long long frac = 0;
    int digits = 0;
    if (p < tag.size() && (tag[p] == '.' || tag[p] == ':')) {
        p++;
        while (p < tag.size() && std::isdigit((unsigned char)tag[p]) && digits < 3) {
            frac = frac * 10 + (tag[p] - '0');
            digits++;
            p++;
        }
    }
    if (p != tag.size()) return false;
    while (digits < 3) { frac *= 10; digits++; }
    ms = min * 60000 + sec * 1000 + frac;
    return true;
}

} // namespace

bool parseLrc(const std::string& text, Lyrics& out) {
    out = Lyrics{};
    int64_t offsetMs = 0;
    std::vector<LyricLine> lines;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string row = trimCopy(std::string_view(text).substr(pos, nl - pos));
        pos = nl + 1;
        if (row.empty()) { if (nl == text.size()) break; continue; }

        std::vector<int64_t> stamps;
        size_t i = 0;
        while (i < row.size() && row[i] == '[') {
            size_t close = row.find(']', i + 1);
            if (close == std::string::npos) break;
            std::string tag = row.substr(i + 1, close - i - 1);
            int64_t t = 0;
            if (parseTimestamp(tag, t)) {
                stamps.push_back(t);
                i = close + 1;
                continue;
            }
            // Metadata header tags: [ti:...], [ar:...], [offset:...]
            size_t colon = tag.find(':');
            if (colon != std::string::npos) {
                std::string key = tag.substr(0, colon);
                std::string val = tag.substr(colon + 1);
                if (key == "ti" && out.title.empty()) out.title = trimCopy(val);
                else if (key == "ar" && out.artist.empty()) out.artist = trimCopy(val);
                else if (key == "offset") {
                    try { offsetMs = std::stoll(trimCopy(val)); } catch (...) {}
                }
            }
            i = close + 1;
        }
        if (stamps.empty()) { if (nl == text.size()) break; continue; }
        std::string lyric = trimCopy(std::string_view(row).substr(i));
        if (lyric.empty()) { if (nl == text.size()) break; continue; }
        for (int64_t t : stamps) {
            LyricLine ln;
            ln.timeMs = std::max<int64_t>(0, t + offsetMs);
            ln.text = lyric;
            lines.push_back(std::move(ln));
        }
        if (nl == text.size()) break;
    }
    std::stable_sort(lines.begin(), lines.end(),
                     [](const LyricLine& a, const LyricLine& b) { return a.timeMs < b.timeMs; });
    out.lines = std::move(lines);
    return !out.lines.empty();
}

bool parseQobuzLyricsJson(const std::string& json, Lyrics& out) {
    out = Lyrics{};
    try {
        auto root = nlohmann::json::parse(json);
        const nlohmann::json* orig = nullptr;
        if (root.is_object() && root.contains("original") && root["original"].is_object())
            orig = &root["original"];
        if (!orig) return false;
        if (orig->contains("lang") && (*orig)["lang"].is_string())
            out.language = (*orig)["lang"].get<std::string>();
        if (!orig->contains("lines") || !(*orig)["lines"].is_array()) return false;
        for (const auto& item : (*orig)["lines"]) {
            if (!item.is_object()) continue;
            if (!item.contains("line") || !item["line"].is_string()) continue;
            if (!item.contains("start") || !item["start"].is_number()) continue;
            std::string txt = item["line"].get<std::string>();
            if (txt.empty()) continue;
            LyricLine ln;
            ln.timeMs = (int64_t)item["start"].get<double>();
            ln.text = std::move(txt);
            out.lines.push_back(std::move(ln));
        }
        std::stable_sort(out.lines.begin(), out.lines.end(),
                         [](const LyricLine& a, const LyricLine& b) { return a.timeMs < b.timeMs; });
        return !out.lines.empty();
    } catch (...) {
        return false;
    }
}

static bool readTextFile(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    if (n <= 0 || n > 4 * 1024 * 1024) return false;
    f.seekg(0, std::ios::beg);
    out.resize((size_t)n);
    f.read(out.data(), n);
    return f.good() || f.gcount() == n;
}

bool loadLyricsForAudio(const std::string& audioPath, Lyrics& out) {
    out = Lyrics{};
    if (audioPath.empty()) return false;
    fs::path base = fs::u8path(audioPath);
    base.replace_extension();

    fs::path lrc = base;
    lrc += ".lrc";
    std::error_code ec;
    if (fs::exists(lrc, ec)) {
        std::string text;
        if (readTextFile(lrc, text) && parseLrc(text, out))
            return true;
    }
    fs::path js = base;
    js += ".json";
    if (fs::exists(js, ec)) {
        std::string text;
        if (readTextFile(js, text) && parseQobuzLyricsJson(text, out))
            return true;
    }
    out = Lyrics{};
    return false;
}

int activeLyricIndex(const Lyrics& lyrics, int64_t posMs) {
    int active = -1;
    for (int i = 0; i < (int)lyrics.lines.size(); i++) {
        if (lyrics.lines[(size_t)i].timeMs <= posMs) active = i;
        else break;
    }
    return active;
}
