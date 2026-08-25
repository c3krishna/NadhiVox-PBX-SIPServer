#ifndef __NITRO_RPC_HPP
#define __NITRO_RPC_HPP

#include <util/IntTypes.hpp>
#include <util/ByteRange.hpp>
#include <util/SharedObject.hpp>

namespace nitro {

using namespace util;

//
// RPCMessage
//

class RPCMessage {
    ByteRange bytes_;
    SharedObject::Pointer owner_;

public :
    RPCMessage(const ByteRange &bytes, const SharedObject::Pointer &owner)
        : bytes_(bytes), owner_(owner)
    {
    }

    const ByteRange &bytes() const { return bytes_; }
    const SharedObject::Pointer &owner() const { return owner_; }
};


//
// RPCRequest
//

class RPCRequest : public RPCMessage {
    uint32_t request_id_;
public :
    RPCRequest(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        uint32_t request_id
    )
        : RPCMessage(bytes, owner), request_id_(request_id)
    {}

    uint32_t request_id() const { return request_id_; }
};


//
// RPCResponse
//

class RPCResponse : public RPCMessage {
    uint32_t request_id_;
public :
    RPCResponse(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        uint32_t request_id
    )
        : RPCMessage(bytes, owner), request_id_(request_id)
    {}

    uint32_t request_id() const { return request_id_; }
};


} // namespace nitro

#endif
