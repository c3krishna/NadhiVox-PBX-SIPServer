#ifndef __UTIL_NUMERALS_HPP
#define __UTIL_NUMERALS_HPP

#include "util/IntTypes.hpp"


namespace util {
namespace numerals {


//
// ParseResult
//

enum ParseResult {
    SUCCESS,
    UNEXPECTED_END,
    INVALID_INPUT,
    OUT_OF_RANGE
};

const char *parse_result_name(ParseResult v);


//
// parse_binary
//

ParseResult parse_binary(const char *&ptr, const char *end, uint8_t &value);
ParseResult parse_binary(const char *&ptr, const char *end, uint16_t &value);
ParseResult parse_binary(const char *&ptr, const char *end, uint32_t &value);
ParseResult parse_binary(const char *&ptr, const char *end, uint64_t &value);

ParseResult parse_binary(const char *&ptr, const char *end, int8_t &value);
ParseResult parse_binary(const char *&ptr, const char *end, int16_t &value);
ParseResult parse_binary(const char *&ptr, const char *end, int32_t &value);
ParseResult parse_binary(const char *&ptr, const char *end, int64_t &value);


//
// parse_octal
//

ParseResult parse_octal(const char *&ptr, const char *end, uint8_t &value);
ParseResult parse_octal(const char *&ptr, const char *end, uint16_t &value);
ParseResult parse_octal(const char *&ptr, const char *end, uint32_t &value);
ParseResult parse_octal(const char *&ptr, const char *end, uint64_t &value);

ParseResult parse_octal(const char *&ptr, const char *end, int8_t &value);
ParseResult parse_octal(const char *&ptr, const char *end, int16_t &value);
ParseResult parse_octal(const char *&ptr, const char *end, int32_t &value);
ParseResult parse_octal(const char *&ptr, const char *end, int64_t &value);


//
// parse_decimal
//

ParseResult parse_decimal(const char *&ptr, const char *end, uint8_t &value);
ParseResult parse_decimal(const char *&ptr, const char *end, uint16_t &value);
ParseResult parse_decimal(const char *&ptr, const char *end, uint32_t &value);
ParseResult parse_decimal(const char *&ptr, const char *end, uint64_t &value);

ParseResult parse_decimal(const char *&ptr, const char *end, int8_t &value);
ParseResult parse_decimal(const char *&ptr, const char *end, int16_t &value);
ParseResult parse_decimal(const char *&ptr, const char *end, int32_t &value);
ParseResult parse_decimal(const char *&ptr, const char *end, int64_t &value);


//
// parse_hexadecimal
//

ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, uint8_t &value
);
ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, uint16_t &value
);
ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, uint32_t &value
);
ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, uint64_t &value
);

ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, int8_t &value
);
ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, int16_t &value
);
ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, int32_t &value
);
ParseResult parse_hexadecimal(
    const char *&ptr, const char *end, int64_t &value
);


//
// parse_integer
//

ParseResult parse_integer(const char *&ptr, const char *end, uint8_t &value);
ParseResult parse_integer(const char *&ptr, const char *end, uint16_t &value);
ParseResult parse_integer(const char *&ptr, const char *end, uint32_t &value);
ParseResult parse_integer(const char *&ptr, const char *end, uint64_t &value);

ParseResult parse_integer(const char *&ptr, const char *end, int8_t &value);
ParseResult parse_integer(const char *&ptr, const char *end, int16_t &value);
ParseResult parse_integer(const char *&ptr, const char *end, int32_t &value);
ParseResult parse_integer(const char *&ptr, const char *end, int64_t &value);


} // namespace numerals
} // namespace linguist

#endif
