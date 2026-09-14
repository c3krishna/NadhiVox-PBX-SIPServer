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

class WavPlay {
public:
    WavPlay() : fp_(NULL), chans_(1), rate_(8000), remain_(0) {}
    ~WavPlay() { close(); }
    WavPlay(const WavPlay &) : fp_(NULL), chans_(1), rate_(8000), remain_(0) {}
    WavPlay &operator=(const WavPlay &) {
        close();
        return *this;
    }

    bool open(const std::string &path) {
        close();
        path_ = path;
        fp_ = fopen(path.c_str(), "rb");
        if (!fp_) return false;
        uint8_t riff[12];
        if (fread(riff, 1, 12, fp_) != 12 || memcmp(riff, "RIFF", 4) != 0) {
            close(); return false;
        }
        chans_ = 1;
        rate_ = 8000;
        remain_ = 0;
        for (;;) {
            uint8_t ch[8];
            if (fread(ch, 1, 8, fp_) != 8) { close(); return false; }
            uint32_t sz = (uint32_t)ch[4] | ((uint32_t)ch[5] << 8) |
                          ((uint32_t)ch[6] << 16) | ((uint32_t)ch[7] << 24);
            if (memcmp(ch, "fmt ", 4) == 0) {
                uint8_t fmt[16];
                size_t n = sz < 16 ? sz : 16;
                if (fread(fmt, 1, n, fp_) != n) { close(); return false; }
                if (sz > n) fseek(fp_, (long)(sz - n), SEEK_CUR);
                chans_ = (int)(fmt[2] | (fmt[3] << 8));
                if (chans_ < 1) chans_ = 1;
                if (n >= 8) {
                    rate_ = (int)((uint32_t)fmt[4] | ((uint32_t)fmt[5] << 8) |
                                 ((uint32_t)fmt[6] << 16) | ((uint32_t)fmt[7] << 24));
                    if (rate_ <= 0) rate_ = 8000;
                }
            } else if (memcmp(ch, "data", 4) == 0) {
                remain_ = sz;
                return true;
            } else {
                fseek(fp_, (long)sz, SEEK_CUR);
            }
        }
    }

    int read_mono_s16(int16_t *out, int n) {
        if (!fp_ || n <= 0 || remain_ == 0) return 0;
        int got = 0;
        while (got < n && remain_ >= 2) {
            int16_t s = 0;
            if (fread(&s, 2, 1, fp_) != 1) break;
            remain_ -= 2;
            if (chans_ > 1) {
                int16_t r = 0;
                if (remain_ >= 2 && fread(&r, 2, 1, fp_) == 1) remain_ -= 2;
                s = (int16_t)(((int)s + (int)r) / 2);
            }
            out[got++] = s;
        }
        return got;
    }

    void rewind_data() {
        if (path_.empty()) { close(); return; }
        std::string p = path_;
        open(p);
    }

    void close() {
        if (fp_) { fclose(fp_); fp_ = NULL; }
        remain_ = 0;
    }

    bool eof() const { return !fp_ || remain_ < 2; }
    bool is_open() const { return fp_ != NULL; }
    int rate() const { return rate_ > 0 ? rate_ : 8000; }

private:
    FILE *fp_;
    int chans_, rate_;
    uint32_t remain_;
    std::string path_;
};

} // namespace sipgw

#endif
