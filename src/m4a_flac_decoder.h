#pragma once
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "core/decoder.hpp"
#include "mp4_flac.h"

// Decodes FLAC-in-MP4 (.m4a) by virtualising the fragmented MP4 sample table
// as a native FLAC stream: `fLaC` + one STREAMINFO metadata block + every
// mdat sample in order. libFLAC (already bundled with AudioEngine) then
// decodes exactly as it does for a .flac file; no external demuxer library.
class M4aFlacDecoder : public ae::Decoder {
public:
    M4aFlacDecoder();
    ~M4aFlacDecoder() override;

    // ae::Decoder::open takes only an fd; the MP4 demuxer wants the path for
    // its seekable stream, so Decoder::open calls openPath() instead.
    bool open(int fd, int64_t offset, int64_t length) override;
    bool openPath(const std::string& path);

    ae::AudioFormat format() const override { return format_; }
    int  read(uint8_t* out, int maxLen) override;
    int64_t durationMs() const override;
    bool seekMs(int64_t positionMs) override;
    void close() override;

    // libFLAC trampolines (plain C++ types; FLAC headers stay in the .cpp).
    int  onRead(uint8_t* buffer, size_t* bytes);
    int  onSeek(uint64_t off);
    int  onTell(uint64_t* off) const;
    int  onLength(uint64_t* len) const;
    bool onEof() const;
    void appendFrame(int channels, int bits, int blocksize, const int32_t* const buffer[]);
    void setStreamInfo(int rate, int channels, int bits, int64_t totalSamples);

private:
    int servePending(uint8_t* out, int maxLen);
    bool readLogical(uint64_t logicalOff, uint8_t* dst, size_t n);
    size_t sampleIndexAt(uint64_t logicalOff) const;

    void*    dec_ = nullptr;   // FLAC__StreamDecoder*
    Mp4FlacInfo info_;
    std::ifstream file_;
    std::vector<uint8_t> prefix_;
    std::vector<uint64_t> sampleLogical_;   // logical start of each sample data region
    uint64_t totalLength_ = 0;
    uint64_t pos_ = 0;

    ae::AudioFormat format_{};
    int64_t totalSamples_ = 0;
    std::vector<uint8_t> pending_;
    size_t pendingOff_ = 0;
    bool eos_ = false;
};
