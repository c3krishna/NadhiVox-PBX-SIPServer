#ifndef __TELEPHONY_SIP_RESPONSE_HPP
#define __TELEPHONY_SIP_RESPONSE_HPP

#include <util/ByteRange.hpp>
#include "telephony/SIPURI.hpp"
#include "telephony/SIPError.hpp"


namespace telephony {

using namespace util;


//
// SIPResponse
//

struct SIPResponse {
    // mandatory fields
    uint32_t code;
    ByteRange reason;

    ByteRange via;
    SIPTaggedURI tagged_from;
    SIPTaggedURI tagged_to;
    ByteRange call_id;
    ByteRange cseq;
    uint32_t cseq_value;
    uint32_t content_length;
    ByteRange body;

    // non-mandatory
    SIPURI contact;
    ByteRange content_type;
    ByteRange authorization;
    ByteRange h_reason;
    SIPResponse()
        : content_length(0)
    {}
};


//
// parse_sip_response
//

bool parse_sip_response(
    const ByteRange &bytes,
    SIPResponse &response,
    SIPError &error
);


} // namespace telephony

#endif
