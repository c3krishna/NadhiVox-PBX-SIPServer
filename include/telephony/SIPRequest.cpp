#include <util/Numerals.hpp>
#include <misc/Helpers.hpp>

#include "telephony/SIPRequest.hpp"
#include "telephony/SIPParser.hpp"


namespace telephony {

using namespace util::numerals;
using namespace misc;


//
// SIPRequestBuilder
//

class SIPRequestBuilder : public SIPParserCallback {
    SIPRequest &request_;

public :
    SIPRequestBuilder(SIPRequest &request)
        : request_(request)
    {}

    bool handle_start_line(
        const ByteRange &line, SIPError &error
    ) {
        uint8_t *ptr = line.begin();
        uint8_t *end = line.end();
        ptr = skip_whitespace(ptr, end);
        uint8_t *method_end = find_byte(ptr, end, ' ');
        if ((method_end == end) || (ptr == method_end) || is_digit(*ptr)) {
            error.stream(SIP_PARSE_ERROR)
                << "invalid request start line: '" << line << "'";
            return false;
        }
        request_.method = ByteRange(ptr, method_end);
        ptr = method_end + 1;
        ptr = skip_whitespace(ptr, end);
        uint8_t *uri_end = find_byte(ptr, end, ' ');
        if ((uri_end == end) || (ptr == uri_end)) {
            error.stream(SIP_PARSE_ERROR)
                << "invalid request start line: '" << line << "'";
            return false;
        }
        ByteRange uri_bytes(ptr, uri_end);
        if (!parse_uri(uri_bytes, request_.target_uri, error))
            return false;
        return true;
    }

    bool handle_header(
        const ByteRange &name,
        const ByteRange &value,
        SIPError &error
    ) {
        if (name == "Via") {
            if (request_.via_count == SIPRequest::MAX_VIA_COUNT) {
                error.stream(SIP_PARSE_ERROR)
                    << "too many Via headers "
                    << "(max " << SIPRequest::MAX_VIA_COUNT << ")";
                return false;
            }
            request_.via[request_.via_count++] = value;
        }
        else if (name == "From") {
            if (!parse_tagged_uri(value, request_.tagged_from, error))
                return false;
        }
        else if (name == "To") {
            if (!parse_tagged_uri(value, request_.tagged_to, error))
                return false;
        }
        else if (name == "Contact") {
            if (!parse_uri(value, request_.contact, error))
                return false;
		request_.contact.display_name = value;
        }
        else if (name == "Call-ID") {
            request_.call_id = value;
        }
        else if (name == "CSeq") {
            uint8_t *ptr = value.begin();
            uint8_t *end = value.end();
            uint8_t *cseq_value_end = find_byte(ptr, end, ' ');
            if (cseq_value_end == end) {
                error.stream(SIP_PARSE_ERROR)
                    << "error parsing CSeq header: " << value;
                return false;
            }
            const char *cseq_value_begin = (char *)ptr;
            const char *cseq_value_end2 = (char *)cseq_value_end;
            uint32_t cseq_value;
            ParseResult result = parse_integer(
                cseq_value_begin, cseq_value_end2, cseq_value
            );
            if (result != SUCCESS) {
                error.stream(SIP_PARSE_ERROR)
                    << "error parsing CSeq value ('" << value << "')";
                return false;
            }
            request_.cseq = value;
            request_.cseq_value = cseq_value;
        }
        else if (name == "Content-Length") {
            const char *length_begin = (char *)value.begin();
            const char *length_end = (char *)value.end();
            uint32_t length_value;
            ParseResult result = parse_integer(
                length_begin, length_end, length_value
            );
            if (result != SUCCESS) {
                error.stream(SIP_PARSE_ERROR)
                    << "error parsing content-length header ('"
                    << value << "')";
                return false;
            }
            request_.content_length = length_value;
        }
        else if (name == "Content-Type") {
            request_.content_type = value;
        }
	else if(name == "Reason")
	{
		request_.reason = value;
		std::cout<<"Header Reason "<<request_.reason;
	}
        return true;
    }

    virtual bool handle_body(const ByteRange &body, SIPError &error) {
        if (body.size() != request_.content_length) {
            error.stream(SIP_PARSE_ERROR)
                << "matching content-length header not received: "
                << "body-size=" << body.size() << ", "
                << "content-length=" << request_.content_length;
            return false;
        }
        request_.body = body;
        return true;
    }

    bool verify_headers_received(SIPError &error) {
        if (request_.via_count == 0) {
            error.stream(SIP_PARSE_ERROR)
                << "'Via' header field not found";
            return false;
        }
        if (request_.tagged_from.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'From' header field not found";
            return false;
        }
        if (request_.tagged_to.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'To' header field not found";
            return false;
        }
        if (request_.call_id.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'Call-ID' header field not found";
            return false;
        }
        if (request_.cseq.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'CSeq' header field not found";
            return false;
        }
        return true;
    }
};


//
// parse_sip_request
//

bool parse_sip_request(
    const ByteRange &bytes,
    SIPRequest &request,
    SIPError &error
) {
    SIPRequestBuilder builder(request);
    SIPParser parser(builder);
    if (!parser.parse(bytes, error))
        return false;
    if (!builder.verify_headers_received(error))
        return false;
    return true;
}


} // namespace telephony
