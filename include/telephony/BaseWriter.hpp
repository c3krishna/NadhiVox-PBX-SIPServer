#ifndef __TELEPHONY_BASE_WRITER_HPP
#define __TELEPHONY_BASE_WRITER_HPP

#include <iostream>
#include <cstring>
#include <util/IntTypes.hpp>
#include <util/ByteRange.hpp>


namespace telephony {


//
// BaseWriter
//

class BaseWriter {
protected :
    std::ostream &out_;

public :
    BaseWriter(std::ostream &out)
        : out_(out)
    {}

    std::ostream &out() {
        return out_;
    }

    void write_bytes(const char *bytes, size_t count) {
        out().write((const char *)bytes, count);
    }

    void write_bytes(const uint8_t *bytes, size_t count) {
        write_bytes((const char *)bytes, count);
    }

    void write_bytes(const ByteRange &bytes) {
        out() << bytes;
    }

    void write_string(const char *s) {
        write_bytes(s, std::strlen(s));
    }

    void write_space() {
        write_bytes(" ", 1);
    }

    void write_crlf() {
        write_bytes("\r\n", 2);
    }
};


} // namespace telephony

#endif
