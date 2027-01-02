#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct LyricLine {
    int64_t timeMs = 0;
    std::string text;
};

struct Lyrics {
    std::string title;
    std::string artist;
    std::string language;
    std::vector<LyricLine> lines;

    bool empty() const { return lines.empty(); }
};

// Parses standard timed LRC (`[mm:ss.xx]line`, optional header tags and
// multiple timestamps per line). Never throws; malformed input yields an
// empty result.
bool parseLrc(const std::string& text, Lyrics& out);

// Parses the raw Qobuz lyrics JSON saved by Streamer (`original.lines[]` with
// `line`, `start`, `end` in milliseconds). Also handles a top-level `lrc`-like
// array if present.
bool parseQobuzLyricsJson(const std::string& json, Lyrics& out);

// Loads `<stem>.lrc` or `<stem>.json` beside `audioPath` (the first with at
// least one timed line wins). Returns true when lyrics were loaded.
bool loadLyricsForAudio(const std::string& audioPath, Lyrics& out);

// Index of the active line at `posMs`: the last line whose timestamp is <=
// posMs, or -1 before the first timed line.
int activeLyricIndex(const Lyrics& lyrics, int64_t posMs);
