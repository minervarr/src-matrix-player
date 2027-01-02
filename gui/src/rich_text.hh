#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "canvas.hh"
#include "text_canvas.hh"
#include "text_font.hh"

// Small dependency-free HTML/plain-text reader for album descriptions and
// artist biographies (the HTML Streamer/Qobuz saves byte-for-byte). It keeps
// paragraph breaks, line breaks, emphasis (<em>/<i>) and weight
// (<b>/<strong>) with a styled-run model that the artist page wraps and draws
// itself. Not a general browser: enough HTML for the metadata Qobuz returns.

namespace rich_text {

struct RichRun {
    std::string text;
    bool bold = false;
    bool italic = false;
};

using RichParagraph = std::vector<RichRun>;

struct RichWrappedLine {
    std::vector<RichRun> runs;
    float indent = 0.0f;         // first-line paragraph indent (APA body text)
};

inline void appendRun(RichParagraph& p, const std::string& text, bool bold, bool italic) {
    if (text.empty()) return;
    if (!p.empty() && p.back().bold == bold && p.back().italic == italic)
        p.back().text += text;
    else
        p.push_back(RichRun{text, bold, italic});
}

inline void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

inline std::string decodeEntity(const std::string& ent) {
    if (ent.empty()) return "&" + ent + ";";
    if (ent[0] == '#') {
        uint32_t cp = 0;
        try {
            if (ent.size() > 2 && (ent[1] == 'x' || ent[1] == 'X'))
                cp = (uint32_t)std::stoul(ent.substr(2), nullptr, 16);
            else
                cp = (uint32_t)std::stoul(ent.substr(1), nullptr, 10);
        } catch (...) { return "&" + ent + ";"; }
        std::string out;
        appendUtf8(out, cp);
        return out;
    }
    if (ent == "amp") return "&";
    if (ent == "lt") return "<";
    if (ent == "gt") return ">";
    if (ent == "quot" || ent == "QUOT") return "\"";
    if (ent == "apos") return "'";
    if (ent == "nbsp") return " ";
    if (ent == "mdash") return "\xE2\x80\x94";
    if (ent == "ndash") return "\xE2\x80\x93";
    if (ent == "hellip") return "\xE2\x80\xA6";
    if (ent == "rsquo") return "\xE2\x80\x99";
    if (ent == "lsquo") return "\xE2\x80\x98";
    if (ent == "ldquo") return "\xE2\x80\x9C";
    if (ent == "rdquo") return "\xE2\x80\x9D";
    if (ent == "copy") return "\xC2\xA9";
    if (ent == "eacute") return "\xC3\xA9";
    if (ent == "egrave") return "\xC3\xA8";
    if (ent == "aacute") return "\xC3\xA1";
    if (ent == "oacute") return "\xC3\xB3";
    if (ent == "iacute") return "\xC3\xAD";
    if (ent == "uacute") return "\xC3\xBA";
    if (ent == "ntilde") return "\xC3\xB1";
    return "&" + ent + ";";
}

inline std::string lowerTag(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

inline bool isBlockTag(const std::string& name) {
    return name == "p" || name == "div" || name == "blockquote" ||
           name == "h1" || name == "h2" || name == "h3" ||
           name == "h4" || name == "h5" || name == "h6" || name == "li";
}

inline std::vector<RichParagraph> parseRichText(const std::string& input) {
    std::vector<RichParagraph> paras;
    RichParagraph cur;
    bool html = input.find('<') != std::string::npos;
    bool bold = false, italic = false;
    int boldDepth = 0, italicDepth = 0;
    bool pendingSpace = false;

    auto flushParagraph = [&]() {
        while (!cur.empty() && cur.back().text.empty()) cur.pop_back();
        if (!cur.empty()) paras.push_back(std::move(cur));
        cur.clear();
        pendingSpace = false;
    };
    auto appendNewline = [&]() {
        appendRun(cur, "\n", false, false);
        pendingSpace = false;
    };

    auto appendText = [&](const std::string& text) {
        if (text.empty()) return;
        if (!html) {
            for (char c : text) {
                if (c == '\r') continue;
                if (c == '\n') appendNewline();
                else appendRun(cur, std::string(1, c), bold, italic);
            }
            return;
        }
        for (size_t i = 0; i < text.size(); i++) {
            unsigned char c = (unsigned char)text[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                if (!cur.empty() && !(cur.back().text.size() == 1 && cur.back().text[0] == '\n'))
                    pendingSpace = true;
                continue;
            }
            if (pendingSpace) {
                if (!cur.empty() && !(cur.back().text.size() == 1 && cur.back().text[0] == '\n'))
                    appendRun(cur, " ", false, false);
                pendingSpace = false;
            }
            appendRun(cur, std::string(1, (char)c), bold, italic);
        }
    };

    size_t i = 0;
    while (i < input.size()) {
        if (html && i + 4 <= input.size() && input.compare(i, 4, "<!--") == 0) {
            size_t end = input.find("-->", i + 4);
            i = end == std::string::npos ? input.size() : end + 3;
            continue;
        }
        if (html && input[i] == '<') {
            size_t end = input.find('>', i + 1);
            if (end == std::string::npos) break;
            std::string raw = input.substr(i + 1, end - i - 1);
            i = end + 1;
            if (raw.empty() || raw[0] == '!') continue;
            bool closing = raw[0] == '/';
            size_t start = closing ? 1 : 0;
            size_t nameEnd = start;
            while (nameEnd < raw.size() &&
                   (std::isalnum((unsigned char)raw[nameEnd]) || raw[nameEnd] == '-'))
                nameEnd++;
            std::string name = lowerTag(raw.substr(start, nameEnd - start));
            if (name == "script" || name == "style" || name == "head" || name == "title") {
                if (!closing) {
                    // Skip raw-text element body to its closing tag.
                    std::string close = "</" + name;
                    size_t at = input.find(close, i);
                    if (at == std::string::npos) { i = input.size(); }
                    else {
                        size_t gt = input.find('>', at);
                        i = gt == std::string::npos ? input.size() : gt + 1;
                    }
                }
                continue;
            }
            if (name == "br") { appendNewline(); continue; }
            if (name == "b" || name == "strong") {
                if (closing) { if (boldDepth > 0) boldDepth--; }
                else boldDepth++;
                bold = boldDepth > 0;
                continue;
            }
            if (name == "i" || name == "em") {
                if (closing) { if (italicDepth > 0) italicDepth--; }
                else italicDepth++;
                italic = italicDepth > 0;
                continue;
            }
            if (isBlockTag(name)) {
                if (!closing && name == "li") {
                    flushParagraph();
                    appendRun(cur, "\xC2\xB7 ", false, false);   // bullet
                } else {
                    flushParagraph();
                }
                continue;
            }
            continue;
        }
        if (html && input[i] == '&') {
            size_t semi = input.find(';', i + 1);
            if (semi != std::string::npos && semi - i <= 12) {
                std::string ent = input.substr(i + 1, semi - i - 1);
                appendText(decodeEntity(ent));
                i = semi + 1;
                continue;
            }
        }
        appendText(std::string(1, input[i]));
        i++;
    }
    flushParagraph();

    // Trim empty edges / collapse duplicate empty paragraphs.
    while (paras.empty() == false && paras.front().empty()) paras.erase(paras.begin());
    while (!paras.empty() && paras.back().empty()) paras.pop_back();
    return paras;
}

inline float styleSizeWidth(Canvas& c, const std::string& s, float size, bool bold, bool italic) {
    if (s.empty()) return 0.0f;
    const FontStyle st = bold ? FontStyle::Bold : (italic ? FontStyle::Italic : FontStyle::Roman);
    return TextCanvas::of(c).textWidthStyled(s, size, st);
}

inline void appendWrappedRun(RichWrappedLine& line, const std::string& text,
                             bool bold, bool italic) {
    if (text.empty()) return;
    if (!line.runs.empty() && line.runs.back().bold == bold && line.runs.back().italic == italic)
        line.runs.back().text += text;
    else
        line.runs.push_back(RichRun{text, bold, italic});
}

inline void wrapRichText(Canvas& c, const std::vector<RichParagraph>& paras,
                         float maxW, float size, std::vector<RichWrappedLine>& out,
                         float firstLineIndent = 0.0f) {
    out.clear();
    if (maxW <= 0.0f) return;
    const float spaceW = TextCanvas::of(c).textWidthStyled(" ", size, FontStyle::Roman);

    for (size_t pi = 0; pi < paras.size(); pi++) {
        // Split paragraph into hard lines on '\n'.
        std::vector<RichParagraph> hardLines;
        hardLines.push_back({});
        for (const RichRun& run : paras[pi]) {
            size_t start = 0;
            for (size_t k = 0; k <= run.text.size(); k++) {
                if (k == run.text.size() || run.text[k] == '\n') {
                    if (k > start)
                        appendRun(hardLines.back(), run.text.substr(start, k - start),
                                  run.bold, run.italic);
                    if (k < run.text.size()) hardLines.push_back({});
                    start = k + 1;
                }
            }
        }
        bool paragraphStart = true;   // APA first-line indent, no blank gap line

        for (const RichParagraph& hl : hardLines) {
            // Tokenize this hard line into words (space-separated).
            struct Word { std::vector<RichRun> runs; float width = 0.0f; };
            std::vector<Word> words;
            Word curWord;
            auto finishWord = [&]() {
                if (curWord.runs.empty()) return;
                float w = 0.0f;
                for (const RichRun& r : curWord.runs)
                    w += styleSizeWidth(c, r.text, size, r.bold, r.italic);
                curWord.width = w;
                words.push_back(std::move(curWord));
                curWord = Word{};
            };
            for (const RichRun& run : hl) {
                for (char ch : run.text) {
                    if (ch == ' ' || ch == '\t') {
                        finishWord();
                        continue;
                    }
                    if (!curWord.runs.empty() &&
                        curWord.runs.back().bold == run.bold &&
                        curWord.runs.back().italic == run.italic)
                        curWord.runs.back().text += ch;
                    else
                        curWord.runs.push_back(RichRun{std::string(1, ch), run.bold, run.italic});
                }
            }
            finishWord();

            if (words.empty()) {
                paragraphStart = true;   // blank line / <br><br> starts a paragraph
                continue;
            }

            RichWrappedLine line;
            float lineW = 0.0f;
            float lineMaxW = maxW;
            auto beginLine = [&]() {
                line = RichWrappedLine{};
                line.indent = paragraphStart ? firstLineIndent : 0.0f;
                lineMaxW = std::max(1.0f, maxW - line.indent);
                lineW = 0.0f;
            };
            auto flushLine = [&]() {
                if (!line.runs.empty()) out.push_back(std::move(line));
                paragraphStart = false;
                beginLine();
            };
            beginLine();
            for (const Word& w : words) {
                const float add = line.runs.empty() ? w.width : spaceW + w.width;
                if (!line.runs.empty() && lineW + add > lineMaxW) flushLine();
                if (line.runs.empty()) {
                    if (w.width <= lineMaxW) {
                        for (const auto& r : w.runs)
                            appendWrappedRun(line, r.text, r.bold, r.italic);
                        lineW = w.width;
                    } else {
                        // A single word longer than the column: break it by
                        // codepoint chunks so nothing overflows.
                        std::string chunk;
                        bool cbold = false, citalic = false;
                        float cw = 0.0f;
                        for (const RichRun& r : w.runs) {
                            size_t p = 0;
                            while (p < r.text.size()) {
                                unsigned char ch = (unsigned char)r.text[p];
                                size_t len = 1;
                                if ((ch & 0xE0) == 0xC0) len = 2;
                                else if ((ch & 0xF0) == 0xE0) len = 3;
                                else if ((ch & 0xF8) == 0xF0) len = 4;
                                if (p + len > r.text.size()) len = 1;
                                std::string cp = r.text.substr(p, len);
                                p += len;
                                float wcp = styleSizeWidth(c, cp, size, r.bold, r.italic);
                                if (!chunk.empty() && cw + wcp > lineMaxW) {
                                    appendWrappedRun(line, chunk, cbold, citalic);
                                    flushLine();
                                    chunk.clear();
                                    cw = 0.0f;
                                }
                                if (chunk.empty()) { cbold = r.bold; citalic = r.italic; }
                                chunk += cp;
                                cw += wcp;
                            }
                        }
                        if (!chunk.empty()) {
                            appendWrappedRun(line, chunk, cbold, citalic);
                            lineW = cw;
                        }
                    }
                } else {
                    appendWrappedRun(line, " ", false, false);
                    for (const auto& r : w.runs)
                        appendWrappedRun(line, r.text, r.bold, r.italic);
                    lineW += add;
                }
            }
            flushLine();
        }
    }
    while (!out.empty() && out.back().runs.empty()) out.pop_back();
}

inline void drawRichTextLine(Canvas& c, const RichWrappedLine& line,
                             float x, float y, float size, Color color) {
    float px = x;
    for (const RichRun& r : line.runs) {
        if (r.text.empty()) continue;
        const FontStyle st = r.bold ? FontStyle::Bold
                            : (r.italic ? FontStyle::Italic : FontStyle::Roman);
        TextCanvas::of(c).textStyled(r.text, px, y, size, color, st);
        px += TextCanvas::of(c).textWidthStyled(r.text, size, st);
    }
}

} // namespace rich_text
