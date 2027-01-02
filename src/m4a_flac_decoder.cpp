#include "m4a_flac_decoder.h"

#include <algorithm>
#include <cstring>
#include <filesystem>

#include <FLAC/stream_decoder.h>

namespace fs = std::filesystem;

namespace {
inline FLAC__StreamDecoder* D(void* p) {
    return static_cast<FLAC__StreamDecoder*>(p);
}

FLAC__StreamDecoderReadStatus read_tr(const FLAC__StreamDecoder*, FLAC__byte buffer[],
                                      size_t* bytes, void* cd) {
    switch (static_cast<M4aFlacDecoder*>(cd)->onRead(buffer, bytes)) {
        case 0: return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
        case 1: return FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM;
        default: return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
    }
}
FLAC__StreamDecoderSeekStatus seek_tr(const FLAC__StreamDecoder*, FLAC__uint64 off, void* cd) {
    switch (static_cast<M4aFlacDecoder*>(cd)->onSeek(off)) {
        case 0: return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
        case 2: return FLAC__STREAM_DECODER_SEEK_STATUS_UNSUPPORTED;
        default: return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
    }
}
FLAC__StreamDecoderTellStatus tell_tr(const FLAC__StreamDecoder*, FLAC__uint64* off, void* cd) {
    switch (static_cast<M4aFlacDecoder*>(cd)->onTell(off)) {
        case 0: return FLAC__STREAM_DECODER_TELL_STATUS_OK;
        case 2: return FLAC__STREAM_DECODER_TELL_STATUS_UNSUPPORTED;
        default: return FLAC__STREAM_DECODER_TELL_STATUS_ERROR;
    }
}
FLAC__StreamDecoderLengthStatus length_tr(const FLAC__StreamDecoder*, FLAC__uint64* len, void* cd) {
    switch (static_cast<M4aFlacDecoder*>(cd)->onLength(len)) {
        case 0: return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
        case 2: return FLAC__STREAM_DECODER_LENGTH_STATUS_UNSUPPORTED;
        default: return FLAC__STREAM_DECODER_LENGTH_STATUS_ERROR;
    }
}
FLAC__bool eof_tr(const FLAC__StreamDecoder*, void* cd) {
    return static_cast<M4aFlacDecoder*>(cd)->onEof() ? 1 : 0;
}
FLAC__StreamDecoderWriteStatus write_tr(const FLAC__StreamDecoder*, const FLAC__Frame* frame,
                                        const FLAC__int32* const buffer[], void* cd) {
    static_cast<M4aFlacDecoder*>(cd)->appendFrame(
        frame->header.channels, frame->header.bits_per_sample,
        frame->header.blocksize, buffer);
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}
void meta_tr(const FLAC__StreamDecoder*, const FLAC__StreamMetadata* m, void* cd) {
    if (m->type == FLAC__METADATA_TYPE_STREAMINFO) {
        const auto& si = m->data.stream_info;
        static_cast<M4aFlacDecoder*>(cd)->setStreamInfo(
            (int)si.sample_rate, (int)si.channels, (int)si.bits_per_sample,
            (int64_t)si.total_samples);
    }
}
void error_tr(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void*) {}
} // namespace

M4aFlacDecoder::M4aFlacDecoder() = default;
M4aFlacDecoder::~M4aFlacDecoder() { close(); }

bool M4aFlacDecoder::open(int, int64_t, int64_t) { return false; }

bool M4aFlacDecoder::openPath(const std::string& path) {
    close();
    if (!parseMp4FlacFile(path, info_) || !info_.valid) return false;
    if (info_.samples.empty()) return false;

    file_.open(fs::u8path(path), std::ios::binary);
    if (!file_) { close(); return false; }

    // Virtual native FLAC stream: 4-byte marker + one last-metadata-block
    // STREAMINFO block (header 0x80 00 00 22 + 34 bytes), then every frame.
    prefix_.clear();
    prefix_.push_back('f'); prefix_.push_back('L'); prefix_.push_back('a'); prefix_.push_back('C');
    prefix_.push_back(0x80); prefix_.push_back(0x00); prefix_.push_back(0x00); prefix_.push_back(0x22);
    prefix_.insert(prefix_.end(), info_.streamInfo, info_.streamInfo + 34);

    sampleLogical_.clear();
    sampleLogical_.reserve(info_.samples.size());
    uint64_t logical = prefix_.size();
    for (const auto& s : info_.samples) {
        sampleLogical_.push_back(logical);
        logical += s.size;
    }
    totalLength_ = logical;
    pos_ = 0;

    dec_ = FLAC__stream_decoder_new();
    if (!dec_) { close(); return false; }
    FLAC__stream_decoder_set_md5_checking(D(dec_), false);
    if (FLAC__stream_decoder_init_stream(D(dec_), read_tr, seek_tr, tell_tr, length_tr,
            eof_tr, write_tr, meta_tr, error_tr, this) != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
        close();
        return false;
    }
    FLAC__stream_decoder_process_until_end_of_metadata(D(dec_));

    format_.sampleRate = info_.sampleRate;
    format_.channels = info_.channels;
    format_.bitDepth = info_.bitsPerSample;
    format_.subslotBytes = (info_.bitsPerSample <= 16) ? 2
                          : (info_.bitsPerSample <= 24 ? 3 : 4);
    format_.isFloat = false;
    format_.isDsd = false;
    totalSamples_ = (int64_t)info_.totalSamples;
    if (totalSamples_ <= 0) {
        int64_t ms = durationMs();
        if (ms > 0 && format_.sampleRate > 0)
            totalSamples_ = ms * format_.sampleRate / 1000;
    }
    return format_.valid();
}

size_t M4aFlacDecoder::sampleIndexAt(uint64_t logicalOff) const {
    auto it = std::upper_bound(sampleLogical_.begin(), sampleLogical_.end(), logicalOff);
    if (it == sampleLogical_.begin()) return 0;
    return (size_t)(it - sampleLogical_.begin() - 1);
}

bool M4aFlacDecoder::readLogical(uint64_t logicalOff, uint8_t* dst, size_t n) {
    size_t done = 0;
    if (logicalOff < prefix_.size()) {
        size_t take = (size_t)std::min<uint64_t>(n, prefix_.size() - logicalOff);
        std::memcpy(dst, prefix_.data() + logicalOff, take);
        done += take;
        logicalOff += take;
    }
    while (done < n) {
        if (logicalOff >= totalLength_) return false;
        size_t si = sampleIndexAt(logicalOff);
        if (si >= info_.samples.size()) return false;
        const Mp4Sample& s = info_.samples[si];
        uint64_t inSample = logicalOff - sampleLogical_[si];
        if (inSample >= s.size) return false;
        size_t take = (size_t)std::min<uint64_t>(n - done, s.size - inSample);
        uint64_t fileOff = s.offset + inSample;
        file_.clear();
        file_.seekg((std::streamoff)fileOff, std::ios::beg);
        if (!file_) return false;
        file_.read((char*)dst + done, (std::streamsize)take);
        if (file_.gcount() != (std::streamsize)take) return false;
        done += take;
        logicalOff += take;
    }
    return true;
}

int M4aFlacDecoder::onRead(uint8_t* buffer, size_t* bytes) {
    if (pos_ >= totalLength_) { *bytes = 0; return 1; }
    size_t want = (size_t)std::min<uint64_t>(*bytes, totalLength_ - pos_);
    if (!readLogical(pos_, buffer, want)) { *bytes = 0; return 2; }
    pos_ += want;
    *bytes = want;
    return 0;
}

int M4aFlacDecoder::onSeek(uint64_t off) {
    if (off > totalLength_) return 1;
    pos_ = off;
    return 0;
}
int M4aFlacDecoder::onTell(uint64_t* off) const { *off = pos_; return 0; }
int M4aFlacDecoder::onLength(uint64_t* len) const { *len = totalLength_; return 0; }
bool M4aFlacDecoder::onEof() const { return pos_ >= totalLength_; }

int M4aFlacDecoder::read(uint8_t* out, int maxLen) {
    if (pendingOff_ < pending_.size()) return servePending(out, maxLen);
    if (eos_) return -1;
    pending_.clear();
    pendingOff_ = 0;
    while (pending_.empty() && !eos_) {
        if (!FLAC__stream_decoder_process_single(D(dec_))) { eos_ = true; break; }
        if (FLAC__stream_decoder_get_state(D(dec_)) == FLAC__STREAM_DECODER_END_OF_STREAM)
            eos_ = true;
    }
    if (pending_.empty()) return eos_ ? -1 : 0;
    return servePending(out, maxLen);
}

int M4aFlacDecoder::servePending(uint8_t* out, int maxLen) {
    size_t remain = pending_.size() - pendingOff_;
    int n = (int)std::min<size_t>(remain, (size_t)maxLen);
    std::memcpy(out, pending_.data() + pendingOff_, n);
    pendingOff_ += n;
    if (pendingOff_ >= pending_.size()) { pending_.clear(); pendingOff_ = 0; }
    return n;
}

void M4aFlacDecoder::appendFrame(int channels, int bits, int blocksize,
                                 const int32_t* const buffer[]) {
    const int subslot = format_.subslotBytes > 0 ? format_.subslotBytes
                                                 : (bits <= 16 ? 2 : bits <= 24 ? 3 : 4);
    pending_.resize((size_t)blocksize * channels * subslot);
    size_t p = 0;
    for (int i = 0; i < blocksize; i++) {
        for (int ch = 0; ch < channels; ch++) {
            int32_t v = buffer[ch][i];
            for (int b = 0; b < subslot; b++) pending_[p++] = (uint8_t)((v >> (b * 8)) & 0xFF);
        }
    }
    pending_.resize(p);
    pendingOff_ = 0;
}

void M4aFlacDecoder::setStreamInfo(int rate, int channels, int bits, int64_t totalSamples) {
    if (rate > 0) format_.sampleRate = rate;
    if (channels > 0) format_.channels = channels;
    if (bits > 0) {
        format_.bitDepth = bits;
        format_.subslotBytes = (bits <= 16) ? 2 : (bits <= 24 ? 3 : 4);
    }
    if (totalSamples > 0) totalSamples_ = totalSamples;
}

int64_t M4aFlacDecoder::durationMs() const {
    if (totalSamples_ > 0 && format_.sampleRate > 0)
        return totalSamples_ * 1000 / format_.sampleRate;
    if (info_.durationMs > 0) return info_.durationMs;
    return -1;
}

bool M4aFlacDecoder::seekMs(int64_t positionMs) {
    if (!dec_ || format_.sampleRate <= 0) return false;
    if (positionMs < 0) positionMs = 0;
    uint64_t sample = (uint64_t)positionMs * format_.sampleRate / 1000;
    pending_.clear();
    pendingOff_ = 0;
    eos_ = false;
    if (!FLAC__stream_decoder_seek_absolute(D(dec_), sample)) {
        FLAC__stream_decoder_flush(D(dec_));
        return false;
    }
    return true;
}

void M4aFlacDecoder::close() {
    if (dec_) {
        FLAC__stream_decoder_finish(D(dec_));
        FLAC__stream_decoder_delete(D(dec_));
        dec_ = nullptr;
    }
    if (file_.is_open()) file_.close();
    info_ = Mp4FlacInfo{};
    prefix_.clear();
    sampleLogical_.clear();
    totalLength_ = 0;
    pos_ = 0;
    format_ = ae::AudioFormat{};
    totalSamples_ = 0;
    pending_.clear();
    pendingOff_ = 0;
    eos_ = false;
}
