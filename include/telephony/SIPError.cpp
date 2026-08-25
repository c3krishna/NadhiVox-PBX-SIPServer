#include <sstream>
#include "telephony/SIPError.hpp"

namespace telephony {


std::string SIPError::message() const {
    std::ostringstream out;
    switch (code_) {
    case SIP_NO_ERROR :
        out << "no error";
        break;
    case SIP_SYSTEM_ERROR :
        out << "system error: " << info();
        break;
    case SIP_PARSE_ERROR :
        out << "parse error: " << info();
        break;
    case SIP_PROTOCOL_ERROR :
        out << "protocol error: " << info();
        break;
    }
    return out.str();
}


} // namespace telephony
