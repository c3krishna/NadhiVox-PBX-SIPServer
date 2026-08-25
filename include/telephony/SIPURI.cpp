#include <util/Numerals.hpp>
#include <misc/Helpers.hpp>

#include "telephony/SIPURI.hpp"

namespace telephony {

using namespace util::numerals;
using namespace misc;


//
// SIPURI
//

void SIPURI::write_without_display_name(std::ostream &out) const {
    out << scheme << ':';
    if (!user.empty())
        out << user << '@';
    out << host;
    if (port > 0)
        out << ':' << port;
}

void SIPURI::write_with_display_name(std::ostream &out) const {
    if (!display_name.empty())
        out << '"' << display_name << "\" ";
    out << '<';
    write_without_display_name(out);
    out << '>';
}

std::ostream &operator<<(std::ostream &out, const SIPURI &uri) {
    uri.write_with_display_name(out);
    return out;
}


//
// parse_uri
//

static
bool parse_simple_uri(
    const ByteRange &bytes,
    SIPURI &uri,
    SIPError &error
) {
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();

    // ignore any parameters following a ";" or "?" if any.
    end = find_byte(ptr, end, ';');
    end = find_byte(ptr, end, '?');

    uint8_t *scheme_end = find_byte(ptr, end, ':');
    if (scheme_end == end) {
        error.stream(SIP_PARSE_ERROR)
            << "scheme not found in uri: '" << bytes << "'";
        return false;
    }
    ByteRange scheme(ptr, scheme_end);
    ptr = scheme_end + 1;
    
    ByteRange user;
    uint8_t *user_end = find_byte(ptr, end, '@');
    if (user_end != end) {
        user = ByteRange(ptr, user_end);
        ptr = user_end + 1;
    }

    ByteRange host(ptr, end);
    uint16_t port = 0;
    uint8_t *port_delimiter = find_byte(ptr, end, ':');
    if (port_delimiter != end) {
        host.end(port_delimiter);
        const char *port_begin = (char *)(port_delimiter + 1);
        const char *port_end = (char *)end;
        ParseResult result = parse_integer(port_begin, port_end, port);
        if (result != SUCCESS) {
            error.stream(SIP_PARSE_ERROR)
                << "error parsing port in uri ('" << bytes << "')";
            return false;
        }
    }
    ByteRange display_name;
    uri = SIPURI(scheme, user, host, port, display_name);
    return true;
}

static
bool parse_uri_with_display_name(
    const ByteRange &bytes,
    SIPURI &uri,
    SIPError &error
) {
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();
    ptr = skip_whitespace(ptr, end);
    ByteRange uri_range(ptr, end);
    ByteRange display_name;
    uint8_t *angle_begin = find_byte(ptr, end, '<');
//	std::cout<<"\n uri_range: "<<uri_range<<",bytes:"<<bytes;
    if (angle_begin != end) {
        uint8_t *angle_end = find_byte(angle_begin, end, '>');
        if (angle_end == end) {
            error.stream(SIP_PARSE_ERROR)
                << "matching '>' not found in uri: '" << uri_range << "'";
            return false;
        }
        uint8_t *display_name_end = skip_whitespace_at_end(ptr, angle_begin);
        uint8_t *display_name_begin = ptr;
//	std::cout<<"\n !!!!! Display name :"<<display_name_begin<<",End"<<display_name_end;
        if (display_name_begin != display_name_end) {
            uint8_t c = *display_name_begin;
            if (c == '"') {
                if (
                    (display_name_begin + 1 == display_name_end) ||
                    (*(display_name_end - 1) != '"')
                ) {
                    error.stream(SIP_PARSE_ERROR)
                        << "malformed display name in uri: '"
                        << uri_range << "'";
                    return false;
                }
                ++display_name_begin;
                --display_name_end;
            }
            display_name = ByteRange(display_name_begin, display_name_end);
        }
        uri_range = ByteRange(angle_begin + 1, angle_end);
    }
    if (!parse_simple_uri(uri_range, uri, error))
        return false;
    uri.display_name = display_name;
	//std::cout<<"\n\n !!!!!!!!!!!!!!!!!!! Display Name2" <<display_name;
    return true;
}

bool parse_uri(
    const ByteRange &bytes,
    SIPURI &uri,
    SIPError &error
) {
    return parse_uri_with_display_name(bytes, uri, error);
}


//
// SIPTaggedURI - operator<<
//

std::ostream &operator<<(std::ostream &out, const SIPTaggedURI &a) {
    out << a.uri;
    if (!a.tag.empty())
        out << ";tag=" << a.tag;
    return out;
}


//
// parse_tagged_uri
//

bool parse_tagged_uri(
    const ByteRange &bytes,
    SIPTaggedURI &tagged_uri,
    SIPError &error
) {
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();
    uint8_t *uri_end = end;
    const char *tag_prefix = ";tag=";
    uint8_t *tag_marker = find_substring(ptr, end, tag_prefix);
    ByteRange tag;
    if (tag_marker != end) {
        uri_end = tag_marker;
        uint8_t *tag_begin = tag_marker + std::strlen(tag_prefix);
        tag = ByteRange(tag_begin, end);
    }
    ByteRange uri_range(ptr, uri_end);
    if (!parse_uri(uri_range, tagged_uri.uri, error))
        return false;
    tagged_uri.tag = tag;
    return true;
}


} // namespace telephony
