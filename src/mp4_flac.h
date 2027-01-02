#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Minimal ISO-BMFF (MP4/M4A) demuxer for the FLAC-in-MP4 container written by
// Qobuz/Streamer. No external library: it reads just enough of the box tree
// (moov/trak/stsd/dfLa for STREAMINFO, mvex/trex + moof/traf/tfhd/tfdt/trun
// for fragmented sample tables, plus the iTunes ilst tags) to scan the file
// and to hand libFLAC a virtual native-FLAC stream.

struct Mp4Sample {
    uint64_t offset = 0;   // absolute byte offset in the file
    uint32_t size   = 0;   // bytes of the FLAC frame
    uint32_t duration = 0; // samples (blocksize) declared by the container
};

struct Mp4TagInfo {
    std::string title;
    std::string artist;
    std::string albumArtist;
    std::string album;
    std::string genre;
    std::string composer;
    std::string copyright;
    std::string isrc;
    // iTunes freeform (----) atoms used by Qobuz/Streamer releases.
    std::string involvedPeople;              // "Name, Role, Role - ..."
    std::vector<std::string> producers;      // PRODUCER (one value per data box)
    std::string label;                       // LABEL
    std::string organization;                // ORGANIZATION
    int trackNumber = 0;
    int discNumber  = 0;
    int year        = 0;
};

struct Mp4FlacInfo {
    bool valid = false;             // true when a FLAC stream description was found
    int  sampleRate = 0;
    int  channels = 0;
    int  bitsPerSample = 0;
    uint32_t minBlockSize = 0;
    uint32_t maxBlockSize = 0;
    uint64_t totalSamples = 0;
    int64_t durationMs = 0;
    uint8_t streamInfo[34]{};       // raw FLAC STREAMINFO payload
    std::vector<Mp4Sample> samples; // audio samples in decode order
    Mp4TagInfo tags;
};

// Parses `path` (a local .m4a/.mp4 file). Returns info.valid when a FLAC
// sample description (stsd entry `fLaC` with its `dfLa`/STREAMINFO) exists.
// The sample table is populated for both fragmented (moof/trun) and plain
// (stsz/stsc/stco) files; when it cannot be read the stream description and
// tags are still returned so the scanner can still index the track.
bool parseMp4FlacFile(const std::string& path, Mp4FlacInfo& out);
