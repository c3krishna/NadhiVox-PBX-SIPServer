#ifndef __TELEPHONY_SIP_ERROR_HPP
#define __TELEPHONY_SIP_ERROR_HPP

#include <string>
#include <util/WritableBuffer.hpp>
#include <nitro/SystemError.hpp>


namespace telephony {

using namespace util;
using namespace nitro;


//
// SIPErrorCode
//

enum SIPErrorCode {
    SIP_NO_ERROR,
    SIP_SYSTEM_ERROR,
    SIP_PARSE_ERROR,
    SIP_PROTOCOL_ERROR
};


//
// SIPError
//

class SIPError {
    SIPErrorCode code_;
    WritableBuffer<512> info_buffer_;

public :
    SIPError()
        : code_(SIP_NO_ERROR)
    {}

    SIPError(const SystemError &error) {
        stream(SIP_SYSTEM_ERROR) << error.message();
    }

    void set_system_error(const SystemError &error) {
        code_ = SIP_SYSTEM_ERROR;
        info_buffer_.reset();
        info_buffer_.stream() << error.message();
    }

    std::ostream &stream(SIPErrorCode code) {
        code_ = code;
        info_buffer_.reset();
        return info_buffer_.stream();
    }

    void clear() {
        code_ = SIP_NO_ERROR;
        info_buffer_.reset();
    }

    SIPErrorCode code() const {
        return code_;
    }

    ByteRange info() const {
        return info_buffer_.written_bytes();
    }

    std::string message() const;

    typedef void (*unspecified_bool_type)();
    static void unspecified_bool_true() {}

    operator unspecified_bool_type() const {
        return (code_ != SIP_NO_ERROR) ? unspecified_bool_true : 0;
    }

    bool operator!() const {
        return code_ == SIP_NO_ERROR;
    }
};


} // namespace telephony

#endif
