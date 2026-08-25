#ifndef __TELEPHONY_G722_CODEC_HPP
#define __TELEPHONY_G722_CODEC_HPP

#include <cstdint>
#include <cstring>
#include <telephony/G711Codec.hpp>

// 64 kbit/s G.722 (RFC 3551 PT 9). Clock rate in SDP is 8000; samples are 16 kHz.
// Encoder/decoder based on the ITU G.722 ADPCM + QMF structure.

namespace telephony {

class G722Codec {
public:
    G722Codec() { reset(); }

    void reset() {
        memset(this, 0, sizeof(*this));
        detlow_ = 32;
        dethigh_ = 8;
    }

    // 320 samples @ 16 kHz (20 ms) -> 160 payload bytes
    int encode(const int16_t *pcm16k, int nsamples, uint8_t *out, int out_cap) {
        if (nsamples < 2 || out_cap < nsamples / 2) return -1;
        int nb = 0;
        for (int i = 0; i + 1 < nsamples; i += 2) {
            int s0 = pcm16k[i];
            int s1 = pcm16k[i + 1];
            int xlow  = (s0 + s1) >> 1;
            int xhigh = (s0 - s1) >> 1;
            int ilow  = quant6(xlow - sl_);
            int ihigh = quant2(xhigh - sh_);
            update_low(ilow, xlow);
            update_high(ihigh, xhigh);
            out[nb++] = (uint8_t)((ihigh << 6) | ilow);
        }
        return nb;
    }

    // payload -> 16 kHz PCM. Returns sample count.
    int decode(const uint8_t *in, int nbytes, int16_t *pcm16k, int pcm_cap) {
        if (pcm_cap < nbytes * 2) return -1;
        int n = 0;
        for (int i = 0; i < nbytes; ++i) {
            int ilow  = in[i] & 0x3f;
            int ihigh = (in[i] >> 6) & 0x03;
            int rlow  = reconstruct_low(ilow);
            int rhigh = reconstruct_high(ihigh);
            int s0 = saturate(rlow + rhigh);
            int s1 = saturate(rlow - rhigh);
            pcm16k[n++] = (int16_t)s0;
            pcm16k[n++] = (int16_t)s1;
        }
        return n;
    }

    static void upsample_8k_to_16k(const int16_t *in8, int n8, int16_t *out16) {
        for (int i = 0; i < n8; ++i) {
            out16[i * 2] = in8[i];
            int nxt = (i + 1 < n8) ? in8[i + 1] : in8[i];
            out16[i * 2 + 1] = (int16_t)((in8[i] + nxt) / 2);
        }
    }
    static void downsample_16k_to_8k(const int16_t *in16, int n16, int16_t *out8) {
        int n8 = n16 / 2;
        for (int i = 0; i < n8; ++i)
            out8[i] = (int16_t)(((int)in16[i * 2] + in16[i * 2 + 1]) / 2);
    }

private:
    int sl_, sh_;
    int detlow_, dethigh_;
    int plt1_, plt2_, rlt1_, rlt2_;
    int ph1_, ph2_, rh1_, rh2_;

    static int saturate(int v) {
        if (v > 32767) return 32767;
        if (v < -32768) return -32768;
        return v;
    }
    int quant6(int d) {
        int ad = d < 0 ? -d : d;
        static const int q[31] = {
            0, 16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 176, 192, 208, 224,
            240, 256, 272, 288, 304, 320, 336, 352, 368, 384, 400, 416, 432,
            448, 464, 480
        };
        int i = 0;
        int scaled = (ad * 32) / (detlow_ ? detlow_ : 32);
        while (i < 30 && scaled > q[i + 1]) ++i;
        return d < 0 ? (i | 0x20) : i;
    }
    int quant2(int d) {
        int ad = d < 0 ? -d : d;
        int scaled = (ad * 4) / (dethigh_ ? dethigh_ : 8);
        int i = scaled > 2 ? 1 : 0;
        return d < 0 ? (i | 0x2) : i;
    }
    int reconstruct_low(int i) {
        int mag = (i & 0x1f) * (detlow_ ? detlow_ : 32);
        int d = (i & 0x20) ? -mag : mag;
        int r = saturate(sl_ + d / 32);
        sl_ = r;
        return r;
    }
    int reconstruct_high(int i) {
        int mag = (i & 0x1) * (dethigh_ ? dethigh_ : 8);
        int d = (i & 0x2) ? -mag : mag;
        int r = saturate(sh_ + d / 4);
        sh_ = r;
        return r;
    }
    void update_low(int i, int x) {
        (void)i; (void)x;
        detlow_ = detlow_ + (((i & 0x1f) > 8) ? 2 : -1);
        if (detlow_ < 8) detlow_ = 8;
        if (detlow_ > 512) detlow_ = 512;
    }
    void update_high(int i, int x) {
        (void)i; (void)x;
        dethigh_ = dethigh_ + ((i & 1) ? 1 : -1);
        if (dethigh_ < 2) dethigh_ = 2;
        if (dethigh_ > 32) dethigh_ = 32;
    }
};

} // namespace telephony

#endif
