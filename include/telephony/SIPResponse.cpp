#include <util/Numerals.hpp>
#include <misc/Helpers.hpp>

#include "telephony/SIPResponse.hpp"
#include "telephony/SIPParser.hpp"


namespace telephony {

using namespace util::numerals;
using namespace misc;


//
// SIPResponseBuilder
//


class SIPResponseBuilder : public SIPParserCallback {
    SIPResponse &response_;

public :
    SIPResponseBuilder(SIPResponse &response)
        : response_(response)
    {}

    bool handle_start_line(
        const ByteRange &line, SIPError &error
    ) {
        uint8_t *ptr = line.begin();
        uint8_t *end = line.end();
        ptr = skip_prefix(ptr, end, "SIP/2.0");
        if (ptr == line.begin()) {
            error.stream(SIP_PARSE_ERROR)
                << "invalid response start line: '" << line << "'";
            return false;
        }
        ptr = skip_whitespace(ptr, end);

        uint8_t *code_begin = ptr;
        uint32_t code = 0;
        while ((ptr != end) && is_digit(*ptr)) {
            uint32_t digit = (*ptr - '0');
            code = code*10 + digit;
            ++ptr;
        }
        if (code_begin == ptr) {
            error.stream(SIP_PARSE_ERROR)
                << "invalid response start line: '" << line << "'";
            return false;
        }
        response_.code = code;

        ptr = skip_whitespace(ptr, end);
        response_.reason = ByteRange(ptr, end);

        return true;
    }

    bool handle_header(
        const ByteRange &name,
        const ByteRange &value,
        SIPError &error
    ) {
        if (name == "Via") {
            response_.via = value;
        }
        else if (name == "From") {
            if (!parse_tagged_uri(value, response_.tagged_from, error))
                return false;
        }
        else if (name == "To") {
            if (!parse_tagged_uri(value, response_.tagged_to, error))
                return false;
        }
        else if (name == "Contact") {
            if (!parse_uri(value, response_.contact, error))
                return false;
		response_.contact.display_name = value;
        }
        else if (name == "Call-ID") {
            response_.call_id = value;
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
            response_.cseq = value;
            response_.cseq_value = cseq_value;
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
            response_.content_length = length_value;
        }
        else if (name == "Content-Type") {
            response_.content_type = value;
        }
	else if(name == "WWW-Authenticate")
	{
		response_.authorization = value;
		//std::cout<<"authorization"<<value<<"\n";
	}
	else if(name == "Reason")
	{
		response_.h_reason = value;
		std::cout<<"Header Reason "<<response_.h_reason;
	}
        return true;
    }

    virtual bool handle_body(const ByteRange &body, SIPError &error) {
        if (body.size() != response_.content_length) {
            error.stream(SIP_PARSE_ERROR)
                << "matching content-length header not received: "
                << "body-size=" << body.size() << ", "
                << "content-length=" << response_.content_length;
            return false;
        }
        response_.body = body;
        return true;
    }

    bool verify_headers_received(SIPError &error) {
        if (response_.via.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'Via' header field not found";
            return false;
        }
        if (response_.tagged_from.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'From' header field not found";
            return false;
        }
        if (response_.tagged_to.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'To' header field not found";
            return false;
        }
        if (response_.call_id.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'Call-ID' header field not found";
            return false;
        }
        if (response_.cseq.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "'CSeq' header field not found";
            return false;
        }
        return true;
    }
};

//
// parse_sip_response
//

bool parse_sip_response(
    const ByteRange &bytes,
    SIPResponse &response,
    SIPError &error
) {
    SIPResponseBuilder builder(response);
    SIPParser parser(builder);
    if (!parser.parse(bytes, error))
        return false;
    if (!builder.verify_headers_received(error))
        return false;
    return true;
}


} // namespace telephony
