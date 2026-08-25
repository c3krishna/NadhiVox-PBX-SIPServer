/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// OpusTranscoder.hpp
//
// Phase 3: Opus (48 kHz, browser leg) <-> G.711 A-law/u-law (8 kHz, carrier
// leg). Uses libopus for codec work and a simple polyphase-free 6:1
// resampler (48k -> 8k decimate with averaging, 8k -> 48k linear
// interpolation) — good enough for voice; swap in speexdsp/libsamplerate
// later if you want better anti-aliasing.
//
// Frame timing: both legs run 20 ms ptime.
//   G.711 leg : 160 samples @ 8 kHz  = 160 payload bytes
//   Opus leg  : 960 samples @ 48 kHz, variable payload size
//
// Pairs with your existing telephony/G711Codec.hpp for the A-law/u-law
// conversion so the carrier path stays byte-identical to today.
//
// Compile: -lopus

#ifndef __SIPGW_OPUS_TRANSCODER_HPP
#define __SIPGW_OPUS_TRANSCODER_HPP

#include <cstring>
#include <cstdint>
#include <iostream>
#include <opus/opus.h>
#include <telephony/G711Codec.hpp>

namespace sipgw {

#define PCM8K_SAMPLES_20MS   160
#define PCM48K_SAMPLES_20MS  960

class OpusTranscoder {
public:
    OpusTranscoder(bool alaw /* true=PCMA, false=PCMU */)
        : alaw_(alaw), enc_(NULL), dec_(NULL)
    {
        int err = 0;
        enc_ = opus_encoder_create(48000, 1, OPUS_APPLICATION_VOIP, &err);
        if (err == OPUS_OK) {
            opus_encoder_ctl(enc_, OPUS_SET_BITRATE(24000));
            opus_encoder_ctl(enc_, OPUS_SET_INBAND_FEC(1));
            opus_encoder_ctl(enc_, OPUS_SET_PACKET_LOSS_PERC(5));
            opus_encoder_ctl(enc_, OPUS_SET_DTX(0));
        }
        dec_ = opus_decoder_create(48000, 1, &err);
        memset(up_hist_, 0, sizeof(up_hist_));
    }

    ~OpusTranscoder() {
        if (enc_) opus_encoder_destroy(enc_);
        if (dec_) opus_decoder_destroy(dec_);
    }

    bool ok() const { return enc_ && dec_; }

    // -----------------------------------------------------------------
    // Carrier -> Browser: 160 bytes G.711 payload -> Opus payload.
    // Returns encoded byte count, or <0 on error.
    // -----------------------------------------------------------------
    int g711_to_opus(const uint8_t *g711, size_t g711_len,
                     uint8_t *opus_out, size_t opus_cap)
    {
        if (g711_len != PCM8K_SAMPLES_20MS) return -1;
        int16_t pcm8k[PCM8K_SAMPLES_20MS];
        for (int i = 0; i < PCM8K_SAMPLES_20MS; ++i)
            pcm8k[i] = alaw_ ? telephony::G711Codec::alaw_to_linear(g711[i])
                             : telephony::G711Codec::ulaw_to_linear(g711[i]);

        int16_t pcm48k[PCM48K_SAMPLES_20MS];
        upsample_6x(pcm8k, pcm48k);

        return opus_encode(enc_, pcm48k, PCM48K_SAMPLES_20MS,
                           opus_out, (opus_int32)opus_cap);
    }

    // -----------------------------------------------------------------
    // Browser -> Carrier: Opus payload -> 160 bytes G.711 payload.
    // Pass opus=NULL, len=0 for packet loss (Opus PLC fills the gap).
    // Returns 160 on success, <0 on error.
    // -----------------------------------------------------------------
    int opus_to_g711(const uint8_t *opus, size_t opus_len,
                     uint8_t *g711_out /* >=160 bytes */)
    {
        int16_t pcm48k[PCM48K_SAMPLES_20MS];
        int n = opus_decode(dec_, opus, (opus_int32)opus_len,
                            pcm48k, PCM48K_SAMPLES_20MS, 0);
        if (n != PCM48K_SAMPLES_20MS) return -1;

        int16_t pcm8k[PCM8K_SAMPLES_20MS];
        downsample_6x(pcm48k, pcm8k);

        for (int i = 0; i < PCM8K_SAMPLES_20MS; ++i)
            g711_out[i] = alaw_
                ? telephony::G711Codec::linear_to_alaw(pcm8k[i])
                : telephony::G711Codec::linear_to_ulaw(pcm8k[i]);
        return PCM8K_SAMPLES_20MS;
    }

private:
    // 48k -> 8k: average each group of 6 samples (cheap low-pass + decimate)
    void downsample_6x(const int16_t *in, int16_t *out) {
        for (int i = 0; i < PCM8K_SAMPLES_20MS; ++i) {
            int32_t acc = 0;
            for (int j = 0; j < 6; ++j) acc += in[i * 6 + j];
            out[i] = (int16_t)(acc / 6);
        }
    }

    // 8k -> 48k: linear interpolation across frame boundary via up_hist_
    void upsample_6x(const int16_t *in, int16_t *out) {
        int16_t prev = up_hist_[0];
        for (int i = 0; i < PCM8K_SAMPLES_20MS; ++i) {
            int16_t cur = in[i];
            for (int j = 0; j < 6; ++j)
                out[i * 6 + j] =
                    (int16_t)(prev + ((cur - prev) * (j + 1)) / 6);
            prev = cur;
        }
        up_hist_[0] = in[PCM8K_SAMPLES_20MS - 1];
    }

    bool alaw_;
    OpusEncoder *enc_;
    OpusDecoder *dec_;
    int16_t up_hist_[1];
};

} // namespace sipgw

#endif // __SIPGW_OPUS_TRANSCODER_HPP
