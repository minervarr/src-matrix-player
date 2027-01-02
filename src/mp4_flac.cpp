#include "mp4_flac.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

namespace fs = std::filesystem;

namespace {

struct Box {
    uint64_t off = 0;      // box start
    uint64_t size = 0;     // total box size including header
    uint32_t header = 0;   // 8 or 16 (64-bit size)
    char     type[5] = {0,0,0,0,0};
};

struct Reader {
    std::ifstream in;
    uint64_t fileSize = 0;

    bool open(const std::string& path) {
        in.open(fs::u8path(path), std::ios::binary);
        if (!in) return false;
        in.seekg(0, std::ios::end);
        std::streamoff end = in.tellg();
        if (end <= 0) return false;
        fileSize = (uint64_t)end;
        return true;
    }

    bool readAt(uint64_t off, void* buf, size_t n) {
        if (n == 0) return true;
        if (off > fileSize || n > fileSize - off) return false;
        in.clear();
        in.seekg((std::streamoff)off, std::ios::beg);
        in.read((char*)buf, (std::streamsize)n);
        return in.good() || in.gcount() == (std::streamsize)n;
    }

    bool u32(uint64_t off, uint32_t& v) {
        uint8_t b[4];
        if (!readAt(off, b, 4)) return false;
        v = ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
            ((uint32_t)b[2] << 8) | (uint32_t)b[3];
        return true;
    }

    bool u64(uint64_t off, uint64_t& v) {
        uint32_t hi = 0, lo = 0;
        if (!u32(off, hi) || !u32(off + 4, lo)) return false;
        v = ((uint64_t)hi << 32) | lo;
        return true;
    }

    bool boxAt(uint64_t off, uint64_t limit, Box& b) const {
        if (off + 8 > limit) return false;
        uint8_t hdr[16];
        size_t want = (limit - off >= 16) ? 16 : (size_t)(limit - off);
        if (!const_cast<Reader*>(this)->readAt(off, hdr, want) || want < 8) return false;
        uint64_t sz = ((uint64_t)hdr[0] << 24) | ((uint64_t)hdr[1] << 16) |
                      ((uint64_t)hdr[2] << 8) | hdr[3];
        uint32_t h = 8;
        if (sz == 1) {
            if (want < 16) return false;
            sz = 0;
            for (int i = 0; i < 8; i++) sz = (sz << 8) | hdr[8 + i];
            h = 16;
        } else if (sz == 0) {
            sz = limit - off;
        }
        if (sz < h || sz > limit - off) return false;
        b.off = off;
        b.size = sz;
        b.header = h;
        std::memcpy(b.type, hdr + 4, 4);
        b.type[4] = 0;
        return true;
    }

    std::vector<Box> children(uint64_t start, uint64_t end) {
        std::vector<Box> out;
        uint64_t p = start;
        int guard = 0;
        while (p + 8 <= end && guard++ < 100000) {
            Box b;
            if (!boxAt(p, end, b)) break;
            out.push_back(b);
            p += b.size;
        }
        return out;
    }

    bool readBoxPayload(const Box& b, size_t maxBytes, std::vector<uint8_t>& out) {
        if (b.size < b.header) return false;
        size_t n = (size_t)std::min<uint64_t>(b.size - b.header, maxBytes);
        out.resize(n);
        return readAt(b.off + b.header, out.data(), n);
    }
};

std::string utf16beToUtf8(const uint8_t* p, size_t n) {
    std::string out;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t u = ((uint32_t)p[i] << 8) | p[i + 1];
        if (u == 0) break;
        if (u >= 0xD800 && u < 0xDC00 && i + 3 < n) {
            uint32_t lo = ((uint32_t)p[i + 2] << 8) | p[i + 3];
            if (lo >= 0xDC00 && lo < 0xE000) {
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        if (u < 0x80) out += (char)u;
        else if (u < 0x800) {
            out += (char)(0xC0 | (u >> 6));
            out += (char)(0x80 | (u & 0x3F));
        } else if (u < 0x10000) {
            out += (char)(0xE0 | (u >> 12));
            out += (char)(0x80 | ((u >> 6) & 0x3F));
            out += (char)(0x80 | (u & 0x3F));
        } else {
            out += (char)(0xF0 | (u >> 18));
            out += (char)(0x80 | ((u >> 12) & 0x3F));
            out += (char)(0x80 | ((u >> 6) & 0x3F));
            out += (char)(0x80 | (u & 0x3F));
        }
    }
    return out;
}

std::string decodeTextPayload(const uint8_t* p, size_t n, uint32_t dataType) {
    if (n == 0) return {};
    if (dataType == 2) return utf16beToUtf8(p, n);
    // 1 = UTF-8, 0 = binary/implicit UTF-8 in practice for textual atoms.
    size_t len = n;
    while (len > 0 && p[len - 1] == 0) len--;
    return std::string((const char*)p, len);
}

int parseYearText(const std::string& s) {
    for (size_t i = 0; i + 4 <= s.size(); i++) {
        if (s[i] < '0' || s[i] > '9') continue;
        bool four = true;
        for (size_t k = 0; k < 4; k++)
            if (s[i + k] < '0' || s[i + k] > '9') { four = false; break; }
        if (!four) continue;
        int y = (s[i] - '0') * 1000 + (s[i + 1] - '0') * 100 +
                (s[i + 2] - '0') * 10 + (s[i + 3] - '0');
        return (y >= 1000 && y <= 2999) ? y : 0;
    }
    return 0;
}

std::string trimmedText(std::vector<uint8_t>& payload, size_t skip) {
    if (payload.size() <= skip) return {};
    const char* p = (const char*)payload.data() + skip;
    return decodeTextPayload((const uint8_t*)p, payload.size() - skip, 1);
}

std::string upperAscii(std::string s) {
    for (char& ch : s)
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    return s;
}

void parseIlst(Reader& r, const Box& ilst, Mp4TagInfo& tags) {
    for (const Box& item : r.children(ilst.off + ilst.header, ilst.off + ilst.size)) {
        const bool freeform = std::memcmp(item.type, "----", 4) == 0;
        std::string freeformName;
        // Each item holds one or more `data` boxes (and `mean`/`name` for
        // freeform ---- atoms). Parse each child in order.
        uint64_t p = item.off + item.header;
        uint64_t e = item.off + item.size;
        while (p + 8 <= e) {
            Box child;
            if (!r.boxAt(p, e, child)) break;
            p += child.size;
            if (freeform &&
                (std::memcmp(child.type, "mean", 4) == 0 ||
                 std::memcmp(child.type, "name", 4) == 0)) {
                std::vector<uint8_t> payload;
                if (!r.readBoxPayload(child, 4096, payload)) continue;
                std::string text = trimmedText(payload, payload.size() >= 4 ? 4 : 0);
                if (std::memcmp(child.type, "name", 4) == 0)
                    freeformName = upperAscii(text);
                continue;
            }
            if (std::memcmp(child.type, "data", 4) != 0) continue;
            if (child.size < child.header + 8) continue;
            uint64_t body = child.off + child.header;
            uint32_t dataType = 0, locale = 0;
            r.u32(body, dataType);
            r.u32(body + 4, locale);
            uint64_t dataOff = body + 8;
            uint64_t dataLen = child.size - child.header - 8;
            if (dataType == 1 && dataLen > 8 * 1024 * 1024) continue;
            std::vector<uint8_t> payload((size_t)std::min<uint64_t>(dataLen, 1024 * 1024));
            if (!r.readAt(dataOff, payload.data(), payload.size())) continue;
            size_t len = payload.size();
            const uint8_t* data = payload.data();
            if (freeform) {
                const std::string text = decodeTextPayload(data, len,
                                                           dataType == 2 ? 2 : 1);
                if (freeformName == "INVOLVEDPEOPLE") {
                    if (!text.empty()) {
                        if (!tags.involvedPeople.empty()) tags.involvedPeople += " - ";
                        tags.involvedPeople += text;
                    }
                } else if (freeformName == "PRODUCER") {
                    if (!text.empty()) tags.producers.push_back(text);
                } else if (freeformName == "ISRC") {
                    tags.isrc = text;
                } else if (freeformName == "LABEL") {
                    if (tags.label.empty()) tags.label = text;
                } else if (freeformName == "ORGANIZATION") {
                    tags.organization = text;
                }
                continue;
            }
            if (dataType == 0) {
                // Binary atoms: trkn/disk/gnre. Text atoms with type 0 are
                // accepted as UTF-8 too.
                if (std::memcmp(item.type, "trkn", 4) == 0 && len >= 4) {
                    tags.trackNumber = ((int)data[2] << 8) | data[3];
                } else if (std::memcmp(item.type, "disk", 4) == 0 && len >= 4) {
                    tags.discNumber = ((int)data[2] << 8) | data[3];
                } else if (std::memcmp(item.type, "gnre", 4) == 0 && len >= 2) {
                    // iTunes genre index; leave empty rather than guess names.
                } else if (std::memcmp(item.type, "\xA9""nam", 4) == 0) {
                    tags.title = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "\xA9""ART", 4) == 0) {
                    tags.artist = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "aART", 4) == 0) {
                    tags.albumArtist = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "\xA9""alb", 4) == 0) {
                    tags.album = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "\xA9""gen", 4) == 0) {
                    tags.genre = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "\xA9""day", 4) == 0) {
                    tags.year = parseYearText(decodeTextPayload(data, len, 1));
                } else if (std::memcmp(item.type, "\xA9""wrt", 4) == 0) {
                    tags.composer = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "cprt", 4) == 0) {
                    tags.copyright = decodeTextPayload(data, len, 1);
                } else if (std::memcmp(item.type, "desc", 4) == 0) {
                    if (tags.title.empty()) { /* description is not title */ }
                }
                continue;
            }
            const std::string text = decodeTextPayload(data, len, dataType);
            if (std::memcmp(item.type, "\xA9""nam", 4) == 0) tags.title = text;
            else if (std::memcmp(item.type, "\xA9""ART", 4) == 0) tags.artist = text;
            else if (std::memcmp(item.type, "aART", 4) == 0) tags.albumArtist = text;
            else if (std::memcmp(item.type, "\xA9""alb", 4) == 0) tags.album = text;
            else if (std::memcmp(item.type, "\xA9""gen", 4) == 0) tags.genre = text;
            else if (std::memcmp(item.type, "\xA9""day", 4) == 0) tags.year = parseYearText(text);
            else if (std::memcmp(item.type, "\xA9""wrt", 4) == 0) tags.composer = text;
            else if (std::memcmp(item.type, "cprt", 4) == 0) tags.copyright = text;
            else if (std::memcmp(item.type, "ssrc", 4) == 0) tags.isrc = text;
            else if (std::memcmp(item.type, "trkn", 4) == 0 && len >= 4) {
                tags.trackNumber = ((int)data[2] << 8) | data[3];
            } else if (std::memcmp(item.type, "disk", 4) == 0 && len >= 4) {
                tags.discNumber = ((int)data[2] << 8) | data[3];
            }
        }
    }
}

void parseMetaChildren(Reader& r, uint64_t start, uint64_t end, Mp4TagInfo& tags, bool fullBox) {
    uint64_t p = start + (fullBox ? 4 : 0);
    if (p > end) return;
    for (const Box& b : r.children(p, end)) {
        if (std::memcmp(b.type, "ilst", 4) == 0)
            parseIlst(r, b, tags);
        else if (std::memcmp(b.type, "hdlr", 4) == 0) {
            // skip
        }
    }
}

void parseUdta(Reader& r, const Box& udta, Mp4TagInfo& tags) {
    for (const Box& b : r.children(udta.off + udta.header, udta.off + udta.size)) {
        if (std::memcmp(b.type, "meta", 4) != 0) continue;
        // iTunes meta is a FullBox (4 bytes version/flags) followed by child
        // boxes, but some writers omit the FullBox. Detect by checking for a
        // plausible child at +4 against +0.
        Box probe;
        bool at4 = r.boxAt(b.off + b.header + 4, b.off + b.size, probe);
        bool at0 = r.boxAt(b.off + b.header, b.off + b.size, probe);
        if (at4 && (!at0 || std::memcmp(probe.type, "hdlr", 4) == 0 ||
                    std::memcmp(probe.type, "ilst", 4) == 0 || true)) {
            parseMetaChildren(r, b.off + b.header, b.off + b.size, tags, true);
        } else if (at0) {
            parseMetaChildren(r, b.off + b.header, b.off + b.size, tags, false);
        }
    }
}

void parseStreamInfo(const uint8_t si[34], Mp4FlacInfo& info) {
    auto be16 = [](const uint8_t* p) -> uint32_t {
        return ((uint32_t)p[0] << 8) | p[1];
    };
    uint32_t minB = be16(si);
    uint32_t maxB = be16(si + 2);
    uint64_t packed = 0;
    for (int i = 0; i < 8; i++) packed = (packed << 8) | si[10 + i];
    uint32_t sr = (uint32_t)((packed >> 44) & 0xFFFFF);
    uint32_t ch = (uint32_t)(((packed >> 41) & 7) + 1);
    uint32_t bps = (uint32_t)(((packed >> 36) & 31) + 1);
    uint64_t total = packed & ((1ULL << 36) - 1);
    info.minBlockSize = minB;
    info.maxBlockSize = maxB;
    info.sampleRate = (int)sr;
    info.channels = (int)ch;
    info.bitsPerSample = (int)bps;
    info.totalSamples = total;
    std::memcpy(info.streamInfo, si, 34);
    info.valid = sr > 0 && ch > 0 && bps > 0;
    if (info.valid && total > 0)
        info.durationMs = (int64_t)(total * 1000 / sr);
}

void parseDfLa(Reader& r, const Box& dfla, Mp4FlacInfo& info) {
    std::vector<uint8_t> p;
    if (!r.readBoxPayload(dfla, 4096, p)) return;
    // dfLa is a FullBox: 4 bytes version/flags, then FLAC metadata blocks.
    size_t pos = 4;
    if (p.size() >= 8) {
        // Some muxers omit the FullBox header; detect a valid metadata block
        // header (last flag/type 0 + length 34) at offset 0.
        bool hdrAt0 = (p[0] & 0x7F) == 0 &&
                      (((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]) == 34 &&
                      p.size() >= 38;
        bool hdrAt4 = p.size() >= 42 && (p[4] & 0x7F) == 0 &&
                      (((uint32_t)p[5] << 16) | ((uint32_t)p[6] << 8) | p[7]) == 34;
        if (hdrAt0 && !hdrAt4) pos = 0;
    }
    while (pos + 4 <= p.size()) {
        uint8_t h = p[pos];
        uint32_t type = h & 0x7F;
        uint32_t len = ((uint32_t)p[pos + 1] << 16) |
                       ((uint32_t)p[pos + 2] << 8) | p[pos + 3];
        pos += 4;
        if (pos + len > p.size()) break;
        if (type == 0 && len == 34) {
            parseStreamInfo(p.data() + pos, info);
            return;
        }
        pos += len;
        if (h & 0x80) break;
    }
}

struct Trex {
    uint32_t defaultDuration = 0;
    uint32_t defaultSize = 0;
    uint32_t defaultFlags = 0;
};

struct TrackInfo {
    uint32_t id = 0;
    uint32_t timescale = 0;
    uint64_t duration = 0;
    bool isAudio = false;
    bool hasFlac = false;
    Mp4FlacInfo flac;
    // Non-fragmented sample tables.
    std::vector<uint32_t> sampleSizes;
    std::vector<uint32_t> sampleDurations;
    std::vector<uint64_t> chunkOffsets;
    struct Stsc { uint32_t firstChunk, samplesPerChunk, descIndex; };
    std::vector<Stsc> stsc;
};

void parseStbl(Reader& r, const Box& stbl, TrackInfo& tr, Mp4FlacInfo& tagsSink) {
    for (const Box& b : r.children(stbl.off + stbl.header, stbl.off + stbl.size)) {
        if (std::memcmp(b.type, "stsd", 4) == 0) {
            std::vector<uint8_t> p;
            if (!r.readBoxPayload(b, 64 * 1024, p) || p.size() < 8) continue;
            uint32_t entries = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) |
                               ((uint32_t)p[6] << 8) | p[7];
            size_t pos = 8;
            for (uint32_t i = 0; i < entries && pos + 8 <= p.size(); i++) {
                uint32_t esz = ((uint32_t)p[pos] << 24) | ((uint32_t)p[pos + 1] << 16) |
                               ((uint32_t)p[pos + 2] << 8) | p[pos + 3];
                if (esz < 8 || pos + esz > p.size()) break;
                char etype[5] = {0};
                std::memcpy(etype, p.data() + pos + 4, 4);
                if (std::memcmp(etype, "fLaC", 4) == 0) {
                    tr.hasFlac = true;
                    // AudioSampleEntry fields occupy 28 bytes after the box
                    // header; children (dfLa) follow.
                    size_t child = pos + 8 + 28;
                    while (child + 8 <= pos + esz) {
                        uint32_t csz = ((uint32_t)p[child] << 24) |
                                       ((uint32_t)p[child + 1] << 16) |
                                       ((uint32_t)p[child + 2] << 8) | p[child + 3];
                        if (csz < 8 || child + csz > pos + esz) break;
                        if (std::memcmp(p.data() + child + 4, "dfLa", 4) == 0) {
                            Box fake;
                            fake.off = b.off + b.header + child;
                            fake.header = 8;
                            fake.size = csz;
                            parseDfLa(r, fake, tr.flac);
                        }
                        child += csz;
                    }
                }
                pos += esz;
            }
        } else if (std::memcmp(b.type, "stts", 4) == 0) {
            std::vector<uint8_t> p;
            if (!r.readBoxPayload(b, 4 * 1024 * 1024, p) || p.size() < 8) continue;
            uint32_t n = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) |
                         ((uint32_t)p[6] << 8) | p[7];
            size_t pos = 8;
            for (uint32_t i = 0; i < n && pos + 8 <= p.size(); i++, pos += 8) {
                uint32_t cnt = ((uint32_t)p[pos] << 24) | ((uint32_t)p[pos + 1] << 16) |
                               ((uint32_t)p[pos + 2] << 8) | p[pos + 3];
                uint32_t delta = ((uint32_t)p[pos + 4] << 24) | ((uint32_t)p[pos + 5] << 16) |
                                 ((uint32_t)p[pos + 6] << 8) | p[pos + 7];
                if (cnt > 10 * 1000 * 1000) break;
                for (uint32_t k = 0; k < cnt; k++) tr.sampleDurations.push_back(delta);
            }
        } else if (std::memcmp(b.type, "stsz", 4) == 0) {
            std::vector<uint8_t> p;
            if (!r.readBoxPayload(b, 16 * 1024 * 1024, p) || p.size() < 12) continue;
            uint32_t fixed = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) |
                             ((uint32_t)p[6] << 8) | p[7];
            uint32_t count = ((uint32_t)p[8] << 24) | ((uint32_t)p[9] << 16) |
                             ((uint32_t)p[10] << 8) | p[11];
            if (count > 10 * 1000 * 1000) continue;
            if (fixed) tr.sampleSizes.assign(count, fixed);
            else {
                size_t pos = 12;
                for (uint32_t i = 0; i < count && pos + 4 <= p.size(); i++, pos += 4) {
                    tr.sampleSizes.push_back(((uint32_t)p[pos] << 24) |
                                             ((uint32_t)p[pos + 1] << 16) |
                                             ((uint32_t)p[pos + 2] << 8) | p[pos + 3]);
                }
            }
        } else if (std::memcmp(b.type, "stsc", 4) == 0) {
            std::vector<uint8_t> p;
            if (!r.readBoxPayload(b, 2 * 1024 * 1024, p) || p.size() < 8) continue;
            uint32_t n = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) |
                         ((uint32_t)p[6] << 8) | p[7];
            size_t pos = 8;
            for (uint32_t i = 0; i < n && pos + 12 <= p.size(); i++, pos += 12) {
                TrackInfo::Stsc e;
                e.firstChunk = ((uint32_t)p[pos] << 24) | ((uint32_t)p[pos + 1] << 16) |
                               ((uint32_t)p[pos + 2] << 8) | p[pos + 3];
                e.samplesPerChunk = ((uint32_t)p[pos + 4] << 24) | ((uint32_t)p[pos + 5] << 16) |
                                    ((uint32_t)p[pos + 6] << 8) | p[pos + 7];
                e.descIndex = ((uint32_t)p[pos + 8] << 24) | ((uint32_t)p[pos + 9] << 16) |
                              ((uint32_t)p[pos + 10] << 8) | p[pos + 11];
                tr.stsc.push_back(e);
            }
        } else if (std::memcmp(b.type, "stco", 4) == 0 ||
                   std::memcmp(b.type, "co64", 4) == 0) {
            std::vector<uint8_t> p;
            if (!r.readBoxPayload(b, 16 * 1024 * 1024, p) || p.size() < 8) continue;
            uint32_t n = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) |
                         ((uint32_t)p[6] << 8) | p[7];
            bool wide = std::memcmp(b.type, "co64", 4) == 0;
            size_t pos = 8;
            for (uint32_t i = 0; i < n && pos + (wide ? 8u : 4u) <= p.size(); i++) {
                uint64_t off = 0;
                if (wide) {
                    for (int k = 0; k < 8; k++) off = (off << 8) | p[pos + k];
                    pos += 8;
                } else {
                    off = ((uint32_t)p[pos] << 24) | ((uint32_t)p[pos + 1] << 16) |
                          ((uint32_t)p[pos + 2] << 8) | p[pos + 3];
                    pos += 4;
                }
                tr.chunkOffsets.push_back(off);
            }
        }
    }
    (void)tagsSink;
}

void parseTrak(Reader& r, const Box& trak, TrackInfo& tr, Mp4TagInfo& tags) {
    uint64_t p = trak.off + trak.header;
    uint64_t end = trak.off + trak.size;
    for (const Box& b : r.children(p, end)) {
        if (std::memcmp(b.type, "tkhd", 4) == 0) {
            std::vector<uint8_t> d;
            if (!r.readBoxPayload(b, 128, d) || d.size() < 4) continue;
            int version = d[0];
            size_t off = 4 + (version == 1 ? 16 : 8);
            if (off + 4 <= d.size())
                tr.id = ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
                        ((uint32_t)d[off + 2] << 8) | d[off + 3];
        } else if (std::memcmp(b.type, "mdia", 4) == 0) {
            for (const Box& m : r.children(b.off + b.header, b.off + b.size)) {
                if (std::memcmp(m.type, "mdhd", 4) == 0) {
                    std::vector<uint8_t> d;
                    if (!r.readBoxPayload(m, 64, d) || d.size() < 4) continue;
                    int version = d[0];
                    size_t off = 4 + (version == 1 ? 16 : 8);
                    if (off + 8 <= d.size()) {
                        tr.timescale = ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
                                       ((uint32_t)d[off + 2] << 8) | d[off + 3];
                        if (version == 1) {
                            tr.duration = 0;
                            for (int k = 0; k < 8; k++) tr.duration = (tr.duration << 8) | d[off + 4 + k];
                        } else {
                            tr.duration = ((uint32_t)d[off + 4] << 24) | ((uint32_t)d[off + 5] << 16) |
                                          ((uint32_t)d[off + 6] << 8) | d[off + 7];
                        }
                    }
                } else if (std::memcmp(m.type, "hdlr", 4) == 0) {
                    std::vector<uint8_t> d;
                    if (!r.readBoxPayload(m, 32, d) || d.size() < 12) continue;
                    if (std::memcmp(d.data() + 8, "soun", 4) == 0) tr.isAudio = true;
                } else if (std::memcmp(m.type, "minf", 4) == 0) {
                    for (const Box& mi : r.children(m.off + m.header, m.off + m.size)) {
                        if (std::memcmp(mi.type, "stbl", 4) == 0) {
                            Mp4FlacInfo dummy;
                            parseStbl(r, mi, tr, dummy);
                        }
                    }
                }
            }
        }
    }
    if (tr.isAudio && tr.hasFlac) tags = tr.flac.tags;
}

void buildPlainSamples(TrackInfo& tr) {
    if (!tr.sampleSizes.empty() && !tr.chunkOffsets.empty() && !tr.stsc.empty()) {
        size_t sampleIndex = 0;
        uint64_t running = 0;
        for (size_t ci = 0; ci < tr.chunkOffsets.size() && sampleIndex < tr.sampleSizes.size(); ci++) {
            uint32_t chunkNo = (uint32_t)ci + 1;
            // Find the stsc entry active for this chunk.
            const TrackInfo::Stsc* active = nullptr;
            for (const auto& e : tr.stsc) {
                if (e.firstChunk <= chunkNo) active = &e;
                else break;
            }
            uint32_t per = active ? active->samplesPerChunk : 1;
            uint64_t off = tr.chunkOffsets[ci];
            for (uint32_t k = 0; k < per && sampleIndex < tr.sampleSizes.size(); k++, sampleIndex++) {
                Mp4Sample s;
                s.offset = off;
                s.size = tr.sampleSizes[sampleIndex];
                if (sampleIndex < tr.sampleDurations.size())
                    s.duration = tr.sampleDurations[sampleIndex];
                tr.flac.samples.push_back(s);
                off += s.size;
                running += s.size;
            }
        }
        (void)running;
    }
    if (tr.flac.totalSamples == 0 && !tr.flac.samples.empty()) {
        uint64_t total = 0;
        for (const auto& s : tr.flac.samples) total += s.duration;
        if (total > 0) {
            tr.flac.totalSamples = total;
            if (tr.flac.sampleRate > 0)
                tr.flac.durationMs = (int64_t)(total * 1000 / tr.flac.sampleRate);
        }
    }
}

bool parseMoof(Reader& r, const Box& moof, TrackInfo& audio, const std::map<uint32_t, Trex>& trex) {
    bool added = false;
    for (const Box& b : r.children(moof.off + moof.header, moof.off + moof.size)) {
        if (std::memcmp(b.type, "traf", 4) != 0) continue;
        uint32_t trackId = 0;
        uint32_t defaultDuration = 0, defaultSize = 0, defaultFlags = 0;
        uint64_t base = moof.off;
        bool isAudio = false;
        uint64_t dataCursor = base;
        for (const Box& t : r.children(b.off + b.header, b.off + b.size)) {
            if (std::memcmp(t.type, "tfhd", 4) == 0) {
                std::vector<uint8_t> d;
                if (!r.readBoxPayload(t, 64, d) || d.size() < 8) continue;
                uint32_t flags = ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
                size_t p = 4;
                trackId = ((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                          ((uint32_t)d[p + 2] << 8) | d[p + 3];
                p += 4;
                isAudio = (trackId == audio.id) || audio.id == 0;
                auto read32 = [&](uint32_t& v) -> bool {
                    if (p + 4 > d.size()) return false;
                    v = ((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                        ((uint32_t)d[p + 2] << 8) | d[p + 3];
                    p += 4;
                    return true;
                };
                if (flags & 0x000001) {
                    if (p + 8 > d.size()) continue;
                    base = 0;
                    for (int k = 0; k < 8; k++) base = (base << 8) | d[p + k];
                    p += 8;
                } else if (flags & 0x020000) {
                    base = moof.off;
                } else {
                    base = moof.off;
                }
                if (flags & 0x000002) { uint32_t v; read32(v); }
                auto it = trex.find(trackId);
                if (it != trex.end()) {
                    defaultDuration = it->second.defaultDuration;
                    defaultSize = it->second.defaultSize;
                    defaultFlags = it->second.defaultFlags;
                }
                if (flags & 0x000008) read32(defaultDuration);
                if (flags & 0x000010) read32(defaultSize);
                if (flags & 0x000020) read32(defaultFlags);
                dataCursor = base;
            } else if (std::memcmp(t.type, "trun", 4) == 0) {
                if (!isAudio) continue;
                std::vector<uint8_t> d;
                if (!r.readBoxPayload(t, 16 * 1024 * 1024, d) || d.size() < 8) continue;
                uint32_t flags = ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
                size_t p = 4;
                uint32_t count = ((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                                 ((uint32_t)d[p + 2] << 8) | d[p + 3];
                p += 4;
                int32_t dataOffset = 0;
                if (flags & 0x000001) {
                    if (p + 4 > d.size()) break;
                    dataOffset = (int32_t)(((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                                           ((uint32_t)d[p + 2] << 8) | d[p + 3]);
                    p += 4;
                }
                uint32_t firstFlags = 0;
                if (flags & 0x000004) {
                    if (p + 4 > d.size()) break;
                    firstFlags = ((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                                 ((uint32_t)d[p + 2] << 8) | d[p + 3];
                    p += 4;
                }
                (void)firstFlags;
                uint64_t off = base + (uint64_t)(int64_t)dataOffset;
                if (!(flags & 0x000001))
                    off = dataCursor;
                if (count > 10 * 1000 * 1000) break;
                for (uint32_t i = 0; i < count; i++) {
                    uint32_t dur = defaultDuration;
                    uint32_t sz = defaultSize;
                    if (flags & 0x000100) {
                        if (p + 4 > d.size()) break;
                        dur = ((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                              ((uint32_t)d[p + 2] << 8) | d[p + 3];
                        p += 4;
                    }
                    if (flags & 0x000200) {
                        if (p + 4 > d.size()) break;
                        sz = ((uint32_t)d[p] << 24) | ((uint32_t)d[p + 1] << 16) |
                             ((uint32_t)d[p + 2] << 8) | d[p + 3];
                        p += 4;
                    }
                    if (flags & 0x000400) {
                        if (p + 4 > d.size()) break;
                        p += 4;
                    }
                    if (flags & 0x000800) {
                        if (p + 4 > d.size()) break;
                        p += 4;
                    }
                    if (sz > 0 && off <= r.fileSize && sz <= r.fileSize - off) {
                        Mp4Sample s;
                        s.offset = off;
                        s.size = sz;
                        s.duration = dur;
                        audio.flac.samples.push_back(s);
                        added = true;
                    }
                    off += sz;
                    dataCursor = off;
                }
            }
        }
    }
    return added;
}

} // namespace

bool parseMp4FlacFile(const std::string& path, Mp4FlacInfo& out) {
    out = Mp4FlacInfo{};
    Reader r;
    if (!r.open(path)) return false;

    std::vector<Box> top;
    uint64_t p = 0;
    int guard = 0;
    while (p + 8 <= r.fileSize && guard++ < 100000) {
        Box b;
        if (!r.boxAt(p, r.fileSize, b)) break;
        top.push_back(b);
        p += b.size;
    }

    std::map<uint32_t, Trex> trex;
    std::vector<TrackInfo> tracks;
    uint64_t movieTimescale = 0, movieDuration = 0;
    Mp4TagInfo tags;

    for (const Box& b : top) {
        if (std::memcmp(b.type, "moov", 4) != 0) continue;
        for (const Box& m : r.children(b.off + b.header, b.off + b.size)) {
            if (std::memcmp(m.type, "mvhd", 4) == 0) {
                std::vector<uint8_t> d;
                if (!r.readBoxPayload(m, 128, d) || d.size() < 24) continue;
                int version = d[0];
                size_t off = 4 + (version == 1 ? 16 : 8);
                if (version == 1 && off + 12 <= d.size()) {
                    movieTimescale = ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
                                     ((uint32_t)d[off + 2] << 8) | d[off + 3];
                    movieDuration = 0;
                    for (int k = 0; k < 8; k++) movieDuration = (movieDuration << 8) | d[off + 8 + k];
                } else if (off + 8 <= d.size()) {
                    movieTimescale = ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
                                     ((uint32_t)d[off + 2] << 8) | d[off + 3];
                    movieDuration = ((uint32_t)d[off + 4] << 24) | ((uint32_t)d[off + 5] << 16) |
                                    ((uint32_t)d[off + 6] << 8) | d[off + 7];
                }
            } else if (std::memcmp(m.type, "trak", 4) == 0) {
                TrackInfo tr;
                Mp4TagInfo localTags;
                parseTrak(r, m, tr, localTags);
                if (tr.isAudio) {
                    if (!localTags.title.empty()) tags.title = localTags.title;
                    tracks.push_back(std::move(tr));
                }
            } else if (std::memcmp(m.type, "mvex", 4) == 0) {
                for (const Box& x : r.children(m.off + m.header, m.off + m.size)) {
                    if (std::memcmp(x.type, "trex", 4) != 0) continue;
                    std::vector<uint8_t> d;
                    if (!r.readBoxPayload(x, 64, d) || d.size() < 24) continue;
                    auto rd = [&](size_t off) -> uint32_t {
                        return ((uint32_t)d[off] << 24) | ((uint32_t)d[off + 1] << 16) |
                               ((uint32_t)d[off + 2] << 8) | d[off + 3];
                    };
                    uint32_t tid = rd(4);
                    Trex t;
                    t.defaultDuration = rd(12);
                    t.defaultSize = rd(16);
                    t.defaultFlags = rd(20);
                    trex[tid] = t;
                }
            } else if (std::memcmp(m.type, "udta", 4) == 0) {
                parseUdta(r, m, tags);
            }
        }
    }

    if (tracks.empty()) return false;
    // Prefer a FLAC audio track; otherwise the first audio track.
    size_t ai = 0;
    for (size_t i = 0; i < tracks.size(); i++) {
        if (tracks[i].hasFlac && tracks[i].flac.valid) { ai = i; break; }
    }
    TrackInfo& audio = tracks[ai];
    if (!audio.flac.valid) {
        // Still expose tags if there is no FLAC stream.
        out.tags = tags;
        return false;
    }

    buildPlainSamples(audio);

    for (const Box& b : top) {
        if (std::memcmp(b.type, "moof", 4) != 0) continue;
        parseMoof(r, b, audio, trex);
    }

    if (audio.flac.totalSamples == 0 && !audio.flac.samples.empty()) {
        uint64_t total = 0;
        for (const auto& s : audio.flac.samples) total += s.duration;
        if (total > 0) {
            audio.flac.totalSamples = total;
            if (audio.flac.sampleRate > 0)
                audio.flac.durationMs = (int64_t)(total * 1000 / audio.flac.sampleRate);
        }
    }
    if (audio.flac.durationMs == 0) {
        if (audio.timescale > 0 && audio.duration > 0)
            audio.flac.durationMs = (int64_t)(audio.duration * 1000 / audio.timescale);
        else if (movieTimescale > 0 && movieDuration > 0)
            audio.flac.durationMs = (int64_t)(movieDuration * 1000 / movieTimescale);
    }

    out = std::move(audio.flac);
    if (tags.title.empty()) tags = out.tags;
    out.tags = tags;
    // Track-level ilst tags can contain fields not set by the audio sample
    // description (which carries none); the moov udta parse above is the
    // authoritative source and is already in `tags`.
    out.valid = true;
    return true;
}
