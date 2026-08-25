#ifndef __SIPGW_TRANSCODER_HPP
#define __SIPGW_TRANSCODER_HPP

#include <cstdint>
#include <cstring>
#include <vector>
#include <telephony/G711Codec.hpp>
#include <telephony/G722Codec.hpp>
#ifdef SIPGW_WITH_OPUS
#include <telephony/OpusTranscoder.hpp>
#endif

namespace sipgw {

enum AudioCodec { CODEC_PCMA = 8, CODEC_PCMU = 0, CODEC_G722 = 9, CODEC_OPUS = 111 };

class Transcoder {
public:
    Transcoder() : opus_(true)
#ifdef SIPGW_WITH_OPUS
        , opus_xc_(true)
#endif
    {}

    static int payload_to_pcm8k(uint8_t pt, const uint8_t *in, int in_len,
                                int16_t *pcm8k, int cap, G722Codec &g722) {
        if (pt == 8 || pt == CODEC_PCMA) {
            if (in_len > cap) in_len = cap;
            for (int i = 0; i < in_len; ++i)
                pcm8k[i] = telephony::G711Codec::alaw_to_linear(in[i]);
            return in_len;
        }
        if (pt == 0 || pt == CODEC_PCMU) {
            if (in_len > cap) in_len = cap;
            for (int i = 0; i < in_len; ++i)
                pcm8k[i] = telephony::G711Codec::ulaw_to_linear(in[i]);
            return in_len;
        }
        if (pt == 9 || pt == CODEC_G722) {
            int16_t pcm16[640];
            int ns = g722.decode(in, in_len, pcm16, 640);
            if (ns <= 0) return -1;
            int n8 = ns / 2;
            if (n8 > cap) n8 = cap;
            telephony::G722Codec::downsample_16k_to_8k(pcm16, n8 * 2, pcm8k);
            return n8;
        }
        return -1;
    }

    static int pcm8k_to_payload(uint8_t pt, const int16_t *pcm8k, int n8,
                                uint8_t *out, int cap, G722Codec &g722) {
        if (pt == 8 || pt == CODEC_PCMA) {
            if (n8 > cap) n8 = cap;
            for (int i = 0; i < n8; ++i)
                out[i] = telephony::G711Codec::linear_to_alaw(pcm8k[i]);
            return n8;
        }
        if (pt == 0 || pt == CODEC_PCMU) {
            if (n8 > cap) n8 = cap;
            for (int i = 0; i < n8; ++i)
                out[i] = telephony::G711Codec::linear_to_ulaw(pcm8k[i]);
            return n8;
        }
        if (pt == 9 || pt == CODEC_G722) {
            int16_t pcm16[640];
            telephony::G722Codec::upsample_8k_to_16k(pcm8k, n8, pcm16);
            return g722.encode(pcm16, n8 * 2, out, cap);
        }
        return -1;
    }

    int convert(uint8_t from_pt, const uint8_t *in, int in_len,
                uint8_t to_pt, uint8_t *out, int out_cap) {
        if (from_pt == to_pt) {
            if (in_len > out_cap) return -1;
            memcpy(out, in, (size_t)in_len);
            return in_len;
        }
#ifdef SIPGW_WITH_OPUS
        if (from_pt == CODEC_OPUS && (to_pt == 8 || to_pt == 0)) {
            return opus_xc_.opus_to_g711(in, (size_t)in_len, out);
        }
        if ((from_pt == 8 || from_pt == 0) && to_pt == CODEC_OPUS) {
            return opus_xc_.g711_to_opus(in, (size_t)in_len, out, (size_t)out_cap);
        }
        if (from_pt == CODEC_OPUS && to_pt == 9) {
            uint8_t g711[160];
            if (opus_xc_.opus_to_g711(in, (size_t)in_len, g711) != 160) return -1;
            int16_t pcm8[160];
            for (int i = 0; i < 160; ++i)
                pcm8[i] = telephony::G711Codec::alaw_to_linear(g711[i]);
            return pcm8k_to_payload(9, pcm8, 160, out, out_cap, g722_);
        }
        if (from_pt == 9 && to_pt == CODEC_OPUS) {
            int16_t pcm8[320];
            int n = payload_to_pcm8k(9, in, in_len, pcm8, 320, g722_);
            if (n <= 0) return -1;
            uint8_t g711[320];
            for (int i = 0; i < n; ++i)
                g711[i] = telephony::G711Codec::linear_to_alaw(pcm8[i]);
            return opus_xc_.g711_to_opus(g711, (size_t)n, out, (size_t)out_cap);
        }
#else
        (void)opus_;
#endif
        int16_t pcm8[640];
        int n = payload_to_pcm8k(from_pt, in, in_len, pcm8, 640, g722_);
        if (n <= 0) return -1;
        return pcm8k_to_payload(to_pt, pcm8, n, out, out_cap, g722_);
    }

    telephony::G722Codec &g722() { return g722_; }

private:
    telephony::G722Codec g722_;
    bool opus_;
#ifdef SIPGW_WITH_OPUS
    OpusTranscoder opus_xc_;
#endif
};

} // namespace sipgw

#endif
