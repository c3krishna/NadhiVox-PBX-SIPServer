#ifndef __TELEPHONY_SIP_REQUEST_HPP
#define __TELEPHONY_SIP_REQUEST_HPP

#include <util/ByteRange.hpp>
#include "telephony/SIPURI.hpp"
#include "telephony/SIPError.hpp"


namespace telephony {

using namespace util;


//
// SIPRequest
//

struct SIPRequest {
    const static uint32_t MAX_VIA_COUNT = 5;

    // mandatory fields
    ByteRange method;
    SIPURI target_uri;
    uint32_t via_count;
    ByteRange via[MAX_VIA_COUNT];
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
    ByteRange reason;

    SIPRequest()
        : via_count(0), content_length(0)
    {}
};


//
// parse_sip_request
//

bool parse_sip_request(
    const ByteRange &bytes,
    SIPRequest &request,
    SIPError &error
);


} // namespace telephony

#endif
