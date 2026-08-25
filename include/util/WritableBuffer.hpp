#ifndef __UTIL_WRITABLE_BUFFER_HPP
#define __UTIL_WRITABLE_BUFFER_HPP

#include <boost/interprocess/streams/bufferstream.hpp>

#include "util/IntTypes.hpp"
#include "util/ByteRange.hpp"


namespace util {


using boost::interprocess::obufferstream;


//
// WritableBuffer
//

template <int N>
class WritableBuffer {
    uint8_t buffer_[N];
    mutable obufferstream out_;

public :
    WritableBuffer()
        : out_((char *)buffer_, N)
    {}

    ByteRange buffer() const {
        return ByteRange(buffer_, N);
    }

    obufferstream &stream() {
        return out_;
    }

    size_t written_size() const {
        if (!out_)
            return N;
        return out_.tellp();
    }

    uint8_t *current() {
        return (uint8_t *)buffer_ + written_size();
    }

    ByteRange written_bytes() const {
        return ByteRange(buffer_, written_size());
    }

    void reset() {
        out_.clear();
        out_.seekp(0);
    }
};


} // namespace util

#endif
