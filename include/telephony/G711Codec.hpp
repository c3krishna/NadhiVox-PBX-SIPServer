#ifndef __TELEPHONY_G711_CODEC_HPP
#define __TELEPHONY_G711_CODEC_HPP


//
// G711 encode/decode
//
// Adapted from:
//
// http://www.opensource.apple.com/source/tcl/tcl-87/tcl_ext/snack/snack/generic/g711.c
//

#define G711_SIGN_BIT (0x80)
#define G711_QUANT_MASK (0xf)
#define G711_NSEGS (8)
#define G711_SEG_SHIFT (4)
#define G711_SEG_MASK (0x70)

static short g711_seg_aend[8] = {0x1F, 0x3F, 0x7F, 0xFF,
                0x1FF, 0x3FF, 0x7FF, 0xFFF};
static short g711_seg_uend[8] = {0x3F, 0x7F, 0xFF, 0x1FF,
                0x3FF, 0x7FF, 0xFFF, 0x1FFF};

static short g711_search(short val, short *table, short size) {
    short i;
    for (i = 0; i < size; i++) {
        if (val <= *table++)
            return (i);
    }
    return (size);
}

unsigned char g711_linear_to_alaw(short pcm_val) {
    short mask;
    short seg;
    unsigned char aval;

    pcm_val = pcm_val >> 3;

    if (pcm_val >= 0) {
        mask = 0xD5;
    } else {
        mask = 0x55;
        pcm_val = -pcm_val - 1;
    }

    seg = g711_search(pcm_val, g711_seg_aend, 8);

    if (seg >= 8)
        return (unsigned char) (0x7F ^ mask);
    else {
        aval = (unsigned char) seg << G711_SEG_SHIFT;
        if (seg < 2)
            aval |= (pcm_val >> 1) & G711_QUANT_MASK;
        else
            aval |= (pcm_val >> seg) & G711_QUANT_MASK;
        return (aval ^ mask);
    }
}

short g711_alaw_to_linear(unsigned char a_val) {
    short t;
    short seg;

    a_val ^= 0x55;

    t = (a_val & G711_QUANT_MASK) << 4;
    seg = ((unsigned)a_val & G711_SEG_MASK) >> G711_SEG_SHIFT;
    switch (seg) {
    case 0:
        t += 8;
        break;
    case 1:
        t += 0x108;
        break;
    default:
        t += 0x108;
        t <<= seg - 1;
    }
    return ((a_val & G711_SIGN_BIT) ? t : -t);
}

#define G711_BIAS (0x84)
#define G711_CLIP 8159

unsigned char g711_linear_to_mulaw(short pcm_val) {
    short mask;
    short seg;
    unsigned char uval;

    pcm_val = pcm_val >> 2;
    if (pcm_val < 0) {
        pcm_val = -pcm_val;
        mask = 0x7F;
    } else {
        mask = 0xFF;
    }
    if ( pcm_val > G711_CLIP ) pcm_val = G711_CLIP;
    pcm_val += (G711_BIAS >> 2);

    seg = g711_search(pcm_val, g711_seg_uend, 8);

    if (seg >= 8)
        return (unsigned char) (0x7F ^ mask);
    else {
        uval = (unsigned char) (seg << 4) | ((pcm_val >> (seg + 1)) & 0xF);
        return (uval ^ mask);
    }
}

short g711_mulaw_to_linear(unsigned char u_val) {
    short t;

    u_val = ~u_val;

    t = ((u_val & G711_QUANT_MASK) << 3) + G711_BIAS;
    t <<= ((unsigned)u_val & G711_SEG_MASK) >> G711_SEG_SHIFT;

    return ((u_val & G711_SIGN_BIT) ? (G711_BIAS - t) : (t - G711_BIAS));
}

namespace telephony {
class G711Codec {
public:
    static unsigned char linear_to_alaw(short v) { return g711_linear_to_alaw(v); }
    static short alaw_to_linear(unsigned char v) { return g711_alaw_to_linear(v); }
    static unsigned char linear_to_ulaw(short v) { return g711_linear_to_mulaw(v); }
    static short ulaw_to_linear(unsigned char v) { return g711_mulaw_to_linear(v); }
};
}

#endif
