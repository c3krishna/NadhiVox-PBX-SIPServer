#ifndef __MISC_HELPERS_HPP
#define __MISC_HELPERS_HPP

#include <string>
#include <cstring>
#include <vector>
#include <algorithm>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <util/IntTypes.hpp>
#include <util/ByteRange.hpp>
#include <util/WritableBuffer.hpp>


namespace misc {

using namespace util;


//
// vector_find
//

template <typename T>
typename std::vector<T>::iterator vector_find(std::vector<T> &v, const T &x) {
    return std::find(v.begin(), v.end(), x);
}


//
// find_byte, find_substring
//

inline
uint8_t *find_byte(uint8_t *begin, uint8_t *end, uint8_t x) {
    return std::find(begin, end, x);
}

inline
uint8_t *find_substring(
    uint8_t *begin, uint8_t *end,
    uint8_t *thing, size_t thing_size
)
{
    return std::search(begin, end, thing, thing + thing_size);
}

inline
uint8_t *find_substring(
    const ByteRange &bytes, uint8_t *thing, size_t thing_size
) {
    return find_substring(bytes.begin(), bytes.end(), thing, thing_size);
}

inline
uint8_t *find_substring(
    uint8_t *begin, uint8_t *end, const char *thing, size_t thing_size
) {
    return find_substring(begin, end, (uint8_t *)thing, thing_size);
}

inline
uint8_t *find_substring(
    const ByteRange &bytes, const char *thing, size_t thing_size
) {
    return find_substring(bytes.begin(), bytes.end(), thing, thing_size);
}

inline
uint8_t *find_substring(uint8_t *begin, uint8_t *end, const char *thing) {
    return find_substring(begin, end, thing, std::strlen(thing));
}

inline
uint8_t *find_substring(const ByteRange &bytes, const char *thing) {
    return find_substring(bytes.begin(), bytes.end(), thing);
}


//
// misc helpers
//

inline
bool is_whitespace(uint8_t c) {
    return (c == ' ') || (c == '\r') || (c == '\n') || (c == '\t');
}

inline
bool is_digit(uint8_t c) {
    return (c >= '0') && (c <= '9');
}

inline
uint8_t *skip_whitespace(uint8_t *begin, uint8_t *end) {
    while ((begin != end) && is_whitespace(*begin))
        ++begin;
    return begin;
}

inline
uint8_t *skip_whitespace_at_end(uint8_t *begin, uint8_t *end) {
    while ((begin != end) && is_whitespace(*(end - 1)))
        --end;
    return end;
}

inline
void trim_whitespace(uint8_t *&begin, uint8_t *&end) {
    begin = skip_whitespace(begin, end);
    end = skip_whitespace_at_end(begin, end);
}

inline
void trim_whitespace(ByteRange &bytes) {
    uint8_t *b = bytes.begin();
    uint8_t *e = bytes.end();
    trim_whitespace(b, e);
    bytes = ByteRange(b, e);
}

inline
uint8_t *skip_prefix(uint8_t *begin, uint8_t *end, const char *prefix) {
    uint8_t *ptr = begin;
    while (true) {
        uint8_t c = (uint8_t)(*prefix);
        if (c == 0)
            break;
        if ((ptr == end) || (*ptr != c))
            return begin;
        ++ptr;
        ++prefix;
    }
    return ptr;
}

inline
bool skip_prefix(ByteRange &bytes, const char *prefix) {
    ByteRange b = bytes;
    uint8_t *ptr = skip_prefix(b.begin(), b.end(), prefix);
    if (ptr == b.begin())
        return false;
    bytes = ByteRange(ptr, b.end());
    return true;
}

inline
uint8_t *drop_suffix(uint8_t *begin, uint8_t *end, const char *suffix) {
    size_t n = std::strlen(suffix);
    uint8_t *end2 = end - n;
    if (end2 < begin)
        return end;
    if (skip_prefix(end2, end, suffix) == end2)
        return end;
    return end2;
}

inline
bool drop_suffix(ByteRange &bytes, const char *suffix) {
    ByteRange b = bytes;
    uint8_t *ptr = drop_suffix(b.begin(), b.end(), suffix);
    if (ptr == b.end())
        return false;
    bytes = ByteRange(b.begin(), ptr);
    return true;
}

inline
uint8_t *find_crlf(uint8_t *begin, uint8_t *end) {
    return find_substring(begin, end, "\r\n", 2);
}

inline
bool starts_with(uint8_t *begin, uint8_t *end, const char *prefix) {
    return skip_prefix(begin, end, prefix) != begin;
}

inline
bool starts_with(const ByteRange &bytes, const char *prefix) {
    return starts_with(bytes.begin(), bytes.end(), prefix);
}

inline
bool ends_with(uint8_t *begin, uint8_t *end, const char *suffix) {
    return drop_suffix(begin, end, suffix) != end;
}

inline
bool ends_with(const ByteRange &bytes, const char *suffix) {
    return ends_with(bytes.begin(), bytes.end(), suffix);
}


//
// conversions
//

inline
std::string bytes_to_string(const ByteRange &bytes) {
    return std::string(bytes.begin(), bytes.end());
}

inline
ByteRange string_to_bytes(const std::string &s) {
    return ByteRange(s.data(), s.size());
}


//
// ntp_timestamp
//

inline
uint64_t ntp_timestamp() {
    boost::posix_time::ptime t = boost::posix_time::microsec_clock::local_time();
    boost::gregorian::date epoch_date(1900, boost::gregorian::Jan, 1);
    boost::posix_time::ptime epoch(epoch_date);
    boost::posix_time::time_duration diff = t - epoch;
    uint64_t ticks = diff.ticks();
    uint64_t ticks_per_second = diff.ticks_per_second();
    uint64_t seconds = ticks / ticks_per_second;
    uint64_t fraction_ticks = ticks - (seconds * ticks_per_second);
    uint64_t fraction = (fraction_ticks << 32) / ticks_per_second;
    return (seconds << 32) | fraction;
}


} // namespace misc

#endif
