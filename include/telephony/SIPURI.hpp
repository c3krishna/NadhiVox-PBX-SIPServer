#ifndef __TELEPHONY_SIP_URI_HPP
#define __TELEPHONY_SIP_URI_HPP

#include <iostream>
#include <util/ByteRange.hpp>
#include "telephony/SIPError.hpp"


namespace telephony {

using namespace util;


//
// SIPURI
//

struct SIPURI {
    ByteRange scheme;
    ByteRange user;
    ByteRange host;
    uint16_t port;
    ByteRange display_name;

    SIPURI()
        : port(0)
    {}

    SIPURI(
        const ByteRange &scheme,
        const ByteRange &user,
        const ByteRange &host,
        uint16_t port,
        const ByteRange &display_name
    )
        :
        scheme(scheme), user(user), host(host),
        port(port), display_name(display_name)
    {}

    bool empty() const {
        return scheme.empty() && user.empty() && host.empty();
    }

    void write_without_display_name(std::ostream &out) const;
    void write_with_display_name(std::ostream &out) const;
};

std::ostream &operator<<(std::ostream &out, const SIPURI &uri);


//
// parse_uri
//

bool parse_uri(
    const ByteRange &bytes,
    SIPURI &uri,
    SIPError &error
);


//
// SIPTaggedURI
//


struct SIPTaggedURI {
    SIPURI uri;
    ByteRange tag;

    SIPTaggedURI() {}

    SIPTaggedURI(const SIPURI &uri, const ByteRange &tag)
        : uri(uri), tag(tag)
    {}

    bool empty() const {
        return uri.empty() && tag.empty();
    }
};

std::ostream &operator<<(std::ostream &out, const SIPTaggedURI &a);


//
// parse_tagged_uri
//

bool parse_tagged_uri(
    const ByteRange &bytes,
    SIPTaggedURI &tagged_uri,
    SIPError &error
);


} // namespace telephony

#endif
