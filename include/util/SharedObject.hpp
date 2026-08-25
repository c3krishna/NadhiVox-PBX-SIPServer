#ifndef __UTIL_SHARED_OBJECT_HPP
#define __UTIL_SHARED_OBJECT_HPP

#include <boost/intrusive_ptr.hpp>
#include <boost/noncopyable.hpp>
// #include <boost/atomic.hpp>


namespace util {


//
// SharedObject
//

class SharedObject : boost::noncopyable {
public :
    typedef boost::intrusive_ptr<SharedObject> Pointer;

private :
    int ref_count_;

protected :
    SharedObject()
        : ref_count_(0)
    {}

    virtual ~SharedObject() {}

    virtual void shared_object_release() {
        delete this;
    }

public :
    int shared_object_ref_count() const {
        return ref_count_;
    }

    friend void intrusive_ptr_add_ref(SharedObject *p) {
        assert(p);
        ++(p->ref_count_);
    }

    friend void intrusive_ptr_release(SharedObject *p) {
        assert(p);
        if (--(p->ref_count_) == 0)
            p->shared_object_release();
    }
};


//
// ThreadSafeSharedObject
//

/*
class ThreadSafeSharedObject : boost::noncopyable {
public :
    typedef boost::intrusive_ptr<ThreadSafeSharedObject> Pointer;

private :
    boost::atomic<int> ref_count_;

protected :
    ThreadSafeSharedObject()
        : ref_count_(0)
    {}

    virtual ~ThreadSafeSharedObject() {}

public :
    friend void intrusive_ptr_add_ref(ThreadSafeSharedObject *p) {
        assert(p);
        p->ref_count_.fetch_add(1, boost::memory_order_relaxed);
    }

    friend void intrusive_ptr_release(ThreadSafeSharedObject *p) {
        assert(p);
        int previous = p->ref_count_.fetch_sub(1, boost::memory_order_release);
        if (previous == 1) {
            boost::atomic_thread_fence(boost::memory_order_acquire);
            delete p;
        }
    }
};
*/

} // namespace util

#endif
