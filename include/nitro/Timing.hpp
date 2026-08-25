#ifndef __NITRO_TIME_HPP
#define __NITRO_TIME_HPP

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/asio.hpp>


namespace nitro {


typedef boost::posix_time::ptime Time;
typedef boost::posix_time::time_duration TimeDuration;

class Timing {
public :
    static Time now() {
        return boost::asio::time_traits<Time>::now();
    }

    static TimeDuration microseconds(long x) {
        return boost::posix_time::microseconds(x);
    }

    static TimeDuration milliseconds(long x) {
        return boost::posix_time::milliseconds(x);
    }

    static TimeDuration seconds(long x) {
        return boost::posix_time::seconds(x);
    }

    static TimeDuration minutes(long x) {
        return boost::posix_time::minutes(x);
    }

    static TimeDuration hours(long x) {
        return boost::posix_time::hours(x);
    }
};


} // namespace nitro

#endif
