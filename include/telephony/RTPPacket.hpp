#ifndef __TELEPHONY_RTP_PACKET_HPP
#define __TELEPHONY_RTP_PACKET_HPP

#include <cassert>
#include <util/IntTypes.hpp>
#include <util/ByteRange.hpp>
#include <nitro/Serialization.hpp>


namespace telephony {

using namespace util;
using namespace nitro;


class RTPPacket {
    uint8_t *ptr_;
    size_t capacity_;
    size_t size_;

public :
    RTPPacket(const ByteRange &bytes)
        : ptr_(bytes.begin()), capacity_(bytes.size()), size_(0)
    {}

    RTPPacket(uint8_t *ptr, size_t capacity)
        : ptr_(ptr), capacity_(capacity), size_(0)
    {}

    RTPPacket()
        : ptr_(NULL), capacity_(0), size_(0)
    {}

    size_t capacity() const {
        return capacity_;
    }

    size_t size() const {
        return size_;
    }

    void set_size(size_t size) {
        assert(size <= capacity_);
        size_ = size;
    }

    uint8_t *ptr() const {
        return ptr_;
    }

    ByteRange bytes() const {
        return ByteRange(ptr_, size_);
    }

    uint8_t *ptr8() const {
        return ptr_;
    }

    uint16_t *ptr16() const {
        return (uint16_t *)ptr_;
    }

    uint32_t *ptr32() const {
        return (uint32_t *)ptr_;
    }

    uint8_t version() const {
        return (ptr_[0] >> 6) & 0x3;
    }
    void set_version(uint8_t v) {
        uint8_t b = ptr_[0];
        b &= ~(0x3 << 6);
        b |= (v & 0x3) << 6;
        ptr_[0] = b;
    }

    uint8_t has_padding() const {
        return (ptr_[0] >> 5) & 0x1;
    }
    void set_has_padding(uint8_t v) {
        uint8_t b = ptr_[0];
        b &= ~(1 << 5);
        b |= (v & 1) << 5;
        ptr_[0] = b;
    }

    uint8_t has_header_extension() const {
        return (ptr_[0] >> 4) & 0x1;
    }
    void set_has_header_extension(uint8_t v) {
        uint8_t b = ptr_[0];
        b &= ~(1 << 4);
        b |= (v & 1) << 4;
        ptr_[0] = b;
    }

    uint8_t csrc_count() const {
        return ptr_[0] & 0xF;
    }
    void set_csrc_count(uint8_t v) {
        uint8_t b = ptr_[0];
        b &= ~(0xF << 0);
        b |= (v & 0xF) << 0;
        ptr_[0] = b;
    }

    uint8_t marker() const {
        return (ptr_[1] >> 7) & 0x1;
    }
    void set_marker(uint8_t v) {
        uint8_t b = ptr_[1];
        b &= ~(1 << 7);
        b |= (v & 1) << 7;
        ptr_[1] = b;
    }

    uint8_t payload_type() const {
        return ptr_[1] & 0x7F;
    }
    void set_payload_type(uint8_t v) {
        uint8_t b = ptr_[1];
        b &= ~(0x7F << 0);
        b |= (v & 0x7F) << 0;
        ptr_[1] = b;
    }

    void set_header_word(
        uint8_t version, uint8_t has_padding, uint8_t has_header_extension,
        uint8_t csrc_count, uint8_t marker, uint8_t payload_type
    ) {
        uint8_t b0 =
            ((version & 0x3) << 6) |
            ((has_padding & 0x1) << 5) |
            ((has_header_extension & 0x1) << 4) |
            ((csrc_count & 0xF) << 0);
        uint8_t b1 =
            ((marker & 0x1) << 7) |
            ((payload_type & 0x7F) << 0);
        ptr8()[0] = b0;
        ptr8()[1] = b1;
    }

    uint16_t sequence_number() const {
        uint16_t value = ptr16()[1];
        from_big_endian(value);
        return value;
    }
    void set_sequence_number(uint16_t v) {
        to_big_endian(v);
        ptr16()[1] = v;
    }

    uint32_t timestamp() const {
        uint32_t ts = ptr32()[1];
        from_big_endian(ts);
        return ts;
    }
    void set_timestamp(uint32_t ts) {
        to_big_endian(ts);
        ptr32()[1] = ts;
    }

    uint32_t ssrc_identifier() const {
        uint32_t v = ptr32()[2];
        from_big_endian(v);
        return v;
    }
    void set_ssrc_identifier(uint32_t v) {
        to_big_endian(v);
        ptr32()[2] = v;
    }

    uint8_t *csrc_identifiers_begin() const {
        return ptr_ + 12;
    }

    uint32_t csrc_identifier(int i) const {
        uint8_t *begin = csrc_identifiers_begin();
        uint32_t *begin32 = (uint32_t *)begin;
        uint32_t v = begin32[i];
        from_big_endian(v);
        return v;
    }
    void set_csrc_identifier(int i, uint32_t v) {
        uint8_t *begin = csrc_identifiers_begin();
        uint32_t *begin32 = (uint32_t *)begin;
        to_big_endian(v);
        begin32[i] = v;
    }

    uint8_t *header_extension_begin() const {
        return csrc_identifiers_begin() + 4 * csrc_count();
    }

    uint16_t header_extension_length() const {
        uint8_t *begin = header_extension_begin();
        uint16_t *begin16 = (uint16_t *)begin;
        uint16_t n = begin16[1];
        from_big_endian(n);
        // the value doesn't include the first 32 bits
        // so add that.
        return 4 + n;
    }

    uint8_t padding_size() const {
        if (!has_padding())
            return 0;
        return *(ptr_ + size_ - 1);
    }

    void set_padding_size(uint8_t v) {
        if (v == 0) {
            set_has_padding(0);
        }
        else {
            set_has_padding(1);
            *(ptr_ + size_ - 1) = v;
        }
    }

    uint8_t *payload_begin() const {
        uint8_t *p = header_extension_begin();
        if (has_header_extension())
            p += header_extension_length();
        return p;
    }

    uint8_t *payload_end() const {
        return ptr_ + size_ - padding_size();
    }

    size_t payload_size() const {
        return payload_end() - payload_begin();
    }

    ByteRange payload() const {
        return ByteRange(payload_begin(), payload_end());
    }

    bool is_valid() const {
        size_t n = size();

        if (n < 12)
            return false;
        n -= 12;

        if (n < 4*csrc_count())
            return false;
        n -= 4*csrc_count();

        if (has_header_extension()) {
            if (n < 2)
                return false;
            if (n < header_extension_length())
                return false;
            n -= header_extension_length();
        }

        if (n < padding_size())
            return false;
        n -= padding_size();

        assert(n >= 0);
        assert(n == payload_size());

        return true;
    }
};


} // namespace telephony


#endif
