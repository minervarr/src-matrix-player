#include "core/credits.h"

#include <string_view>

namespace credits {
namespace {

struct Role {
    const char* key;    // letters only, already upper-case
    const char* label;
    Act act;
    int order;          // reading order inside the act, not a rank
};

// Two keys that share a label share an act and an order, so "Organization"
// and "Label" land on one line, and a remix sits with the arrangement.
const Role kRoles[] = {
    { "COMPOSER",       "Composer",   Act::Music,       0 },
    { "LYRICIST",       "Lyricist",   Act::Music,       1 },
    { "WRITER",         "Writer",     Act::Music,       2 },
    { "ARRANGER",       "Arranger",   Act::Setting,     0 },
    { "REMIXER",        "Remixer",    Act::Setting,     1 },
    { "CONDUCTOR",      "Conductor",  Act::Performance, 0 },
    { "ORCHESTRA",      "Ensemble",   Act::Performance, 1 },
    { "ENSEMBLE",       "Ensemble",   Act::Performance, 1 },
    { "SOLOIST",        "Soloist",    Act::Performance, 2 },
    { "PERFORMER",      "Performer",  Act::Performance, 3 },
    { "FEATUREDARTIST", "Featured",   Act::Performance, 4 },
    { "PRODUCER",       "Producer",   Act::Recording,   0 },
    { "ENGINEER",       "Engineer",   Act::Recording,   1 },
    { "MIXER",          "Mixer",      Act::Recording,   2 },
    { "MIXINGENGINEER", "Mixer",      Act::Recording,   2 },
    { "LABEL",          "Label",      Act::Issue,       0 },
    { "ORGANIZATION",   "Label",      Act::Issue,       0 },
    { "PUBLISHER",      "Label",      Act::Issue,       0 },
    { "COPYRIGHT",      "Copyright",  Act::Issue,       1 },
};

std::string foldKey(std::string_view key) {
    std::string o;
    o.reserve(key.size());
    for (unsigned char c : key) {
        if (c == ' ' || c == '_' || c == '-' || c == '\t') continue;
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
        o.push_back((char)c);
    }
    return o;
}

const Role* findRole(std::string_view key) {
    const std::string folded = foldKey(key);
    for (const Role& r : kRoles)
        if (folded == r.key) return &r;
    return nullptr;
}

std::string trim(std::string_view v) {
    size_t b = 0, e = v.size();
    while (b < e && (v[b] == ' ' || v[b] == '\t' || v[b] == '\n' || v[b] == '\r'))
        ++b;
    while (e > b && (v[e - 1] == ' ' || v[e - 1] == '\t' || v[e - 1] == '\n' ||
                     v[e - 1] == '\r'))
        --e;
    return std::string(v.substr(b, e - b));
}

struct Bucket {
    std::string label;
    Act act = Act::Music;
    int order = 0;
    std::vector<std::string> people;
};

Bucket* bucketFor(std::vector<Bucket>& buckets, Act act, std::string label, int order) {
    for (Bucket& b : buckets)
        if (b.act == act && b.label == label) return &b;
    Bucket b;
    b.label = std::move(label);
    b.act = act;
    b.order = order;
    buckets.push_back(std::move(b));
    return &buckets.back();
}

Bucket* bucketFor(std::vector<Bucket>& buckets, const Role& role) {
    return bucketFor(buckets, role.act, role.label, role.order);
}

void addPerson(Bucket& b, const std::string& name) {
    if (name.empty()) return;
    for (const std::string& have : b.people)
        if (have == name) return;
    b.people.push_back(name);
}

std::vector<CreditLine> sortedLines(std::vector<Bucket>& buckets) {
    // File order arrives arbitrary. Group by act, and within an act keep
    // the reading order. A handful of roles, so a direct insertion keeps
    // the file free of <algorithm> for one loop.
    for (size_t i = 1; i < buckets.size(); ++i) {
        Bucket cur = std::move(buckets[i]);
        size_t j = i;
        while (j > 0 &&
               ((int)buckets[j - 1].act > (int)cur.act ||
                (buckets[j - 1].act == cur.act && buckets[j - 1].order > cur.order))) {
            buckets[j] = std::move(buckets[j - 1]);
            --j;
        }
        buckets[j] = std::move(cur);
    }
    std::vector<CreditLine> out;
    out.reserve(buckets.size());
    for (const Bucket& b : buckets) {
        if (b.people.empty()) continue;
        CreditLine line;
        line.act = b.act;
        line.role = b.label;
        line.people = b.people;
        out.push_back(std::move(line));
    }
    return out;
}

struct QobuzRole {
    const char* key;
    const char* label;
    Act act;
    int order;
};

const QobuzRole kQobuzRoles[] = {
    { "COMPOSER",               "Composer",             Act::Music,       0 },
    { "LYRICIST",               "Lyricist",             Act::Music,       1 },
    { "WRITER",                 "Writer",               Act::Music,       2 },
    { "SONGWRITER",             "Writer",               Act::Music,       2 },
    { "ARRANGER",               "Arranger",             Act::Setting,     0 },
    { "RECORDINGARRANGER",      "Arranger",             Act::Setting,     0 },
    { "REMIXER",                "Remixer",              Act::Setting,     1 },
    { "CONDUCTOR",              "Conductor",            Act::Performance, 0 },
    { "ORCHESTRA",              "Ensemble",             Act::Performance, 1 },
    { "ENSEMBLE",               "Ensemble",             Act::Performance, 1 },
    { "SOLOIST",                "Soloist",              Act::Performance, 2 },
    { "PERFORMER",              "Performer",            Act::Performance, 3 },
    { "MAINARTIST",             "Performer",            Act::Performance, 3 },
    { "ASSOCIATEDPERFORMER",    "Performer",            Act::Performance, 3 },
    { "FEATUREDARTIST",         "Featured",             Act::Performance, 4 },
    { "FEATURED",               "Featured",             Act::Performance, 4 },
    { "VOCALS",                 "Vocals",               Act::Performance, 5 },
    { "BACKGROUNDVOCAL",        "Background vocal",     Act::Performance, 6 },
    { "PRODUCER",               "Producer",             Act::Recording,   0 },
    { "COPRODUCER",             "Co-producer",          Act::Recording,   1 },
    { "VOCALPRODUCER",          "Vocal producer",       Act::Recording,   2 },
    { "ADDITIONALPRODUCTION",   "Additional production",Act::Recording,   3 },
    { "RECORDINGENGINEER",      "Engineer",             Act::Recording,   4 },
    { "ENGINEER",               "Engineer",             Act::Recording,   4 },
    { "ASSISTANTRECORDINGENGINEER", "Assistant engineer",Act::Recording,  5 },
    { "MIXINGENGINEER",         "Mixer",                Act::Recording,   6 },
    { "MIXER",                  "Mixer",                Act::Recording,   6 },
    { "ASSISTANTMIXINGENGINEER","Assistant mixer",      Act::Recording,   7 },
    { "MASTERINGENGINEER",      "Mastering engineer",   Act::Recording,   8 },
    { "PROGRAMMER",             "Programmer",           Act::Recording,   9 },
    { "A&RADMINISTRATOR",       "A&R administrator",    Act::Recording,   40 },
    { "LABEL",                  "Label",                Act::Issue,       0 },
    { "ORGANIZATION",           "Label",                Act::Issue,       0 },
    { "PUBLISHER",              "Label",                Act::Issue,       0 },
    { "COPYRIGHT",              "Copyright",            Act::Issue,       1 },
};

const QobuzRole* findQobuzRole(const std::string& folded) {
    for (const QobuzRole& r : kQobuzRoles)
        if (folded == r.key) return &r;
    return nullptr;
}

bool contains(std::string_view s, std::string_view needle) {
    return s.find(needle) != std::string_view::npos;
}

struct ResolvedRole {
    Act act;
    std::string label;
    int order;
};

// Classify an arbitrary instrument/role Qobuz supplies (Viola, Choir, ...).
// Known roles above keep their canonical label; anything else gets its own
// role line, in the act inferred from the word. One token can produce several
// roles: Qobuz's combined "ComposerLyricist" is both a composer and a lyricist.
void classifyQobuzRole(const std::string& token, std::vector<ResolvedRole>& out) {
    const std::string folded = foldKey(token);
    if (folded == "COMPOSERLYRICIST") {
        out.push_back({ Act::Music, "Composer", 0 });
        out.push_back({ Act::Music, "Lyricist", 1 });
        return;
    }
    if (const QobuzRole* r = findQobuzRole(folded)) {
        out.push_back({ r->act, r->label, r->order });
        return;
    }
    Act act = Act::Performance;
    int order = 60;
    if (contains(folded, "PRODUC") || contains(folded, "ENGINEER") ||
        contains(folded, "MIX") || contains(folded, "MASTER") ||
        contains(folded, "PROGRAM") || contains(folded, "ADMIN")) {
        act = Act::Recording;
        order = 50;
    } else if (contains(folded, "ARRANG") || contains(folded, "REMIX")) {
        act = Act::Setting;
        order = 50;
    } else if (contains(folded, "COMPOS") || contains(folded, "LYRIC") ||
               contains(folded, "WRIT")) {
        act = Act::Music;
        order = 50;
    }
    out.push_back({ act, token, order });
}

bool isKnownQobuzRole(const std::string& token) {
    const std::string folded = foldKey(token);
    if (folded == "COMPOSERLYRICIST") return true;
    if (findQobuzRole(folded)) return true;
    return contains(folded, "PRODUC") || contains(folded, "ENGINEER") ||
           contains(folded, "MIX") || contains(folded, "MASTER") ||
           contains(folded, "PROGRAM") || contains(folded, "ADMIN") ||
           contains(folded, "ARRANG") || contains(folded, "REMIX") ||
           contains(folded, "COMPOS") || contains(folded, "LYRIC") ||
           contains(folded, "WRIT");
}

std::vector<std::string> splitCommas(const std::string& s) {
    std::vector<std::string> parts;
    size_t p = 0;
    while (p <= s.size()) {
        const size_t comma = s.find(',', p);
        const size_t e = comma == std::string::npos ? s.size() : comma;
        std::string part = trim(std::string_view(s).substr(p, e - p));
        if (!part.empty()) parts.push_back(std::move(part));
        if (comma == std::string::npos) break;
        p = comma + 1;
    }
    return parts;
}

} // namespace

bool isCreditTag(std::string_view key) {
    return findRole(key) != nullptr;
}

const char* actHeading(Act act) {
    switch (act) {
    case Act::Music:       return "Music";
    case Act::Setting:     return "Arrangement";
    case Act::Performance: return "Performance";
    case Act::Recording:   return "Recording";
    case Act::Issue:       return "Release";
    }
    return "";
}

bool settingIsTheWork(const std::vector<CreditLine>& lines) {
    bool setting = false;
    for (const CreditLine& line : lines) {
        if (line.act == Act::Music) return false;
        if (line.act == Act::Setting) setting = true;
    }
    return setting;
}

std::vector<CreditLine> fromTags(const std::vector<std::string>& entries) {
    std::vector<Bucket> buckets;
    for (const std::string& entry : entries) {
        const size_t eq = entry.find('=');
        if (eq == std::string::npos) continue;
        const Role* role = findRole(std::string_view(entry).substr(0, eq));
        if (!role) continue;
        Bucket* b = bucketFor(buckets, *role);
        const std::string raw = trim(std::string_view(entry).substr(eq + 1));
        size_t start = 0;
        while (start <= raw.size()) {
            const size_t semi = raw.find(';', start);
            const size_t n = semi == std::string::npos ? raw.size() - start : semi - start;
            addPerson(*b, trim(std::string_view(raw).substr(start, n)));
            if (semi == std::string::npos) break;
            start = semi + 1;
        }
    }

    return sortedLines(buckets);
}

std::vector<CreditLine> fromQobuzPerformers(const std::vector<std::string>& performers) {
    std::vector<Bucket> buckets;
    for (const std::string& block : performers) {
        size_t pos = 0;
        while (pos <= block.size()) {
            const size_t sep = block.find(" - ", pos);
            const size_t end = sep == std::string::npos ? block.size() : sep;
            const std::string entry = trim(std::string_view(block).substr(pos, end - pos));
            if (!entry.empty()) {
                std::string person;
                std::vector<std::string> roleTokens;
                const size_t colon = entry.find(':');
                const size_t firstComma = entry.find(',');
                if (colon != std::string::npos &&
                    (firstComma == std::string::npos || colon < firstComma)) {
                    // Qobuz sometimes writes "Name: Role, Role".
                    person = trim(std::string_view(entry).substr(0, colon));
                    roleTokens = splitCommas(entry.substr(colon + 1));
                } else {
                    std::vector<std::string> parts = splitCommas(entry);
                    if (parts.size() >= 2) {
                        person = parts[0];
                        size_t firstRole = 1;
                        while (firstRole < parts.size()) {
                            const std::string& tok = parts[firstRole];
                            const std::string folded = foldKey(tok);
                            if (folded == "JR" || folded == "JR." || folded == "SR" ||
                                folded == "SR." || folded == "II" ||
                                folded == "III" || folded == "IV") {
                                person += ", " + tok;
                                firstRole++;
                                continue;
                            }
                            // Joint performer credit written as
                            // "ROSALÍA, Björk & Yves Tumor, AssociatedPerformer":
                            // the middle token is a name, not a role.
                            if (firstRole + 1 < parts.size() &&
                                tok.find(" & ") != std::string::npos &&
                                !isKnownQobuzRole(tok) &&
                                isKnownQobuzRole(parts[firstRole + 1])) {
                                person += " & " + tok;
                                firstRole++;
                                continue;
                            }
                            break;
                        }
                        for (size_t i = firstRole; i < parts.size(); i++)
                            roleTokens.push_back(parts[i]);
                    }
                }
                if (!person.empty()) {
                    for (const std::string& roleToken : roleTokens) {
                        std::vector<ResolvedRole> roles;
                        classifyQobuzRole(roleToken, roles);
                        for (const ResolvedRole& r : roles) {
                            Bucket* b = bucketFor(buckets, r.act, r.label, r.order);
                            addPerson(*b, person);
                        }
                    }
                }
            }
            if (sep == std::string::npos) break;
            pos = sep + 3;
        }
    }
    return sortedLines(buckets);
}

} // namespace credits
