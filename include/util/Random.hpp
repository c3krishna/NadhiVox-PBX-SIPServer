#ifndef __UTIL_RANDOM_HPP
#define __UTIL_RANDOM_HPP

#include <boost/random/random_device.hpp>
#include <boost/random/uniform_int_distribution.hpp>
#include "util/IntTypes.hpp"
#include "util/ByteRange.hpp"

namespace util {


inline
void random_bytes(const ByteRange &bytes) {
    boost::random::random_device rng;
    boost::random::uniform_int_distribution<> random_byte(0, 255);
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();
    while (ptr != end) {
        *ptr = random_byte(rng);
        ++ptr;
    }
}

inline
uint16_t random_uint16() {
    uint16_t result;
    ByteRange bytes(&result, 1);
    random_bytes(bytes);
    return result;
}

inline
uint32_t random_uint32() {
    uint32_t result;
    ByteRange bytes(&result, 1);
    random_bytes(bytes);
    return result;
}

inline
void random_alpha_numeric(const ByteRange &bytes) {
    boost::random::random_device rng;
    boost::random::uniform_int_distribution<> random_byte(0, 61);
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();
    while (ptr != end) {
        uint8_t v = random_byte(rng);
        if (v < 26)
            v = v + 'a';
        else if (v < 52)
            v = (v - 26) + 'A';
        else
            v = (v - 52) + '0';
        *ptr = v;
        ++ptr;
    }
}


} // namespace util

#endif
