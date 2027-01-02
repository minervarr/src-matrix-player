#include "core/streamer_manifest.h"

#include <filesystem>
#include <fstream>

#include "json.hpp"

namespace fs = std::filesystem;

namespace {

std::string strOr(const nlohmann::json& j, const char* key, const std::string& def = {}) {
    if (!j.is_object()) return def;
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return def;
    return it->get<std::string>();
}

int intOr(const nlohmann::json& j, const char* key, int def = 0) {
    if (!j.is_object()) return def;
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return def;
    return (int)it->get<double>();
}

std::string pickLatestAsset(const nlohmann::json& assets, const char* group) {
    if (!assets.is_object()) return {};
    auto it = assets.find(group);
    if (it == assets.end() || !it->is_array()) return {};
    std::string bestFile;
    int bestVersion = -1;
    for (const auto& e : *it) {
        if (!e.is_object()) continue;
        std::string file = strOr(e, "file");
        if (file.empty()) continue;
        int ver = intOr(e, "version", 0);
        if (ver >= bestVersion) {
            bestVersion = ver;
            bestFile = file;
        }
    }
    return bestFile;
}

} // namespace

bool loadStreamerReleaseManifest(const std::string& releaseDir,
                                 StreamerReleaseManifest& out) {
    out = StreamerReleaseManifest{};
    if (releaseDir.empty()) return false;
    fs::path path = fs::u8path(releaseDir) / "release.json";
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (text.empty() || text.size() > 64 * 1024 * 1024) return false;
    try {
        auto doc = nlohmann::json::parse(text);
        if (!doc.is_object()) return false;
        out.schema = strOr(doc, "schema");
        out.albumId = strOr(doc, "album_id");
        out.country = strOr(doc, "country");
        out.title = strOr(doc, "title");
        out.version = strOr(doc, "version");
        out.artist = strOr(doc, "artist");
        out.releaseType = strOr(doc, "release_type");
        out.productType = strOr(doc, "product_type");
        out.label = strOr(doc, "label");
        auto qb = doc.find("qobuz");
        if (qb != doc.end() && qb->is_object())
            out.copyright = strOr(*qb, "copyright");

        auto assetsIt = doc.find("assets");
        if (assetsIt != doc.end() && assetsIt->is_object()) {
            out.artworkFile = pickLatestAsset(*assetsIt, "artwork");
            out.descriptionFile = pickLatestAsset(*assetsIt, "description");
            out.bookletFile = pickLatestAsset(*assetsIt, "booklet");
        }

        auto tracksIt = doc.find("tracks");
        if (tracksIt != doc.end() && tracksIt->is_array()) {
            for (const auto& t : *tracksIt) {
                if (!t.is_object()) continue;
                StreamerTrackManifest tm;
                tm.id = intOr(t, "id", 0);
                tm.trackNumber = intOr(t, "track_number", 0);
                tm.discNumber = intOr(t, "media_number", 1);
                tm.title = strOr(t, "title");
                tm.file = strOr(t, "file");
                tm.durationSec = intOr(t, "duration", 0);
                tm.composer = strOr(t, "composer");
                tm.performer = strOr(t, "performer");
                tm.performers = strOr(t, "performers");
                tm.copyright = strOr(t, "copyright");
                tm.isrc = strOr(t, "isrc");
                auto tq = t.find("qobuz");
                if (tq != t.end() && tq->is_object()) {
                    if (tm.performers.empty()) tm.performers = strOr(*tq, "performers");
                    if (tm.copyright.empty()) tm.copyright = strOr(*tq, "copyright");
                    if (tm.isrc.empty()) tm.isrc = strOr(*tq, "isrc");
                }
                auto ly = t.find("lyrics");
                if (ly != t.end() && ly->is_object()) {
                    tm.lyricsLrc = strOr(*ly, "lrc");
                    tm.lyricsJson = strOr(*ly, "json");
                    tm.lyricsWriters = strOr(*ly, "writers");
                    auto pub = ly->find("publishers");
                    if (pub != ly->end() && pub->is_array()) {
                        for (const auto& p : *pub) {
                            if (!p.is_object()) continue;
                            const std::string c = strOr(p, "copyright");
                            if (!c.empty()) tm.lyricsPublishers.push_back(c);
                        }
                    }
                }
                out.tracks.push_back(std::move(tm));
            }
        }
        out.ok = true;
        return true;
    } catch (...) {
        out = StreamerReleaseManifest{};
        return false;
    }
}
