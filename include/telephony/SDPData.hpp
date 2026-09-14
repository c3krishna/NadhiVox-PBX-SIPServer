#ifndef __TELEPHONY_SDP_DATA_HPP
#define __TELEPHONY_SDP_DATA_HPP

#include <util/ByteRange.hpp>
#include <nitro/IPAddress.hpp>
#include "telephony/SIPError.hpp"

namespace telephony {

using namespace util;
using namespace nitro;


//
// SDPData
//

struct SDPData {
    IPAddress media_ip_address;
    uint16_t media_port;
    bool is_pcmu_supported;
    bool is_pcma_supported;
    bool is_g722_supported;
    bool is_opus_supported;
    bool is_amr_supported;
    bool is_amrwb_supported;
};


//
// parse_sdp_data
//

bool parse_sdp_data(
    const ByteRange &bytes,
    SDPData &sdp_data,
    SIPError &error
);


} // namespace telephony

#endif
