#include <misc/Helpers.hpp>

#include "telephony/SIPParser.hpp"

namespace telephony {

using namespace misc;


bool SIPParser::parse(const ByteRange &bytes, SIPError &error) {
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();
    
    uint8_t *start_line_end = find_crlf(ptr, end);
    if (start_line_end == end) {
        error.stream(SIP_PARSE_ERROR) << "error parsing start line";
        return false;
    }
    ByteRange start_line(ptr, start_line_end);
    if (!callback_->handle_start_line(start_line, error))
        return false;
    ptr = start_line_end + 2;

    // parse headers

    while (true) {
        uint8_t *header_end = find_crlf(ptr, end);
	while( (header_end != end) && (*(header_end+2) == '\t') )
	{
        	header_end = find_crlf(header_end+2, end);
	}
        if (header_end == end) {
            error.stream(SIP_PARSE_ERROR) << "error parsing header";
            return false;
        }
        if (ptr == header_end) {
            // empty header means end of headers
            ptr += 2;
            break;
        }
        uint8_t *header_name_end = find_byte(ptr, header_end, ':');
        if (header_name_end == header_end) {
            error.stream(SIP_PARSE_ERROR)
                << "error parsing header name in header: '"
                << ByteRange(ptr, header_end) << "'";
            return false;
        }
        ByteRange header_name(ptr, header_name_end);
        ptr = skip_whitespace(header_name_end + 1, header_end);
        ByteRange header_value(ptr, header_end);
        if (!callback_->handle_header(header_name, header_value, error))
            return false;
        ptr = header_end + 2;
    }

    if (!callback_->handle_body(ByteRange(ptr, end), error))
        return false;

    return true;
}


} // namespace telephony
