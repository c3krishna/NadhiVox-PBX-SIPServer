#ifndef __NITRO_TIMER_HPP
#define __NITRO_TIMER_HPP

#include <cassert>
#include <boost/function.hpp>
#include <boost/bind.hpp>
#include <boost/asio.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>

#include <util/SharedObject.hpp>
#include "nitro/SystemError.hpp"
#include "nitro/IOService.hpp"
#include "nitro/Timing.hpp"

namespace nitro {

using namespace util;


class Timer : public SharedObject {
public :
    typedef boost::intrusive_ptr<Timer> Pointer;
    typedef boost::function<void ()> TimerHandler;

private :
    boost::asio::deadline_timer inner_;
    int cancel_count_;

public :
    Timer(const IOService::Pointer &io_service)
        :
        inner_(io_service->inner()),
        cancel_count_(0)
    {}

    Timer(
        const IOService::Pointer &io_service,
        const TimeDuration &duration
    )
        :
        inner_(io_service->inner(), duration),
        cancel_count_(0)
    {}

    Timer(
        const IOService::Pointer &io_service,
        const Time &time
    )
        :
        inner_(io_service->inner(), time),
        cancel_count_(0)
    {}

    Time expires_at() const {
        return inner_.expires_at();
    }

    void expires_at(const Time &t) {
        inner_.expires_at(t);
    }

    void expires_from_now(const TimeDuration &duration) {
        inner_.expires_from_now(duration);
    }

    void wait(const TimerHandler &handler) {
        intrusive_ptr_add_ref(this);
        inner_.async_wait(boost::bind(
            &Timer::handle_timer,
            this,
            boost::asio::placeholders::error,
            handler
        ));
    }

    void cancel() {
        boost::system::error_code e;
        inner_.cancel(e);
        cancel_count_ += 1;
    }

private :
    void handle_timer(
        const boost::system::error_code &error,
        const TimerHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (cancel_count_ > 0) {
            --cancel_count_;
            return;
        }
        if (error == boost::asio::error::operation_aborted)
            return;
        handler();
    }
};


} // namespace nitro

#endif
