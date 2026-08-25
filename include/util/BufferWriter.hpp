#ifndef __UTIL_BUFFER_WRITER_HPP
#define __UTIL_BUFFER_WRITER_HPP

#include <boost/array.hpp>
#include <boost/interprocess/streams/bufferstream.hpp>

#include "util/IntTypes.hpp"
#include "util/ByteRange.hpp"


namespace util {


using boost::interprocess::obufferstream;


//
// BufferWriter
//

class BufferWriter {
    uint8_t **current_ptr_;
    uint8_t *begin_;
    uint8_t *end_;
    mutable obufferstream out_;

public :
    BufferWriter(const ByteRange &buffer, uint8_t **current_ptr = NULL)
        :
        current_ptr_(current_ptr),
        begin_(current_ptr_ ? *current_ptr_ : buffer.begin()),
        end_(buffer.end()),
        out_((char *)begin_, end_ - begin_)
    {}

    template <size_t N>
    BufferWriter(
        boost::array<uint8_t, N> &buffer,
        uint8_t **current_ptr = NULL
    )
        :
        current_ptr_(current_ptr),
        begin_(current_ptr_ ? *current_ptr_ : buffer.begin()),
        end_(buffer.end()),
        out_((char *)begin_, end_ - begin_)
    {}

    ~BufferWriter() {
        if (current_ptr_)
            *current_ptr_ = current();
    }

    obufferstream &stream() {
        return out_;
    }

    size_t written_size() const {
        if (!out_)
            return end_ - begin_;
        return out_.tellp();
    }

    ByteRange written_bytes() const {
        return ByteRange(begin_, written_size());
    }

    uint8_t *current() const {
        return begin_ + written_size();
    }

    void reset() {
        out_.clear();
        out_.seekp(0);
    }
};


} // namespace util

#endif
