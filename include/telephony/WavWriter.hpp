#ifndef __SIPGW_WAV_WRITER_HPP
#define __SIPGW_WAV_WRITER_HPP

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace sipgw {

class WavWriter {
public:
    WavWriter() : fp_(NULL), data_bytes_(0), rate_(8000), chans_(2) {}
    ~WavWriter() { close(); }

    bool open(const std::string &path, int rate = 8000, int chans = 2) {
        close();
        path_ = path;
        rate_ = rate;
        chans_ = chans;
        fp_ = fopen(path.c_str(), "wb");
        if (!fp_) return false;
        uint8_t hdr[44];
        memset(hdr, 0, sizeof(hdr));
        memcpy(hdr, "RIFF", 4);
        memcpy(hdr + 8, "WAVE", 4);
        memcpy(hdr + 12, "fmt ", 4);
        put32(hdr + 16, 16);
        put16(hdr + 20, 1);
        put16(hdr + 22, (uint16_t)chans_);
        put32(hdr + 24, (uint32_t)rate_);
        put32(hdr + 28, (uint32_t)(rate_ * chans_ * 2));
        put16(hdr + 32, (uint16_t)(chans_ * 2));
        put16(hdr + 34, 16);
        memcpy(hdr + 36, "data", 4);
        fwrite(hdr, 1, 44, fp_);
        data_bytes_ = 0;
        return true;
    }

    void write_stereo_s16(const int16_t *left, const int16_t *right, int n) {
        if (!fp_ || n <= 0) return;
        std::vector<int16_t> interleaved((size_t)n * 2);
        for (int i = 0; i < n; ++i) {
            interleaved[i * 2] = left ? left[i] : 0;
            interleaved[i * 2 + 1] = right ? right[i] : 0;
        }
        fwrite(&interleaved[0], 2, (size_t)n * 2, fp_);
        data_bytes_ += (uint32_t)n * 2 * 2;
    }

    void write_mono_s16(const int16_t *pcm, int n) {
        if (!fp_ || n <= 0) return;
        if (chans_ == 1) {
            fwrite(pcm, 2, (size_t)n, fp_);
            data_bytes_ += (uint32_t)n * 2;
            return;
        }
        write_stereo_s16(pcm, pcm, n);
    }

    uint32_t data_bytes() const { return data_bytes_; }
    int duration_sec() const {
        int bps = rate_ * chans_ * 2;
        return bps ? (int)(data_bytes_ / (uint32_t)bps) : 0;
    }
    const std::string &path() const { return path_; }

    void close() {
        if (!fp_) return;
        uint32_t riff = 36 + data_bytes_;
        fseek(fp_, 4, SEEK_SET);
        write32(riff);
        fseek(fp_, 40, SEEK_SET);
        write32(data_bytes_);
        fclose(fp_);
        fp_ = NULL;
    }

private:
    static void put16(uint8_t *p, uint16_t v) { p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; }
    static void put32(uint8_t *p, uint32_t v) {
        p[0] = v & 0xff; p[1] = (v >> 8) & 0xff;
        p[2] = (v >> 16) & 0xff; p[3] = (v >> 24) & 0xff;
    }
    void write32(uint32_t v) {
        uint8_t b[4]; put32(b, v); fwrite(b, 1, 4, fp_);
    }
    FILE *fp_;
    uint32_t data_bytes_;
    int rate_, chans_;
    std::string path_;
};

} // namespace sipgw

#endif
