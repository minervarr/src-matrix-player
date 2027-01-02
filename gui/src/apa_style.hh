#pragma once
// One APA-7 typography vocabulary for every prose/document scenario in the
// app: the artist page (bio, album description, track details, credits) and
// the signal-chain page.
//
// Keeping the ladder, the 2x line pitch, the 0.5 in (3 em) first-line indent,
// the heading alignments, and the bold-label/period paragraph shape here means
// a new document page picks up the same look instead of restating constants.
//
// Desktop rendering uses Computer Modern (the app's serif body face); settings
// panels keep their Terminus chrome. That split is deliberate and unchanged.
#include <algorithm>
#include <string>
#include <vector>

#include "rich_text.hh"
#include "text_canvas.hh"
#include "text_util.hh"
#include "theme.hh"
#include "type_scale.hh"

namespace apa {

struct Style {
    float heading1;         // page/section heading: text.title, Bold, centered
    float heading2;         // act/track heading: text.body, Bold, flush left
    float body;             // body prose: text.secondary, regular
    float heading1Advance;
    float heading2Advance;
    float bodyAdvance;      // 2x body size: APA double spacing (Section 2.21)
    float firstLineIndent;  // 3 em = 0.5 in at 12 pt (Section 2.24)
    float paragraphGap;     // air between one labeled paragraph and the next

    explicit Style(const UiMetrics& m)
        : heading1(m.text.title),
          heading2(m.text.body),
          body(m.text.secondary),
          heading1Advance(m.text.title * 1.35f),
          heading2Advance(m.text.body * 1.35f),
          bodyAdvance(m.text.secondary * 2.0f),
          firstLineIndent(m.text.secondary * 3.0f),
          paragraphGap(m.space(SP_SM)) {}
};

// The scroll snap pitch for document pages: the body line advance, so a
// document scrolls by the same rhythm it draws in.
inline float scrollPitch(const UiMetrics& m) {
    return m.text.secondary * 2.0f;
}

inline bool endsSentence(const std::string& s) {
    if (s.empty()) return true;
    const char c = s.back();
    if (c == '.' || c == '!' || c == '?' || c == ')' || c == ']') return true;
    // UTF-8 closing quote / ellipsis tails: only used when the string already
    // ends in one of the punctuation marks above or a closing quote.
    if (s.size() >= 3 &&
        (s.compare(s.size() - 3, 3, "\xE2\x80\x9D") == 0 ||
         s.compare(s.size() - 3, 3, "\xE2\x80\x99") == 0 ||
         s.compare(s.size() - 3, 3, "\xE2\x80\xA6") == 0))
        return true;
    return false;
}

inline void wrapParagraphs(Canvas& canvas, const Style& st,
                           const std::vector<rich_text::RichParagraph>& paras,
                           float width,
                           std::vector<rich_text::RichWrappedLine>& out) {
    rich_text::wrapRichText(canvas, paras, width, st.body, out,
                            st.firstLineIndent);
}

// One document paragraph in the app's APA shape: optional bold label + colon,
// then the value, first-line indented, wrapped flush-left on continuation
// lines, closed with a period when no punctuation already ends it.
inline std::vector<rich_text::RichWrappedLine> wrapLabeledParagraph(
        Canvas& canvas, const Style& st, const std::string& label,
        const std::string& value, float width, bool italicValue = false,
        bool addPeriod = true) {
    rich_text::RichParagraph para;
    if (!label.empty())
        rich_text::appendRun(para, label + ": ", true, false);
    std::string body = value;
    if (addPeriod && !body.empty() && !endsSentence(body)) body += ".";
    rich_text::appendRun(para, body, false, italicValue);
    std::vector<rich_text::RichParagraph> paras;
    paras.push_back(std::move(para));
    std::vector<rich_text::RichWrappedLine> lines;
    rich_text::wrapRichText(canvas, paras, width, st.body, lines,
                            st.firstLineIndent);
    return lines;
}

// Draw one wrapped line: bold runs (role/label) are primary, everything else
// takes the caller's body colour; italic runs keep italic and body colour.
inline void drawLine(Canvas& canvas, const Style& st,
                     const rich_text::RichWrappedLine& line, float x, float y,
                     ColorRef textColor, ColorRef boldColor = CLR_TEXT_PRIMARY) {
    TextCanvas& tc = TextCanvas::of(canvas);
    float px = x + line.indent;
    for (const rich_text::RichRun& run : line.runs) {
        if (run.text.empty()) continue;
        const FontStyle fs = run.bold ? FontStyle::Bold
                           : (run.italic ? FontStyle::Italic : FontStyle::Roman);
        const ColorRef clr = run.bold ? boldColor : textColor;
        tc.textStyled(run.text, px, y, st.body, fromColorRef(clr), fs);
        px += tc.textWidthStyled(run.text, st.body, fs);
    }
}

inline float measureHeading1(Canvas& canvas, const Style& st,
                             const std::string& text, float width) {
    if (text.empty()) return 0.0f;
    std::vector<std::string> lines;
    wrapText(canvas, text, width, st.heading1, FontStyle::Bold, lines);
    if (lines.empty()) lines.push_back(text);
    return (float)lines.size() * st.heading1Advance;
}

inline float measureHeading2(Canvas& canvas, const Style& st,
                             const std::string& text, float width) {
    if (text.empty()) return 0.0f;
    std::vector<std::string> lines;
    wrapText(canvas, text, width, st.heading2, FontStyle::Bold, lines);
    if (lines.empty()) lines.push_back(text);
    return (float)lines.size() * st.heading2Advance;
}

inline float bodyHeight(const Style& st,
                        const std::vector<rich_text::RichWrappedLine>& lines) {
    float h = 0.0f;
    for (const auto& ln : lines)
        if (!ln.runs.empty()) h += st.bodyAdvance;
    return h;
}

inline float drawHeading1(Canvas& canvas, const Style& st,
                          const std::string& text, float x, float width, float y,
                          float clipTop = -1.0e30f,
                          float clipBottom = 1.0e30f) {
    if (text.empty()) return y;
    std::vector<std::string> lines;
    wrapText(canvas, text, width, st.heading1, FontStyle::Bold, lines);
    if (lines.empty()) lines.push_back(text);
    TextCanvas& tc = TextCanvas::of(canvas);
    for (const std::string& heading : lines) {
        if (y + st.heading1Advance >= clipTop && y <= clipBottom) {
            const float tw = tc.textWidthStyled(heading, st.heading1, FontStyle::Bold);
            tc.textStyled(heading, x + std::max(0.0f, (width - tw) * 0.5f), y,
                          st.heading1, fromColorRef(CLR_TEXT_PRIMARY),
                          FontStyle::Bold);
        }
        y += st.heading1Advance;
    }
    return y;
}

inline float drawHeading2(Canvas& canvas, const Style& st,
                          const std::string& text, float x, float width, float y,
                          float clipTop = -1.0e30f,
                          float clipBottom = 1.0e30f) {
    if (text.empty()) return y;
    std::vector<std::string> lines;
    wrapText(canvas, text, width, st.heading2, FontStyle::Bold, lines);
    if (lines.empty()) lines.push_back(text);
    TextCanvas& tc = TextCanvas::of(canvas);
    for (const std::string& heading : lines) {
        if (y + st.heading2Advance >= clipTop && y <= clipBottom)
            tc.textStyled(heading, x, y, st.heading2,
                          fromColorRef(CLR_TEXT_PRIMARY), FontStyle::Bold);
        y += st.heading2Advance;
    }
    return y;
}

} // namespace apa
