#include "common/json.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cae::json {

struct Value::Impl {
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> fields;
};

Value::Value() : impl_(std::make_unique<Impl>()) {}
Value::Value(std::nullptr_t) : Value() {}
Value::Value(bool value) : Value() {
    impl_->type = Type::Bool;
    impl_->boolean = value;
}
Value::Value(double value) : Value() {
    impl_->type = Type::Number;
    impl_->number = value;
}
Value::Value(int value) : Value(static_cast<double>(value)) {}
Value::Value(std::string value) : Value() {
    impl_->type = Type::String;
    impl_->text = std::move(value);
}
Value::Value(const char* value) : Value(std::string(value ? value : "")) {}

Value::Value(const Value& other)
    : impl_(other.impl_ ? std::make_unique<Impl>(*other.impl_) : nullptr) {}

Value::Value(Value&& other) noexcept : impl_(std::move(other.impl_)) {}

Value& Value::operator=(const Value& other) {
    if (this != &other) {
        impl_ = other.impl_ ? std::make_unique<Impl>(*other.impl_) : nullptr;
    }
    return *this;
}

Value& Value::operator=(Value&& other) noexcept {
    impl_ = std::move(other.impl_);
    return *this;
}

Value::~Value() = default;

Value Value::array() {
    Value value;
    value.impl_->type = Type::Array;
    return value;
}

Value Value::object() {
    Value value;
    value.impl_->type = Type::Object;
    return value;
}

Value::Type Value::type() const { return impl_ ? impl_->type : Type::Null; }
bool Value::is_null() const { return type() == Type::Null; }
bool Value::is_bool() const { return type() == Type::Bool; }
bool Value::is_number() const { return type() == Type::Number; }
bool Value::is_string() const { return type() == Type::String; }
bool Value::is_array() const { return type() == Type::Array; }
bool Value::is_object() const { return type() == Type::Object; }

bool Value::as_bool(bool fallback) const {
    return is_bool() ? impl_->boolean : fallback;
}

double Value::as_number(double fallback) const {
    return is_number() ? impl_->number : fallback;
}

std::string Value::as_string(std::string fallback) const {
    return is_string() ? impl_->text : std::move(fallback);
}

const std::vector<Value>& Value::items() const {
    static const std::vector<Value> empty;
    return impl_ ? impl_->items : empty;
}

std::vector<Value>& Value::items() {
    if (!impl_) impl_ = std::make_unique<Impl>();
    return impl_->items;
}

const std::vector<std::pair<std::string, Value>>& Value::fields() const {
    static const std::vector<std::pair<std::string, Value>> empty;
    return impl_ ? impl_->fields : empty;
}

std::vector<std::pair<std::string, Value>>& Value::fields() {
    if (!impl_) impl_ = std::make_unique<Impl>();
    return impl_->fields;
}

Value& Value::operator[](std::string_view key) {
    if (!impl_) impl_ = std::make_unique<Impl>();
    impl_->type = Type::Object;
    for (auto& [name, value] : impl_->fields) {
        if (name == key) return value;
    }
    impl_->fields.emplace_back(std::string(key), Value());
    return impl_->fields.back().second;
}

const Value* Value::find(std::string_view key) const {
    if (!impl_ || impl_->type != Type::Object) return nullptr;
    for (const auto& [name, value] : impl_->fields) {
        if (name == key) return &value;
    }
    return nullptr;
}

void Value::set(std::string_view key, Value value) {
    if (!impl_) impl_ = std::make_unique<Impl>();
    impl_->type = Type::Object;
    for (auto& [name, existing] : impl_->fields) {
        if (name == key) {
            existing = std::move(value);
            return;
        }
    }
    impl_->fields.emplace_back(std::string(key), std::move(value));
}

void Value::erase(std::string_view key) {
    if (!impl_) return;
    auto& fields = impl_->fields;
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        if (it->first == key) {
            fields.erase(it);
            return;
        }
    }
}

void Value::push_back(Value value) {
    if (!impl_) impl_ = std::make_unique<Impl>();
    impl_->type = Type::Array;
    impl_->items.push_back(std::move(value));
}

namespace {

constexpr int kMaxDepth = 64;

class Parser {
public:
    Parser(std::string_view text) : text_(text) {}

    std::optional<Value> parse(std::string& error) {
        skip_whitespace();
        Value root;
        if (!parse_value(root, 0)) {
            error = error_;
            return std::nullopt;
        }
        skip_whitespace();
        if (position_ != text_.size()) {
            error = "trailing characters at offset " + std::to_string(position_);
            return std::nullopt;
        }
        return root;
    }

private:
    void skip_whitespace() {
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++position_;
        }
    }

    bool fail(const std::string& message) {
        if (error_.empty()) error_ = message + " at offset " + std::to_string(position_);
        return false;
    }

    bool parse_value(Value& out, int depth) {
        if (depth > kMaxDepth) return fail("nesting too deep");
        if (position_ >= text_.size()) return fail("unexpected end of input");
        const char c = text_[position_];
        switch (c) {
        case '{': return parse_object(out, depth + 1);
        case '[': return parse_array(out, depth + 1);
        case '"': {
            std::string text;
            if (!parse_string(text)) return false;
            out = Value(std::move(text));
            return true;
        }
        case 't':
            if (text_.substr(position_, 4) != "true") return fail("invalid literal");
            position_ += 4;
            out = Value(true);
            return true;
        case 'f':
            if (text_.substr(position_, 5) != "false") return fail("invalid literal");
            position_ += 5;
            out = Value(false);
            return true;
        case 'n':
            if (text_.substr(position_, 4) != "null") return fail("invalid literal");
            position_ += 4;
            out = Value();
            return true;
        default:
            if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
            return fail("unexpected character");
        }
    }

    bool parse_object(Value& out, int depth) {
        ++position_; // '{'
        out = Value::object();
        skip_whitespace();
        if (position_ < text_.size() && text_[position_] == '}') {
            ++position_;
            return true;
        }
        while (true) {
            skip_whitespace();
            if (position_ >= text_.size() || text_[position_] != '"') {
                return fail("expected object key");
            }
            std::string key;
            if (!parse_string(key)) return false;
            skip_whitespace();
            if (position_ >= text_.size() || text_[position_] != ':') {
                return fail("expected ':'");
            }
            ++position_;
            skip_whitespace();
            Value value;
            if (!parse_value(value, depth)) return false;
            out.set(key, std::move(value));
            skip_whitespace();
            if (position_ >= text_.size()) return fail("unexpected end of object");
            if (text_[position_] == ',') {
                ++position_;
                skip_whitespace();
                if (position_ < text_.size() && text_[position_] == '}') {
                    return fail("trailing comma in object");
                }
                continue;
            }
            if (text_[position_] == '}') {
                ++position_;
                return true;
            }
            return fail("expected ',' or '}'");
        }
    }

    bool parse_array(Value& out, int depth) {
        ++position_; // '['
        out = Value::array();
        skip_whitespace();
        if (position_ < text_.size() && text_[position_] == ']') {
            ++position_;
            return true;
        }
        while (true) {
            skip_whitespace();
            Value value;
            if (!parse_value(value, depth)) return false;
            out.push_back(std::move(value));
            skip_whitespace();
            if (position_ >= text_.size()) return fail("unexpected end of array");
            if (text_[position_] == ',') {
                ++position_;
                skip_whitespace();
                if (position_ < text_.size() && text_[position_] == ']') {
                    return fail("trailing comma in array");
                }
                continue;
            }
            if (text_[position_] == ']') {
                ++position_;
                return true;
            }
            return fail("expected ',' or ']'");
        }
    }

    bool parse_string(std::string& out) {
        ++position_; // opening quote
        out.clear();
        while (position_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[position_]);
            if (c == '"') {
                ++position_;
                return true;
            }
            if (c < 0x20) return fail("control character in string");
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                ++position_;
                continue;
            }
            ++position_;
            if (position_ >= text_.size()) return fail("unterminated escape");
            const char escape = text_[position_++];
            switch (escape) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                unsigned int codepoint = 0;
                if (!parse_hex4(codepoint)) return false;
                if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
                    if (position_ + 1 >= text_.size() || text_[position_] != '\\' ||
                        text_[position_ + 1] != 'u') {
                        return fail("unpaired high surrogate");
                    }
                    position_ += 2;
                    unsigned int low = 0;
                    if (!parse_hex4(low)) return false;
                    if (low < 0xDC00 || low > 0xDFFF) return fail("invalid low surrogate");
                    codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (low - 0xDC00);
                } else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
                    return fail("unpaired low surrogate");
                }
                append_utf8(out, codepoint);
                break;
            }
            default: return fail("invalid escape");
            }
        }
        return fail("unterminated string");
    }

    bool parse_hex4(unsigned int& out) {
        if (position_ + 4 > text_.size()) return fail("short unicode escape");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[position_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<unsigned int>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<unsigned int>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<unsigned int>(c - 'A' + 10);
            else return fail("invalid hex digit");
        }
        return true;
    }

    static void append_utf8(std::string& out, unsigned int codepoint) {
        if (codepoint <= 0x7F) {
            out.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
            out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        } else if (codepoint <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
            out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
            out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        }
    }

    bool parse_number(Value& out) {
        const size_t start = position_;
        if (position_ < text_.size() && text_[position_] == '-') ++position_;
        if (position_ >= text_.size()) return fail("invalid number");
        if (text_[position_] == '0') {
            ++position_;
        } else if (text_[position_] >= '1' && text_[position_] <= '9') {
            while (position_ < text_.size() && text_[position_] >= '0' &&
                   text_[position_] <= '9') {
                ++position_;
            }
        } else {
            return fail("invalid number");
        }
        if (position_ < text_.size() && text_[position_] == '.') {
            ++position_;
            if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9') {
                return fail("invalid fraction");
            }
            while (position_ < text_.size() && text_[position_] >= '0' &&
                   text_[position_] <= '9') {
                ++position_;
            }
        }
        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() &&
                (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            if (position_ >= text_.size() || text_[position_] < '0' || text_[position_] > '9') {
                return fail("invalid exponent");
            }
            while (position_ < text_.size() && text_[position_] >= '0' &&
                   text_[position_] <= '9') {
                ++position_;
            }
        }
        std::string token(text_.substr(start, position_ - start));
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size()) return fail("invalid number");
        out = Value(value);
        return true;
    }

    std::string_view text_;
    size_t position_ = 0;
    std::string error_;
};

void dump_value(const Value& value, bool pretty, int depth, std::string& out) {
    const auto indent = [&](int level) {
        out.append(static_cast<size_t>(level) * 2, ' ');
    };
    const auto newline = [&](int level) {
        if (!pretty) return;
        out.push_back('\n');
        indent(level);
    };

    switch (value.type()) {
    case Value::Type::Null:
        out += "null";
        break;
    case Value::Type::Bool:
        out += value.as_bool() ? "true" : "false";
        break;
    case Value::Type::Number: {
        const double number = value.as_number();
        if (!std::isfinite(number)) {
            out += "null";
            break;
        }
        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), number);
        if (result.ec == std::errc()) out.append(buffer, result.ptr);
        else out += "0";
        break;
    }
    case Value::Type::String: {
        out.push_back('"');
        for (const char c : value.as_string()) {
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char escaped[8];
                    std::snprintf(escaped, sizeof(escaped), "\\u%04x",
                                  static_cast<unsigned char>(c));
                    out += escaped;
                } else {
                    out.push_back(c);
                }
            }
        }
        out.push_back('"');
        break;
    }
    case Value::Type::Array: {
        const auto& items = value.items();
        out.push_back('[');
        if (items.empty()) {
            out.push_back(']');
            break;
        }
        for (size_t i = 0; i < items.size(); ++i) {
            newline(depth + 1);
            dump_value(items[i], pretty, depth + 1, out);
            if (i + 1 < items.size()) out.push_back(',');
        }
        newline(depth);
        out.push_back(']');
        break;
    }
    case Value::Type::Object: {
        const auto& fields = value.fields();
        out.push_back('{');
        if (fields.empty()) {
            out.push_back('}');
            break;
        }
        for (size_t i = 0; i < fields.size(); ++i) {
            newline(depth + 1);
            out.push_back('"');
            out += fields[i].first;
            out += "\":";
            if (pretty) out.push_back(' ');
            dump_value(fields[i].second, pretty, depth + 1, out);
            if (i + 1 < fields.size()) out.push_back(',');
        }
        newline(depth);
        out.push_back('}');
        break;
    }
    }
}

} // namespace

std::optional<Value> parse(std::string_view text, std::string& error) {
    error.clear();
    Parser parser(text);
    return parser.parse(error);
}

std::string dump(const Value& value, bool pretty) {
    std::string out;
    out.reserve(256);
    dump_value(value, pretty, 0, out);
    return out;
}

} // namespace cae::json
