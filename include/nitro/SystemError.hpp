#ifndef __NITRO_SYSTEM_ERROR_HPP
#define __NITRO_SYSTEM_ERROR_HPP

#include <boost/system/error_code.hpp>
#include <boost/asio/error.hpp>


namespace nitro {


class SystemError {
    boost::system::error_code inner_;

public :
    SystemError() {}

    SystemError(const boost::system::error_code &inner)
        : inner_(inner)
    {}

    boost::system::error_code &inner() {
        return inner_;
    }

    const boost::system::error_code &inner() const {
        return inner_;
    }

    void clear() { inner_.clear(); }

    std::string message() const {
        return inner_.message();
    }

    typedef void (*unspecified_bool_type)();
    static void unspecified_bool_true() {}

    operator unspecified_bool_type() const {
        return inner_ ? unspecified_bool_true : 0;
    }

    bool operator!() const {
        return !inner_;
    }

    bool operator==(const SystemError &other) const {
        return inner_ == other.inner_;
    }

    bool operator<(const SystemError &other) const {
        return inner_ < other.inner_;
    }

    bool is_eof() const {
        return inner_ == boost::asio::error::eof;
    }

    static SystemError eof() {
        boost::system::error_code ec = boost::asio::error::make_error_code(
            boost::asio::error::eof
        );
        return SystemError(ec);
    }

    static SystemError message_size() {
        boost::system::error_code ec = boost::asio::error::make_error_code(
            boost::asio::error::message_size
        );
        return SystemError(ec);
    }

    static SystemError bad_message() {
        boost::system::error_code ec = boost::system::errc::make_error_code(
            boost::system::errc::bad_message
        );
        return SystemError(ec);
    }

    static SystemError timed_out() {
        boost::system::error_code ec = boost::system::errc::make_error_code(
            boost::system::errc::timed_out
        );
        return SystemError(ec);
    }
};


} // namespace nitro

#endif
