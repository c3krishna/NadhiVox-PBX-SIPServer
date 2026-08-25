#ifndef __TELEPHONY_SIP_PARSER_HPP
#define __TELEPHONY_SIP_PARSER_HPP

#include "telephony/SIPError.hpp"


namespace telephony {

using namespace util;


//
// SIPParserCallback
//

class SIPParserCallback {
public :
    virtual ~SIPParserCallback() {}

    virtual bool handle_start_line(const ByteRange &line, SIPError &error) {
        return true;
    }

    virtual bool handle_header(
        const ByteRange &name,
        const ByteRange &value,
        SIPError &error
    ) {
        return true;
    }

    virtual bool handle_body(const ByteRange &body, SIPError &error) {
        return true;
    }
};


//
// SIPParser
//

class SIPParser {
    SIPParserCallback *callback_;
public :
    SIPParser(SIPParserCallback &callback)
        : callback_(&callback)
    {}

    bool parse(const ByteRange &bytes, SIPError &error);
};


} // namespace telephony

#endif
