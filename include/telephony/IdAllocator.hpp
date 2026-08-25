#ifndef __TELEPHONY_ID_ALLOCATOR_HPP
#define __TELEPHONY_ID_ALLOCATOR_HPP

#include <deque>
#include <cassert>
#include <util/IntTypes.hpp>

namespace telephony {

using namespace util;


class IdAllocator {
    std::deque<uint32_t> free_ids_;
    uint32_t free_id_begin_;
    uint32_t free_id_end_;

public :
    IdAllocator(uint32_t id_begin, uint32_t id_end)
        :
        free_id_begin_(id_begin),
        free_id_end_(id_end)
    {
	//std::cout<<"\n Begin:"<<id_begin<<",End:"<<id_end;
        assert(id_begin > 0);
        assert(id_end >= id_begin);
    }

    // 0 mean failure
    uint32_t allocate_id() {
        if (free_ids_.size() > 0) {
            uint32_t id = free_ids_.front();
            free_ids_.pop_front();
            return id;
        }
        if (free_id_begin_ < free_id_end_) {
            uint32_t id = free_id_begin_++;
            return id;
        }
        return 0;
    }

    void deallocate_id(uint32_t id) {
        free_ids_.push_back(id);
    }
};


} // namespace telephony

#endif
