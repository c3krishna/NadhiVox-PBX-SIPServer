#ifndef __UTIL_SMALL_BYTE_RANGE_HPP
#define __UTIL_SMALL_BYTE_RANGE_HPP

#include <cassert>
#include <iostream>
#include <algorithm>
#include <boost/functional/hash.hpp>

#include "util/IntTypes.hpp"
#include "util/ByteRange.hpp"


namespace util {


class SmallByteRange {
    uint8_t *begin_;
    uint8_t size_;

public :
    SmallByteRange()
        : begin_(0), size_(0)
    {}

    SmallByteRange(uint8_t *begin, uint8_t size)
        : begin_(begin), size_(size)
    {}

    SmallByteRange(uint8_t *begin, size_t size)
        : begin_(begin)
    {
        assert(size < 256);
        size_ = (uint8_t)size;
    }

    explicit SmallByteRange(const ByteRange &bytes)
        : begin_(bytes.begin())
    {
        assert(bytes.size() < 256);
        size_ = (uint8_t)bytes.size();
    }

    uint8_t *begin() const {
        return begin_;
    }

    uint8_t size() const {
        return size_;
    }

    uint8_t *end() const {
        return begin_ + size_;
    }

    bool empty() const {
        return size_ == 0;
    }

    ByteRange to_byte_range() const {
        return ByteRange(begin_, begin_ + size_);
    }

    bool operator==(const SmallByteRange &other) const {
        if (size() != other.size())
            return false;
        return std::equal(begin_, begin_ + size_, other.begin());
    }

    bool operator!=(const SmallByteRange &other) const {
        return !((*this) == other);
    }

    bool operator<(const SmallByteRange &other) const {
        return std::lexicographical_compare(
            begin(), end(),
            other.begin(), other.end()
        );
    }

    friend size_t hash_value(const SmallByteRange &bytes) {
        return boost::hash_range(bytes.begin(), bytes.end());
    }
};

inline std::ostream &operator<<(
    std::ostream &out, const SmallByteRange &bytes
) {
    out.write((char *)bytes.begin(), bytes.size());
    return out;
}


} // namespace util

#endif
