#ifndef __NITRO_SERIALIZATION_HPP
#define __NITRO_SERIALIZATION_HPP

#include <cassert>
#include <vector>
#include <algorithm>
#include <boost/array.hpp>
#include <boost/fusion/container.hpp>
#include <boost/fusion/algorithm.hpp>

#include <util/IntTypes.hpp>
#include <util/ByteOrder.hpp>
#include <util/ByteRange.hpp>
#include <util/SmallByteRange.hpp>


namespace nitro_hooks {

using namespace util;

//
// Serialization
//

template <typename T>
struct Serialization {
    static bool has_fixed_size() {
        assert(false);
        return false;
    }
    static size_t fixed_size() {
        assert(false);
        return (size_t)-1;
    }
    static size_t size(const T &x) {
        assert(false);
        return (size_t)-1;
    }
    static void write(ByteRange &out, const T &x) {
        assert(false);
    }
    static bool read(ByteRange &in, T &x) {
        assert(false);
        return false;
    }
};

} // namespace nitro_hooks


namespace nitro {

using namespace util;

template <typename T>
static bool serialized_has_fixed_size() {
    return nitro_hooks::Serialization<T>::has_fixed_size();
}

template <typename T>
static size_t serialized_fixed_size() {
    return nitro_hooks::Serialization<T>::fixed_size();
}

template <typename T>
static size_t serialized_size(const T &x) {
    return nitro_hooks::Serialization<T>::size(x);
}

template <typename T>
static void serialize(ByteRange &out, const T &x) {
    nitro_hooks::Serialization<T>::write(out, x);
}

template <typename T>
static bool deserialize(ByteRange &in, T &x) {
    return nitro_hooks::Serialization<T>::read(in, x);
}

template <typename T>
static void deserialize_assert(ByteRange &in, T &x) {
    bool deserialize_result = deserialize(in, x);
    assert(deserialize_result);
}


//
// IntegerSerialization
//

template <typename T>
struct IntegerSerialization {
    static bool has_fixed_size() { return true; }
    static size_t fixed_size() { return sizeof(T); }
    static size_t size(const T &x) { return fixed_size(); }
    static void write(ByteRange &out, const T &x) {
        assert(out.size() >= fixed_size());
        T y = x;
        to_little_endian(y);
        *((T *)out.begin()) = y;
        out.begin() += fixed_size();
    }
    static bool read(ByteRange &in, T &x) {
        if (in.size() < fixed_size())
            return false;
        x = *((T *)in.begin());
        from_little_endian(x);
        in.begin() += fixed_size();
        return true;
    }
};

} // namespace nitro


namespace nitro_hooks {


//
// Serialization - integer types
//

template <>
struct Serialization<uint8_t> : public nitro::IntegerSerialization<uint8_t> {};
template <>
struct Serialization<uint16_t> : public nitro::IntegerSerialization<uint16_t> {};
template <>
struct Serialization<uint32_t> : public nitro::IntegerSerialization<uint32_t> {};
template <>
struct Serialization<uint64_t> : public nitro::IntegerSerialization<uint64_t> {};

template <>
struct Serialization<int8_t> : public nitro::IntegerSerialization<int8_t> {};
template <>
struct Serialization<int16_t> : public nitro::IntegerSerialization<int16_t> {};
template <>
struct Serialization<int32_t> : public nitro::IntegerSerialization<int32_t> {};
template <>
struct Serialization<int64_t> : public nitro::IntegerSerialization<int64_t> {};

//
// NOTE: On Linux, size_t and ptrdiff_t are not separate types (unlike on OS X).
//
#ifndef __linux__
template <>
struct Serialization<size_t> : public nitro::IntegerSerialization<size_t> {};
template <>
struct Serialization<ptrdiff_t> : public nitro::IntegerSerialization<ptrdiff_t> {};
#endif


//
// Serialization - bool
//

template <>
struct Serialization<bool> {
    static bool has_fixed_size() {
        return true;
    }

    static size_t fixed_size() {
        return 1;
    }

    static size_t size(const bool &value) {
        return fixed_size();
    }

    static void write(util::ByteRange &out, const bool &value) {
        uint8_t byte = value ? 1 : 0;
        nitro::serialize(out, byte);
    }

    static bool read(util::ByteRange &in, bool &value) {
        uint8_t byte;
        if (!nitro::deserialize(in, byte)) return false;
        value = bool(byte);
        return true;
    }
};


//
// Serialization - ByteRange
//

template <>
struct Serialization<util::ByteRange> {
    static bool has_fixed_size() {
        return false;
    }

    static size_t fixed_size() {
        assert(false);
        return 0;
    }

    static size_t size(const util::ByteRange &bytes) {
        size_t size = nitro::serialized_fixed_size<uint32_t>();
        size += bytes.size();
        return size;
    }

    static void write(util::ByteRange &out, const util::ByteRange &bytes) {
        uint32_t size = (uint32_t)bytes.size();
        nitro::serialize(out, size);
        assert(out.size() >= size);
        std::copy(bytes.begin(), bytes.end(), out.begin());
        out.begin() += bytes.size();
    }

    static bool read(util::ByteRange &in, util::ByteRange &bytes) {
        uint32_t size;
        if (!nitro::deserialize(in, size))
            return false;
        if (in.size() < size)
            return false;
        bytes = in.subrange_to(size);
        in = in.subrange_from(size);
        return true;
    }
};


//
// Serialization - SmallByteRange
//

template <>
struct Serialization<util::SmallByteRange> {
    static bool has_fixed_size() {
        return false;
    }

    static size_t fixed_size() {
        assert(false);
        return 0;
    }

    static size_t size(const util::SmallByteRange &bytes) {
        size_t size = nitro::serialized_fixed_size<uint8_t>();
        size += bytes.size();
        return size;
    }

    static void write(
        util::ByteRange &out,
        const util::SmallByteRange &bytes
    ) {
        uint8_t size = (uint8_t)bytes.size();
        nitro::serialize(out, size);
        assert(out.size() >= size);
        std::copy(bytes.begin(), bytes.end(), out.begin());
        out.begin() += bytes.size();
    }

    static bool read(util::ByteRange &in, util::SmallByteRange &bytes) {
        uint8_t size;
        if (!nitro::deserialize(in, size))
            return false;
        if (in.size() < size)
            return false;
        bytes = SmallByteRange(in.subrange_to(size));
        in = in.subrange_from(size);
        return true;
    }
};


} // namespace nitro_hooks


namespace nitro {


//
// EnumSerialization
//

template <typename EnumType, int32_t MaxValue>
struct EnumSerialization {
    static bool has_fixed_size() { return true; }
    static size_t fixed_size() { return sizeof(int32_t); }
    static size_t size(const EnumType &) { return fixed_size(); }
    static void write(util::ByteRange &out, const EnumType &x) {
        assert(out.size() >= fixed_size());
        int32_t y = (int32_t)x;
        to_little_endian(y);
        *((int32_t *)out.begin()) = y;
        out.begin() += fixed_size();
    }
    static bool read(util::ByteRange &in, EnumType &x) {
        if (in.size() < fixed_size())
            return false;
        int32_t y = *((int32_t *)in.begin());
        from_little_endian(y);
        if ((y < 0) || (y > MaxValue))
            return false;
        in.begin() += fixed_size();
        x = (EnumType)y;
        return true;
    }
};

} // namespace nitro


namespace nitro_hooks {


//
// Serialization - boost::array
//

template <typename T, std::size_t N>
struct Serialization<boost::array<T, N> > {
    static bool has_fixed_size() {
        return nitro::serialized_has_fixed_size<T>();
    }

    static size_t fixed_size() {
        return N * nitro::serialized_fixed_size<T>();
    }

    static size_t size(const boost::array<T,N> &a) {
        if (has_fixed_size())
            return fixed_size();
        size_t size = 0;
        typename boost::array<T,N>::const_iterator i = a.begin();
        typename boost::array<T,N>::const_iterator end = a.end();
        for (; i != end; ++i)
            size += nitro::serialized_size(*i);
        return size;
    }

    static void write(util::ByteRange &out, const boost::array<T,N> &a) {
        typename boost::array<T,N>::const_iterator i = a.begin();
        typename boost::array<T,N>::const_iterator end = a.end();
        for (; i != end; ++i)
            nitro::serialize(out, *i);
    }

    static bool read(util::ByteRange &in, boost::array<T,N> &a) {
        typename boost::array<T,N>::iterator i = a.begin();
        typename boost::array<T,N>::iterator end = a.end();
        for (; i != end; ++i) {
            if (!nitro::deserialize(in, *i))
                return false;
        }
        return true;
    }
};


//
// Serialization - std::vector
//

template <typename T>
struct Serialization<std::vector<T> > {
    static bool has_fixed_size() {
        return false;
    }

    static size_t fixed_size() {
        assert(false);
        return (size_t)-1;
    }

    static size_t size(const std::vector<T> &v) {
        size_t header = nitro::serialized_fixed_size<uint32_t>();
        if (nitro::serialized_has_fixed_size<T>()) {
            return header + v.size()*nitro::serialized_fixed_size<T>();
        }
        else {
            size_t size = header;
            typename std::vector<T>::const_iterator i = v.begin();
            typename std::vector<T>::const_iterator end = v.end();
            for (; i != end; ++i)
                size += nitro::serialized_size(*i);
            return size;
        }
    }

    static void write(util::ByteRange &out, const std::vector<T> &v) {
        uint32_t n = (uint32_t)v.size();
        nitro::serialize(out, n);
        typename std::vector<T>::const_iterator i = v.begin();
        typename std::vector<T>::const_iterator end = v.end();
        for (; i != end; ++i)
            nitro::serialize(out, *i);
    }

    static bool read(util::ByteRange &in, std::vector<T> &v) {
        uint32_t n;
        if (!nitro::deserialize(in, n))
            return false;
        v.reserve(n);
        v.clear();
        for (uint32_t i = 0; i < n; ++i) {
            v.push_back(T());
            if (!nitro::deserialize(in, v.back()))
                return false;
        }
        return true;
    }
};


} // namespace nitro_hooks


namespace nitro {


//
// StructSerialization
//

struct StructHasFixedSizeF {
    template <typename T>
    bool operator()(T *ptr) const {
        return nitro_hooks::Serialization<T>::has_fixed_size();
    }
};

struct StructFixedSizeF {
    typedef size_t result_type;

    template <typename T>
    size_t operator()(size_t size, T *ptr) const {
        return size + nitro_hooks::Serialization<T>::fixed_size();
    }
};

struct StructSizeF {
    typedef size_t result_type;
   
    template <typename T>
    size_t operator()(size_t size, T *ptr) const {
        return size + nitro_hooks::Serialization<T>::size(*ptr);
    }
};

struct StructWriteF {
    ByteRange &out;
    StructWriteF(ByteRange &out) : out(out) {}

    template <typename T>
    void operator()(T *ptr) const {
        serialize(out, *ptr);
    }
};

struct StructReadF {
    ByteRange &in;
    StructReadF(ByteRange &in) : in(in) {}

    template <typename T>
    bool operator()(T *ptr) const {
        return deserialize(in, *ptr);
    }
};

template <typename T>
struct StructSerialization {
    typedef typename T::MemberLocations MemberLocations;

    static bool has_fixed_size() {
        MemberLocations members;
        return boost::fusion::all(members, StructHasFixedSizeF());
    }

    static size_t fixed_size() {
        MemberLocations members;
        return boost::fusion::accumulate(members, 0, StructFixedSizeF());
    }

    static size_t size(const T &x) {
        T *ptr = (T *)(&x);
        MemberLocations members = ptr->member_locations();
        return boost::fusion::accumulate(members, 0, StructSizeF());
    }

    static void write(util::ByteRange &out, const T &x) {
        T *ptr = (T *)&x;
        MemberLocations members = ptr->member_locations();
        boost::fusion::for_each(members, StructWriteF(out));
    }

    static bool read(util::ByteRange &in, T &x) {
        MemberLocations members = x.member_locations();
        return boost::fusion::all(members, StructReadF(in));
    }
};


} // namespace nitro


#endif
