#pragma once

// Internal JSON DOM + parser used by Persistence.cpp. Not part of the public
// model API; lives next to its only consumer in src/.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace phree::model::json
{

enum class Type
{
    Null,
    Bool,
    Number,
    String,
    Array,
    Object
};

struct Value
{
    Type type = Type::Null;

    bool boolean = false;

    double number = 0.0;       // Number: always filled
    std::int64_t integer = 0;  // Number: valid only when isInteger
    bool isInteger = false;    // true for integer syntax that fits int64

    std::string text;                              // String
    std::vector<Value> array;                      // Array
    std::vector<std::pair<std::string, Value>> object; // Object, document order

    [[nodiscard]] const Value* find (std::string_view key) const noexcept;
};

/**
    Parses one complete JSON document. Returns nullopt and sets `error` on any
    malformed input: bad syntax, bad escapes, duplicate keys, over-deep
    nesting, trailing garbage, out-of-range numbers. Never throws, no
    undefined behaviour on hostile input.
*/
[[nodiscard]] std::optional<Value> parse (std::string_view document, std::string& error);

/// Escapes text for embedding inside a JSON string (surrounding quotes are
/// not added).
[[nodiscard]] std::string escape (std::string_view raw);

} // namespace phree::model::json
