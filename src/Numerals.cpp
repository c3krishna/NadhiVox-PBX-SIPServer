#include <cassert>
#include <limits>

#include "util/Numerals.hpp"

namespace util {
namespace numerals {


//
// parse_result_name
//

const char *parse_result_name(ParseResult v) {
    switch (v) {
    case SUCCESS :
        return "SUCCESS";
    case UNEXPECTED_END :
        return "UNEXPECTED_END";
    case INVALID_INPUT :
        return "INVALID_INPUT";
    case OUT_OF_RANGE :
        return "OUT_OF_RANGE";
    default :
        assert(false);
        return NULL;
    }
}


//
// ParseDigit
//

template <int Base>
class ParseDigit {
public :
    bool operator()(char c, int &result) {
        assert(false);
        return false;
    }
};

template <>
class ParseDigit<2> {
public :
    bool operator()(char c, int &result) {
        switch (c) {
        case '0' :
            result = 0;
            return true;
        case '1' :
            result = 1;
            return true;
        default :
            return false;
        }
    }
};

template <>
class ParseDigit<8> {
public :
    bool operator()(char c, int &result) {
        if ((c >= '0') && (c <= '7')) {
            result = c - '0';
            return true;
        }
        return false;
    }
};

template <>
class ParseDigit<10> {
public :
    bool operator()(char c, int &result) {
        if ((c >= '0') && (c <= '9')) {
            result = c - '0';
            return true;
        }
        return false;
    }
};

template <>
class ParseDigit<16> {
public :
    bool operator()(char c, int &result) {
        if ((c >= '0') && (c <= '9')) {
            result = c - '0';
            return true;
        }
        if ((c >= 'a') && (c <= 'f')) {
            result = (c - 'a') + 10;
            return true;
        }
        if ((c >= 'A') && (c <= 'F')) {
            result = (c - 'A') + 10;
            return true;
        }
        return false;
    }
};


//
// parse_positive_integer_no_sign
// parse_negative_integer_no_sign
//

template <typename IntType, int Base>
ParseResult parse_positive_integer_no_sign(
    const char *&ptr, const char *end, IntType &value
) {
    IntType v = 0;

    const char *p = ptr;

    if (p == end)
        return UNEXPECTED_END;

    IntType max_value = std::numeric_limits<IntType>::max();
    IntType max_value_by_base = max_value / Base;
    IntType max_value_last_digit = max_value - (max_value_by_base * Base);

    ParseDigit<Base> parse_digit;

    for (; p != end; ++p) {
        int digit;
        if (!parse_digit(*p, digit)) {
            if (ptr == p)
                return INVALID_INPUT;
            break;
        }
        if (v > max_value_by_base) {
            ptr = p;
            return OUT_OF_RANGE;
        }
        if ((v == max_value_by_base) && (digit > (int)max_value_last_digit)) {
            ptr = p;
            return OUT_OF_RANGE;
        }
        v = v*Base + digit;
    }
    ptr = p;
    value = v;
    return SUCCESS;
}

template <typename IntType, int Base>
ParseResult parse_negative_integer_no_sign(
    const char *&ptr, const char *end, IntType &value
) {
    IntType v = 0;

    const char *p = ptr;

    if (p == end)
        return UNEXPECTED_END;

    IntType min_value = std::numeric_limits<IntType>::min();
    IntType min_value_by_base = min_value / Base;
    IntType min_value_last_digit = (min_value_by_base * Base) - min_value;

    ParseDigit<Base> parse_digit;

    for (; p != end; ++p) {
        int digit;
        if (!parse_digit(*p, digit)) {
            if (ptr == p)
                return INVALID_INPUT;
            break;
        }
        if (v < min_value_by_base) {
            ptr = p;
            return OUT_OF_RANGE;
        }
        if ((v == min_value_by_base) && (digit > (int)min_value_last_digit)) {
            ptr = p;
            return OUT_OF_RANGE;
        }
        v = v*Base - digit;
    }
    ptr = p;
    value = v;
    return SUCCESS;
}


//
// parse_unsigned, parse_signed
//

template <typename IntType, int Base>
ParseResult parse_unsigned(const char *&ptr, const char *end, IntType &value) {
    if (ptr == end)
        return UNEXPECTED_END;
    if (*ptr == '+')
        ++ptr;
    return parse_positive_integer_no_sign<IntType, Base>(ptr, end, value);
}

template <typename IntType, int Base>
ParseResult parse_signed(const char *&ptr, const char *end, IntType &value) {
    if (ptr == end)
        return UNEXPECTED_END;
    switch (*ptr) {
    case '-' :
        ++ptr;
        return parse_negative_integer_no_sign<IntType, Base>(ptr, end, value);
    case '+' :
        ++ptr;
        return parse_positive_integer_no_sign<IntType, Base>(ptr, end, value);
    default :
        return parse_positive_integer_no_sign<IntType, Base>(ptr, end, value);
    }
}


//
// parse_binary
//

ParseResult parse_binary(const char *&ptr, const char *end, uint8_t &value) {
    return parse_unsigned<uint8_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, uint16_t &value) {
    return parse_unsigned<uint16_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, uint32_t &value) {
    return parse_unsigned<uint32_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, uint64_t &value) {
    return parse_unsigned<uint64_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, int8_t &value) {
    return parse_signed<int8_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, int16_t &value) {
    return parse_signed<int16_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, int32_t &value) {
    return parse_signed<int32_t, 2>(ptr, end, value);
}

ParseResult parse_binary(const char *&ptr, const char *end, int64_t &value) {
    return parse_signed<int64_t, 2>(ptr, end, value);
}


//
// parse_octal
//

ParseResult parse_octal(const char *&ptr, const char *end, uint8_t &value) {
    return parse_unsigned<uint8_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, uint16_t &value) {
    return parse_unsigned<uint16_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, uint32_t &value) {
    return parse_unsigned<uint32_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, uint64_t &value) {
    return parse_unsigned<uint64_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, int8_t &value) {
    return parse_signed<int8_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, int16_t &value) {
    return parse_signed<int16_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, int32_t &value) {
    return parse_signed<int32_t, 8>(ptr, end, value);
}

ParseResult parse_octal(const char *&ptr, const char *end, int64_t &value) {
    return parse_signed<int64_t, 8>(ptr, end, value);
}


//
// parse_decimal
//

ParseResult parse_decimal(const char *&ptr, const char *end, uint8_t &value) {
    return parse_unsigned<uint8_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, uint16_t &value) {
    return parse_unsigned<uint16_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, uint32_t &value) {
    return parse_unsigned<uint32_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, uint64_t &value) {
    return parse_unsigned<uint64_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, int8_t &value) {
    return parse_signed<int8_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, int16_t &value) {
    return parse_signed<int16_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, int32_t &value) {
    return parse_signed<int32_t, 10>(ptr, end, value);
}

ParseResult parse_decimal(const char *&ptr, const char *end, int64_t &value) {
    return parse_signed<int64_t, 10>(ptr, end, value);
}


//
// parse_hexadecimal
//

ParseResult parse_hexadecimal(const char *&ptr, const char *end, uint8_t &value) {
    return parse_unsigned<uint8_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, uint16_t &value) {
    return parse_unsigned<uint16_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, uint32_t &value) {
    return parse_unsigned<uint32_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, uint64_t &value) {
    return parse_unsigned<uint64_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, int8_t &value) {
    return parse_signed<int8_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, int16_t &value) {
    return parse_signed<int16_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, int32_t &value) {
    return parse_signed<int32_t, 16>(ptr, end, value);
}

ParseResult parse_hexadecimal(const char *&ptr, const char *end, int64_t &value) {
    return parse_signed<int64_t, 16>(ptr, end, value);
}


//
// parse_integer_generic
//

template <typename IntType, int Base>
ParseResult parse_integer_helper(
    bool negative,
    const char *&ptr, const char *end, IntType &value
) {
    if (!negative)
        return parse_positive_integer_no_sign<IntType, Base>(ptr, end, value);
    else
        return parse_negative_integer_no_sign<IntType, Base>(ptr, end, value);
}

template <typename IntType>
ParseResult parse_integer_generic(
    const char *&ptr, const char *end, IntType &value
) {
    if (ptr == end)
        return UNEXPECTED_END;

    bool negative = false;
    switch (*ptr) {
    case '+' :
        ++ptr;
        break;
    case '-' :
        negative = true;
        ++ptr;
        break;
    default :
        break;
    }

    if (ptr == end)
        return UNEXPECTED_END;

    if ((ptr[0] == '0') && (ptr+1 != end)) {
        if (ptr[1] == 'x') {
            ptr += 2;
            return parse_integer_helper<IntType, 16>(negative, ptr, end, value);
        }
        else if (ptr[1] == 'b') {
            ptr += 2;
            return parse_integer_helper<IntType, 2>(negative, ptr, end, value);
        }
        else {
            ptr += 1;
            return parse_integer_helper<IntType, 8>(negative, ptr, end, value);
        }
    }
    else {
        return parse_integer_helper<IntType, 10>(negative, ptr, end, value);
    }
}


//
// parse_integer
//

ParseResult parse_integer(const char *&ptr, const char *end, uint8_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, uint16_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, uint32_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, uint64_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, int8_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, int16_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, int32_t &value) {
    return parse_integer_generic(ptr, end, value);
}

ParseResult parse_integer(const char *&ptr, const char *end, int64_t &value) {
    return parse_integer_generic(ptr, end, value);
}



} // namespace numerals
} // namespace linguist
