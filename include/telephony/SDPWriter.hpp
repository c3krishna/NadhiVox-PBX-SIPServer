#ifndef __TELEPHONY_SDP_WRITER_HPP
#define __TELEPHONY_SDP_WRITER_HPP

#include "telephony/BaseWriter.hpp"
#include "telephony/AdvertisedAddress.hpp"

namespace telephony {


//
// SDPWriter
//

class SDPWriter : public BaseWriter {
    bool initial_param_;

public :
    SDPWriter(std::ostream &out)
        : BaseWriter(out), initial_param_(false)
    {}

    SDPWriter &begin(char name) {
        out() << name << '=';
        initial_param_ = true;
        return *this;
    }

    SDPWriter &param(const ByteRange &bytes) {
        if (!initial_param_)
            write_space();
        initial_param_ = false;
        write_bytes(bytes);
        return *this;
    }

    SDPWriter &param(const char *s) {
        if (!initial_param_)
            write_space();
        initial_param_ = false;
        write_string(s);
        return *this;
    }

    SDPWriter &param(int x) {
        if (!initial_param_)
            write_space();
        initial_param_ = false;
        out() << x;
        return *this;
    }
    SDPWriter &param_without_space(int x) {
        out() << x;
        return *this;
    }

    SDPWriter &param(uint32_t x) {
        if (!initial_param_)
            write_space();
        initial_param_ = false;
        out() << x;
        return *this;
    }
    SDPWriter &param(uint64_t x) {
        if (!initial_param_)
            write_space();
        initial_param_ = false;
        out() << x;
        return *this;
    }

    SDPWriter &param(const IPAddress &ip_address) {
        if (!initial_param_)
            write_space();
        initial_param_ = false;
        out() << advertise(ip_address);   // public_ip under 1:1 NAT
        return *this;
    }

    void end() {
        write_crlf();
    }
};


} // namespace telephony

#endif
