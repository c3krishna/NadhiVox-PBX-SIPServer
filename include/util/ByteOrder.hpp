#ifndef __UTIL_BYTE_ORDER_HPP
#define __UTIL_BYTE_ORDER_HPP

#include <boost/detail/endian.hpp>

#include "util/IntTypes.hpp"


namespace util {


//
// swap_byte_order
//

inline void swap_bytes(uint8_t &a, uint8_t &b) {
    uint8_t temp = a;
    a = b;
    b = temp;
}

inline void swap_byte_order(uint8_t &x) {
}

inline void swap_byte_order(int8_t &x) {
}

inline void swap_byte_order(uint16_t &x) {
    uint8_t *p = (uint8_t *)&x;
    swap_bytes(p[0], p[1]);
}

inline void swap_byte_order(int16_t &x) {
    uint8_t *p = (uint8_t *)&x;
    swap_bytes(p[0], p[1]);
}

inline void swap_byte_order(uint32_t &x) {
    uint8_t *p = (uint8_t *)&x;
    swap_bytes(p[0], p[3]);
    swap_bytes(p[1], p[2]);
}

inline void swap_byte_order(int32_t &x) {
    uint8_t *p = (uint8_t *)&x;
    swap_bytes(p[0], p[3]);
    swap_bytes(p[1], p[2]);
}

inline void swap_byte_order(uint64_t &x) {
    uint8_t *p = (uint8_t *)&x;
    swap_bytes(p[0], p[7]);
    swap_bytes(p[1], p[6]);
    swap_bytes(p[2], p[5]);
    swap_bytes(p[3], p[4]);
}

inline void swap_byte_order(int64_t &x) {
    uint8_t *p = (uint8_t *)&x;
    swap_bytes(p[0], p[7]);
    swap_bytes(p[1], p[6]);
    swap_bytes(p[2], p[5]);
    swap_bytes(p[3], p[4]);
}


//
// to_little_endian, from_little_endian
//

template <typename T>
void to_little_endian(T &x) {
#ifdef BOOST_BIG_ENDIAN
    swap_byte_order(x);
#endif
}

template <typename T>
void from_little_endian(T &x) {
#ifdef BOOST_BIG_ENDIAN
    swap_byte_order(x);
#endif
}


//
// to_big_endian, from_big_endian
//

template <typename T>
void to_big_endian(T &x) {
#ifdef BOOST_LITTLE_ENDIAN
    swap_byte_order(x);
#endif
}

template <typename T>
void from_big_endian(T &x) {
#ifdef BOOST_LITTLE_ENDIAN
    swap_byte_order(x);
#endif
}


} // namespace util

#endif
