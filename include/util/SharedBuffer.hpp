#ifndef __UTIL_SHARED_BUFFER_HPP
#define __UTIL_SHARED_BUFFER_HPP

#include "util/IntTypes.hpp"
#include "util/SharedObject.hpp"
#include "util/ByteRange.hpp"


namespace util {


class SharedBuffer : public SharedObject {
public :
    typedef boost::intrusive_ptr<SharedBuffer> Pointer;

private :
    size_t size_;
    uint8_t *data_;

public :
    SharedBuffer(size_t size)
        :
        size_(size),
        data_(new uint8_t [size_])
    {}

    ~SharedBuffer() {
        delete [] data_;
    }

    size_t size() const {
        return size_;
    }

    uint8_t *data() const {
        return data_;
    }

    ByteRange bytes() const {
        return ByteRange(data_, size_);
    }
};


} // namespace util

#endif
