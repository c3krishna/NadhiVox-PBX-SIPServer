#ifndef __NITRO_IO_SERVICE_HPP
#define __NITRO_IO_SERVICE_HPP

#include <boost/asio.hpp>

#include "util/SharedObject.hpp"

namespace nitro {

using namespace util;

class IOService : public SharedObject {
public :
    typedef boost::intrusive_ptr<IOService> Pointer;

private :
    boost::asio::io_service inner_;

public :
    IOService() {}

    boost::asio::io_service &inner() {
        return inner_;
    }

    const boost::asio::io_service &inner() const {
        return inner_;
    }

    void run() {
        inner_.run();
    }

    void stop() {
        inner_.stop();
    }

    bool stopped() {
        return inner_.stopped();
    }
};


} // namespace nitro

#endif
