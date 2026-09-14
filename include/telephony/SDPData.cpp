#include <util/Numerals.hpp>
#include <misc/Helpers.hpp>
#include <string>
#include <cctype>

#include "telephony/SDPData.hpp"

namespace telephony {

using namespace util::numerals;
using namespace misc;


//
// parse_sdp_connection_parameter
//

static
bool parse_sdp_connection_parameter(
    const ByteRange &bytes,
    SDPData &sdp_data,
    SIPError &error
) {
    uint8_t *begin = bytes.begin();
    uint8_t *end = bytes.end();
    uint8_t *ptr = skip_prefix(begin, end, "IN IP4 ");
    if (ptr == begin) {
        error.stream(SIP_PARSE_ERROR)
            << "invalid SDP connection parameter: '"
            << bytes << "'";
        return false;
    }

    ByteRange ip_bytes(ptr, end);

    bool result = IPAddress::parse_string(
        ip_bytes, sdp_data.media_ip_address
    );
    if (!result) {
        error.stream(SIP_PARSE_ERROR)
            << "invalid SDP connection ip address: '" << ip_bytes << "'";
        return false;
    }

    return true;
}


//
// parse_sdp_media_parameter_part
//

static
bool parse_sdp_media_parameter_part(
    int i,
    const ByteRange &bytes,
    SDPData &sdp_data
) {
    if (i == 0) {
        return bytes == "audio";
    }
    else if (i == 1) {
        const char *port_begin = (char *)bytes.begin();
        const char *port_end = (char *)bytes.end();
        ParseResult result = parse_integer(
            port_begin, port_end, sdp_data.media_port
        );
        return result == SUCCESS;
    }
    else if (i == 2) {
        return bytes == "RTP/AVP";
    }
    else { // i >= 3
        const char *value_begin = (char *)bytes.begin();
        const char *value_end = (char *)bytes.end();
        uint32_t value;
        ParseResult result = parse_integer(
            value_begin, value_end, value
        );
        if (result != SUCCESS)
            return false;
        if (value == 0)
            sdp_data.is_pcmu_supported = true;
        else if (value == 8)
            sdp_data.is_pcma_supported = true;
        else if (value == 9)
            sdp_data.is_g722_supported = true;
        else if (value == 111)
            sdp_data.is_opus_supported = true;
        return true;
    }
}


//
// parse_sdp_media_parameter
//

static
bool parse_sdp_media_parameter(
    const ByteRange &bytes,
    SDPData &sdp_data,
    SIPError &error
) {
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();
    int part_count = 0;
    if (ptr == end) {
        error.stream(SIP_PARSE_ERROR) << "SDP media parameter is empty";
        return false;
    }

    while (true) {
        uint8_t *part_end = find_byte(ptr, end, ' ');
        bool result = parse_sdp_media_parameter_part(
            part_count,
            ByteRange(ptr, part_end),
            sdp_data
        );
        if (!result) {
            error.stream(SIP_PARSE_ERROR)
                << "invalid SDP media parameter: '" << bytes << "'";
            return false;
        }
        ++part_count;
        if (part_end == end)
            break;
        ptr = part_end + 1;
    }

    if (part_count <= 3) {
        error.stream(SIP_PARSE_ERROR)
            << "invalid SDP media parameter: '" << bytes << "'";
        return false;
    }

    return true;
}


//
// parse_sdp_data
//

bool parse_sdp_data(
    const ByteRange &bytes,
    SDPData &sdp_data,
    SIPError &error
) {
    uint8_t *ptr = bytes.begin();
    uint8_t *end = bytes.end();

    bool c_received = false;
    bool m_received = false;
    sdp_data.is_pcmu_supported = false;
    sdp_data.is_pcma_supported = false;
    sdp_data.is_g722_supported = false;
    sdp_data.is_opus_supported = false;
    sdp_data.is_amr_supported = false;
    sdp_data.is_amrwb_supported = false;

    while (ptr != end) {
        uint8_t *param_begin = ptr;
        uint8_t *param_end = find_crlf(ptr, end);
        if (param_end == end) {
            error.stream(SIP_PARSE_ERROR)
                << "terminating CRLF not found in SDP parameter";
            return false;
        }
        ptr = param_end + 2;

        uint8_t *name_begin = param_begin;
        uint8_t *name_end = find_byte(name_begin, param_end, '=');
        if ((name_end == param_end) || (name_end - name_begin != 1)) {
            error.stream(SIP_PARSE_ERROR)
                << "invalid SDP parameter: '"
                << ByteRange(param_begin, param_end) << "'";
            return false;
        }

        uint8_t name = *name_begin;
        ByteRange value_bytes(name_end+1, param_end);

        if (name == 'c') {
            c_received = true;
            if (!parse_sdp_connection_parameter(value_bytes, sdp_data, error))
                return false;
        }
        else if (name == 'm') {
            m_received = true;
            if (!parse_sdp_media_parameter(value_bytes, sdp_data, error))
                return false;
        }
        else if (name == 'a') {
            std::string a((const char *)value_bytes.begin(), value_bytes.size());
            if (a.size() >= 7 && a.compare(0, 7, "rtpmap:") == 0) {
                std::string body = a.substr(7);
                for (size_t i = 0; i < body.size(); ++i)
                    body[i] = (char)tolower((unsigned char)body[i]);
                if (body.find("opus") != std::string::npos)
                    sdp_data.is_opus_supported = true;
                if (body.find("amr-wb") != std::string::npos)
                    sdp_data.is_amrwb_supported = true;
                else if (body.find("amr/") != std::string::npos)
                    sdp_data.is_amr_supported = true;
            }
        }
    }

    if (!c_received) {
        error.stream(SIP_PARSE_ERROR)
            << "SDP connection info (ip address) not received";
        return false;
    }

    if (!m_received) {
        error.stream(SIP_PARSE_ERROR)
            << "SDP media info (port, codecs) not received";
        return false;
    }

    return true;
}


} // namespace telephony
