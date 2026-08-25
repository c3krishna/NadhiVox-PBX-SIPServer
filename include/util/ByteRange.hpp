#ifndef __UTIL_BYTE_RANGE_HPP
#define __UTIL_BYTE_RANGE_HPP

#include <cassert>
#include <iostream>
#include <algorithm>
#include <boost/functional/hash.hpp>

#include "util/IntTypes.hpp"


namespace util {


class ByteRange {
    uint8_t *begin_;
    uint8_t *end_;

public :
    ByteRange()
        : begin_(0), end_(0)
    {}

    ByteRange(void *p1, void *p2)
        : begin_((uint8_t *)p1), end_((uint8_t *)p2)
    {}

    template <typename T>
    ByteRange(const T *p, size_t n)
        : begin_((uint8_t *)p), end_((uint8_t *)(p + n))
    {}

    uint8_t *begin() const {
        return begin_;
    }

    uint8_t *&begin() {
        return begin_;
    }

    void begin(uint8_t *begin_ptr) {
        begin_ = begin_ptr;
    }

    uint8_t *end() const {
        return end_;
    }

    uint8_t *&end() {
        return end_;
    }

    void end(uint8_t *end_ptr) {
        end_ = end_ptr;
    }

    size_t size() const {
        return end_ - begin_;
    }

    bool empty() const {
        return begin_ == end_;
    }

    ByteRange subrange_from(size_t index) const {
        assert(index <= size());
        return ByteRange(begin_ + index, end_);
    }

    ByteRange subrange_to(size_t index) const {
        assert(index <= size());
        return ByteRange(begin_, begin_ + index);
    }

    ByteRange subrange(size_t index, size_t n) const {
        assert(index <= size());
        assert(index + n <= size());
        return ByteRange(begin_ + index, begin_ + index + n);
    }

    bool operator==(const ByteRange &other) const {
        if (size() != other.size())
            return false;
        return std::equal(begin_, end_, other.begin());
    }

    bool operator==(const char *c_string) const {
        const uint8_t *ptr1 = begin_;
        const uint8_t *end1 = end_;
        const uint8_t *ptr2 = (const uint8_t *)c_string;
        while ((ptr1 != end1) && (*ptr2 != 0) && (*ptr1 == *ptr2)) {
            ++ptr1;
            ++ptr2;
        }
        return (ptr1 == end1) && (*ptr2 == 0);
    }

    bool operator!=(const ByteRange &other) const {
        return !((*this) == other);
    }

    bool operator!=(const char *c_string) const {
        return !((*this) == c_string);
    }

    bool operator<(const ByteRange &other) const {
        return std::lexicographical_compare(
            begin(), end(),
            other.begin(), other.end()
        );
    }

    friend size_t hash_value(const ByteRange &bytes) {
        return boost::hash_range(bytes.begin(), bytes.end());
    }
};

inline std::ostream &operator<<(std::ostream &out, const ByteRange &bytes) {
    out.write((char *)bytes.begin(), bytes.size());
    return out;
}


} // namespace util

#endif
