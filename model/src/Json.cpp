#include "Json.h"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace phree::model::json
{

namespace
{

/// Hard cap on nesting so hostile documents ("[[[[[...") cannot exhaust the
/// stack. Our own schema never nests deeper than 3.
constexpr int maxNestingDepth = 64;

class Parser
{
public:
    explicit Parser (std::string_view text) noexcept
        : text_ (text)
    {
    }

    std::optional<Value> run (std::string& error)
    {
        skipWs();

        Value root;
        if (! parseValue (root, 0, error))
            return std::nullopt;

        skipWs();
        if (! eof())
        {
            fail (error, "trailing characters after document");
            return std::nullopt;
        }

        return root;
    }

private:
    [[nodiscard]] bool eof() const noexcept { return pos_ >= text_.size(); }
    [[nodiscard]] char peek() const noexcept { return text_[pos_]; }

    bool fail (std::string& error, const char* what)
    {
        error = "offset " + std::to_string (pos_) + ": " + what;
        return false;
    }

    void skipWs() noexcept
    {
        while (! eof())
        {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                ++pos_;
            else
                break;
        }
    }

    bool parseValue (Value& out, int depth, std::string& error)
    {
        if (depth > maxNestingDepth)
            return fail (error, "nesting too deep");

        if (eof())
            return fail (error, "unexpected end of document");

        switch (peek())
        {
            case '{': return parseObject (out, depth, error);
            case '[': return parseArray  (out, depth, error);

            case '"':
                out.type = Type::String;
                return parseString (out.text, error);

            case 't':
                if (text_.substr (pos_, 4) != "true")
                    return fail (error, "invalid literal");
                pos_ += 4;
                out.type = Type::Bool;
                out.boolean = true;
                return true;

            case 'f':
                if (text_.substr (pos_, 5) != "false")
                    return fail (error, "invalid literal");
                pos_ += 5;
                out.type = Type::Bool;
                out.boolean = false;
                return true;

            case 'n':
                if (text_.substr (pos_, 4) != "null")
                    return fail (error, "invalid literal");
                pos_ += 4;
                out.type = Type::Null;
                return true;

            default:
                return parseNumber (out, error);
        }
    }

    bool parseObject (Value& out, int depth, std::string& error)
    {
        ++pos_; // consume '{'
        out.type = Type::Object;

        skipWs();
        if (! eof() && peek() == '}')
        {
            ++pos_;
            return true;
        }

        for (;;)
        {
            skipWs();
            if (eof() || peek() != '"')
                return fail (error, "expected object key");

            std::string key;
            if (! parseString (key, error))
                return false;

            for (const auto& [existing, unused] : out.object)
            {
                (void) unused;
                if (existing == key)
                    return fail (error, "duplicate key");
            }

            skipWs();
            if (eof() || peek() != ':')
                return fail (error, "expected ':'");
            ++pos_;

            skipWs();
            Value member;
            if (! parseValue (member, depth + 1, error))
                return false;
            out.object.emplace_back (std::move (key), std::move (member));

            skipWs();
            if (eof())
                return fail (error, "unexpected end of object");

            if (peek() == ',')
            {
                ++pos_;
                continue;
            }
            if (peek() == '}')
            {
                ++pos_;
                return true;
            }
            return fail (error, "expected ',' or '}'");
        }
    }

    bool parseArray (Value& out, int depth, std::string& error)
    {
        ++pos_; // consume '['
        out.type = Type::Array;

        skipWs();
        if (! eof() && peek() == ']')
        {
            ++pos_;
            return true;
        }

        for (;;)
        {
            skipWs();
            Value element;
            if (! parseValue (element, depth + 1, error))
                return false;
            out.array.push_back (std::move (element));

            skipWs();
            if (eof())
                return fail (error, "unexpected end of array");

            if (peek() == ',')
            {
                ++pos_;
                continue;
            }
            if (peek() == ']')
            {
                ++pos_;
                return true;
            }
            return fail (error, "expected ',' or ']'");
        }
    }

    bool parseString (std::string& out, std::string& error)
    {
        ++pos_; // consume opening quote
        out.clear();

        for (;;)
        {
            if (eof())
                return fail (error, "unterminated string");

            const auto c = static_cast<unsigned char> (peek());

            if (c == '"')
            {
                ++pos_;
                return true;
            }

            if (c < 0x20)
                return fail (error, "unescaped control character in string");

            if (c != '\\')
            {
                out.push_back (static_cast<char> (c));
                ++pos_;
                continue;
            }

            ++pos_; // consume backslash
            if (eof())
                return fail (error, "unterminated escape sequence");

            const char e = text_[pos_++];
            switch (e)
            {
                case '"':  out.push_back ('"');  break;
                case '\\': out.push_back ('\\'); break;
                case '/':  out.push_back ('/');  break;
                case 'b':  out.push_back ('\b'); break;
                case 'f':  out.push_back ('\f'); break;
                case 'n':  out.push_back ('\n'); break;
                case 'r':  out.push_back ('\r'); break;
                case 't':  out.push_back ('\t'); break;

                case 'u':
                {
                    std::uint32_t codePoint = 0;
                    if (! readHex4 (codePoint, error))
                        return false;

                    if (codePoint >= 0xD800 && codePoint <= 0xDBFF)
                    {
                        // high surrogate — a low surrogate must follow
                        if (pos_ + 1 >= text_.size()
                            || text_[pos_] != '\\' || text_[pos_ + 1] != 'u')
                            return fail (error, "high surrogate not followed by \\u");
                        pos_ += 2;

                        std::uint32_t low = 0;
                        if (! readHex4 (low, error))
                            return false;
                        if (low < 0xDC00 || low > 0xDFFF)
                            return fail (error, "invalid low surrogate");

                        codePoint = 0x10000u + ((codePoint - 0xD800u) << 10) + (low - 0xDC00u);
                    }
                    else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF)
                    {
                        return fail (error, "unpaired low surrogate");
                    }

                    appendUtf8 (out, codePoint);
                    break;
                }

                default:
                    return fail (error, "invalid escape sequence");
            }
        }
    }

    bool readHex4 (std::uint32_t& out, std::string& error)
    {
        if (pos_ + 4 > text_.size())
            return fail (error, "truncated \\u escape");

        out = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char h = text_[pos_++];
            out <<= 4;
            if (h >= '0' && h <= '9')      out |= static_cast<std::uint32_t> (h - '0');
            else if (h >= 'a' && h <= 'f') out |= static_cast<std::uint32_t> (h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') out |= static_cast<std::uint32_t> (h - 'A' + 10);
            else return fail (error, "invalid hex digit in \\u escape");
        }
        return true;
    }

    static void appendUtf8 (std::string& out, std::uint32_t codePoint)
    {
        if (codePoint < 0x80)
        {
            out.push_back (static_cast<char> (codePoint));
        }
        else if (codePoint < 0x800)
        {
            out.push_back (static_cast<char> (0xC0 | (codePoint >> 6)));
            out.push_back (static_cast<char> (0x80 | (codePoint & 0x3F)));
        }
        else if (codePoint < 0x10000)
        {
            out.push_back (static_cast<char> (0xE0 | (codePoint >> 12)));
            out.push_back (static_cast<char> (0x80 | ((codePoint >> 6) & 0x3F)));
            out.push_back (static_cast<char> (0x80 | (codePoint & 0x3F)));
        }
        else
        {
            out.push_back (static_cast<char> (0xF0 | (codePoint >> 18)));
            out.push_back (static_cast<char> (0x80 | ((codePoint >> 12) & 0x3F)));
            out.push_back (static_cast<char> (0x80 | ((codePoint >> 6) & 0x3F)));
            out.push_back (static_cast<char> (0x80 | (codePoint & 0x3F)));
        }
    }

    bool parseNumber (Value& out, std::string& error)
    {
        const std::size_t begin = pos_;

        if (! eof() && peek() == '-')
            ++pos_;

        if (eof() || peek() < '0' || peek() > '9')
            return fail (error, "invalid number");

        if (peek() == '0')
            ++pos_; // no leading zeros allowed after a sign
        else
            while (! eof() && peek() >= '0' && peek() <= '9')
                ++pos_;

        bool integral = true;

        if (! eof() && peek() == '.')
        {
            integral = false;
            ++pos_;
            if (eof() || peek() < '0' || peek() > '9')
                return fail (error, "invalid number");
            while (! eof() && peek() >= '0' && peek() <= '9')
                ++pos_;
        }

        if (! eof() && (peek() == 'e' || peek() == 'E'))
        {
            integral = false;
            ++pos_;
            if (! eof() && (peek() == '+' || peek() == '-'))
                ++pos_;
            if (eof() || peek() < '0' || peek() > '9')
                return fail (error, "invalid number");
            while (! eof() && peek() >= '0' && peek() <= '9')
                ++pos_;
        }

        const std::string_view token = text_.substr (begin, pos_ - begin);
        out.type = Type::Number;

        if (integral)
        {
            std::int64_t value = 0;
            const auto result = std::from_chars (token.data(), token.data() + token.size(), value);
            if (result.ec == std::errc() && result.ptr == token.data() + token.size())
            {
                out.isInteger = true;
                out.integer = value;
                out.number = static_cast<double> (value);
                return true;
            }
            // integer outside int64 — fall through to the double path
        }

        // strtod needs a NUL-terminated buffer; token is a view into the
        // document, so copy it.
        const std::string copy (token);
        char* end = nullptr;
        errno = 0;
        const double value = std::strtod (copy.c_str(), &end);

        if (end != copy.c_str() + copy.size())
            return fail (error, "invalid number");

        if (! std::isfinite (value))
            return fail (error, "number out of range");

        out.isInteger = false;
        out.number = value;
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

} // namespace

const Value* Value::find (std::string_view key) const noexcept
{
    for (const auto& [k, v] : object)
        if (k == key)
            return &v;

    return nullptr;
}

std::optional<Value> parse (std::string_view document, std::string& error)
{
    error.clear();

    Parser parser (document);
    return parser.run (error);
}

std::string escape (std::string_view raw)
{
    std::string out;
    out.reserve (raw.size() + 8);

    for (const char c : raw)
    {
        switch (c)
        {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char> (c) < 0x20)
                {
                    char buffer[8];
                    std::snprintf (buffer, sizeof (buffer), "\\u%04x",
                                   static_cast<unsigned> (static_cast<unsigned char> (c)));
                    out += buffer;
                }
                else
                {
                    out.push_back (c);
                }
        }
    }

    return out;
}

} // namespace phree::model::json
