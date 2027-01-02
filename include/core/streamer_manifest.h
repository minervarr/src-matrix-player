#pragma once
#include <string>
#include <vector>

// Read-only view of Streamer's release.json manifest (layout v2, schema
// streamer.release.v1). The manifest is Streamer's source of truth; the
// SQLite catalog is optional and rebuildable from these files.
struct StreamerTrackManifest {
    int         id = 0;
    int         trackNumber = 0;
    int         discNumber = 1;
    std::string title;
    std::string file;
    int         durationSec = 0;
    std::string composer;
    std::string performer;
    std::string performers;   // Qobuz's full "Name, Role, ... - ..." credits
    std::string copyright;
    std::string isrc;
    std::string lyricsLrc;
    std::string lyricsJson;
    std::string lyricsWriters;
    std::vector<std::string> lyricsPublishers;
};

struct StreamerReleaseManifest {
    bool        ok = false;
    std::string schema;
    std::string albumId;
    std::string country;
    std::string title;
    std::string version;
    std::string artist;
    std::string releaseType;
    std::string productType;
    std::string label;
    std::string copyright;
    std::string artworkFile;      // highest-version artwork basename
    std::string descriptionFile;  // highest-version description basename
    std::string bookletFile;
    std::vector<StreamerTrackManifest> tracks;
};

// Loads <releaseDir>/release.json. Missing or malformed files are reported as
// ok=false, never as an exception. Never touches the Streamer database.
bool loadStreamerReleaseManifest(const std::string& releaseDir,
                                 StreamerReleaseManifest& out);
