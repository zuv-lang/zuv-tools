#include "Json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace {

constexpr int kMaxJsonDepth = 128;

void appendUtf8(std::string& out, uint32_t codePoint) {
    if (codePoint <= 0x7F) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((codePoint >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((codePoint >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((codePoint >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        appendUtf8(out, 0xFFFD);
    }
}

class Parser {
public:
    explicit Parser(const std::string& input) : input_(input) {}

    bool parse(JsonValue& out, std::string& error) {
        skipWhitespace();
        if (!parseValue(out, 0, error)) {
            return false;
        }
        skipWhitespace();
        if (pos_ != input_.size()) {
            error = "Unexpected trailing characters at offset " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    const std::string& input_;
    size_t pos_ = 0;

    void skipWhitespace() {
        while (pos_ < input_.size()) {
            const char ch = input_[pos_];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parseValue(JsonValue& out, int depth, std::string& error) {
        if (depth > kMaxJsonDepth) {
            error = "Maximum JSON nesting depth exceeded";
            return false;
        }
        skipWhitespace();
        if (pos_ >= input_.size()) {
            error = "Unexpected end of JSON input";
            return false;
        }

        const char ch = input_[pos_];
        if (ch == 'n') return parseLiteral("null", JsonValue::makeNull(), out, error);
        if (ch == 't') return parseLiteral("true", JsonValue::makeBool(true), out, error);
        if (ch == 'f') return parseLiteral("false", JsonValue::makeBool(false), out, error);
        if (ch == '"') {
            std::string str;
            if (!parseString(str, error)) return false;
            out = JsonValue::makeString(std::move(str));
            return true;
        }
        if (ch == '[') return parseArray(out, depth + 1, error);
        if (ch == '{') return parseObject(out, depth + 1, error);
        if (ch == '-' || (ch >= '0' && ch <= '9')) return parseNumber(out, error);

        error = std::string("Unexpected token '") + ch + "' at offset " + std::to_string(pos_);
        return false;
    }

    bool parseLiteral(const char* literal, const JsonValue& value, JsonValue& out, std::string& error) {
        const std::string lit(literal);
        if (input_.compare(pos_, lit.size(), lit) != 0) {
            error = "Invalid literal at offset " + std::to_string(pos_);
            return false;
        }
        pos_ += lit.size();
        out = value;
        return true;
    }

    bool parseHex4(uint32_t& out, std::string& error) {
        if (pos_ + 4 > input_.size()) {
            error = "Incomplete \\u escape sequence";
            return false;
        }
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = input_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(10 + (c - 'A'));
            else {
                error = "Invalid hex digit in \\u escape sequence";
                return false;
            }
        }
        out = val;
        return true;
    }

    bool parseString(std::string& out, std::string& error) {
        if (pos_ >= input_.size() || input_[pos_] != '"') {
            error = "Expected '\"' at offset " + std::to_string(pos_);
            return false;
        }
        ++pos_;
        out.clear();

        while (pos_ < input_.size()) {
            const unsigned char uch = static_cast<unsigned char>(input_[pos_++]);
            if (uch == '"') {
                return true;
            }
            if (uch < 0x20) {
                error = "Unescaped control character in JSON string";
                return false;
            }
            if (uch != '\\') {
                out.push_back(static_cast<char>(uch));
                continue;
            }
            if (pos_ >= input_.size()) {
                error = "Unterminated escape sequence in JSON string";
                return false;
            }
            const char esc = input_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t codeUnit = 0;
                    if (!parseHex4(codeUnit, error)) return false;
                    if (codeUnit >= 0xD800 && codeUnit <= 0xDBFF) {
                        if (pos_ + 2 > input_.size() || input_[pos_] != '\\' || input_[pos_ + 1] != 'u') {
                            appendUtf8(out, 0xFFFD);
                        } else {
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!parseHex4(low, error)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                uint32_t full = 0x10000 + (((codeUnit - 0xD800) << 10) | (low - 0xDC00));
                                appendUtf8(out, full);
                            } else {
                                appendUtf8(out, 0xFFFD);
                                appendUtf8(out, low);
                            }
                        }
                    } else if (codeUnit >= 0xDC00 && codeUnit <= 0xDFFF) {
                        appendUtf8(out, 0xFFFD);
                    } else {
                        appendUtf8(out, codeUnit);
                    }
                    break;
                }
                default:
                    error = std::string("Invalid escape '\\") + esc + "' in JSON string";
                    return false;
            }
        }

        error = "Unterminated JSON string";
        return false;
    }

    bool parseNumber(JsonValue& out, std::string& error) {
        const size_t start = pos_;
        if (input_[pos_] == '-') ++pos_;

        if (pos_ >= input_.size()) {
            error = "Incomplete JSON number";
            return false;
        }
        if (input_[pos_] == '0') {
            ++pos_;
        } else if (input_[pos_] >= '1' && input_[pos_] <= '9') {
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') ++pos_;
        } else {
            error = "Invalid JSON number at offset " + std::to_string(start);
            return false;
        }

        bool isFloat = false;
        if (pos_ < input_.size() && input_[pos_] == '.') {
            isFloat = true;
            ++pos_;
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') {
                error = "Invalid fractional part in JSON number";
                return false;
            }
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') ++pos_;
        }

        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            isFloat = true;
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) ++pos_;
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') {
                error = "Invalid exponent in JSON number";
                return false;
            }
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') ++pos_;
        }

        const std::string token = input_.substr(start, pos_ - start);
        if (!isFloat) {
            char* endPtr = nullptr;
            errno = 0;
            const long long val = std::strtoll(token.c_str(), &endPtr, 10);
            if (errno == 0 && endPtr == token.c_str() + token.size()) {
                out = JsonValue::makeInt(static_cast<int64_t>(val));
                return true;
            }
        }

        char* endPtr = nullptr;
        errno = 0;
        const double dval = std::strtod(token.c_str(), &endPtr);
        if (errno != 0 || endPtr != token.c_str() + token.size() || !std::isfinite(dval)) {
            error = "Number out of range: " + token;
            return false;
        }
        out = JsonValue::makeDouble(dval);
        return true;
    }

    bool parseArray(JsonValue& out, int depth, std::string& error) {
        ++pos_; // consume '['
        out = JsonValue::makeArray();
        skipWhitespace();
        if (pos_ < input_.size() && input_[pos_] == ']') {
            ++pos_;
            return true;
        }

        while (true) {
            JsonValue elem;
            if (!parseValue(elem, depth, error)) return false;
            out.pushBack(std::move(elem));
            skipWhitespace();
            if (pos_ >= input_.size()) {
                error = "Unterminated JSON array";
                return false;
            }
            if (input_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (input_[pos_] != ',') {
                error = "Expected ',' or ']' in JSON array at offset " + std::to_string(pos_);
                return false;
            }
            ++pos_;
        }
    }

    bool parseObject(JsonValue& out, int depth, std::string& error) {
        ++pos_; // consume '{'
        out = JsonValue::makeObject();
        skipWhitespace();
        if (pos_ < input_.size() && input_[pos_] == '}') {
            ++pos_;
            return true;
        }

        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key, error)) return false;
            skipWhitespace();
            if (pos_ >= input_.size() || input_[pos_] != ':') {
                error = "Expected ':' after object key at offset " + std::to_string(pos_);
                return false;
            }
            ++pos_;
            JsonValue val;
            if (!parseValue(val, depth, error)) return false;
            out.set(key, std::move(val));
            skipWhitespace();
            if (pos_ >= input_.size()) {
                error = "Unterminated JSON object";
                return false;
            }
            if (input_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (input_[pos_] != ',') {
                error = "Expected ',' or '}' in JSON object at offset " + std::to_string(pos_);
                return false;
            }
            ++pos_;
        }
    }
};

void writeStringified(const JsonValue& value, std::string& out) {
    switch (value.type()) {
        case JsonValue::Type::Null:
            out += "null";
            break;
        case JsonValue::Type::Bool:
            out += value.asBool() ? "true" : "false";
            break;
        case JsonValue::Type::Int:
            out += std::to_string(value.asInt());
            break;
        case JsonValue::Type::Double: {
            char buf[64];
            const double d = value.asDouble();
            if (!std::isfinite(d)) {
                out += "null";
            } else {
                std::snprintf(buf, sizeof(buf), "%.17g", d);
                out += buf;
            }
            break;
        }
        case JsonValue::Type::String:
            out.push_back('"');
            out += JsonValue::escapeString(value.asString());
            out.push_back('"');
            break;
        case JsonValue::Type::Array: {
            out.push_back('[');
            const auto& arr = value.asArray();
            for (size_t i = 0; i < arr.size(); ++i) {
                if (i > 0) out.push_back(',');
                writeStringified(arr[i], out);
            }
            out.push_back(']');
            break;
        }
        case JsonValue::Type::Object: {
            out.push_back('{');
            const auto& obj = value.asObject();
            for (size_t i = 0; i < obj.size(); ++i) {
                if (i > 0) out.push_back(',');
                out.push_back('"');
                out += JsonValue::escapeString(obj[i].first);
                out += "\":";
                writeStringified(obj[i].second, out);
            }
            out.push_back('}');
            break;
        }
    }
}

} // namespace

JsonValue JsonValue::makeNull() {
    JsonValue v;
    v.type_ = Type::Null;
    return v;
}

JsonValue JsonValue::makeBool(bool value) {
    JsonValue v;
    v.type_ = Type::Bool;
    v.boolValue_ = value;
    return v;
}

JsonValue JsonValue::makeInt(int64_t value) {
    JsonValue v;
    v.type_ = Type::Int;
    v.intValue_ = value;
    v.doubleValue_ = static_cast<double>(value);
    return v;
}

JsonValue JsonValue::makeDouble(double value) {
    JsonValue v;
    v.type_ = Type::Double;
    v.doubleValue_ = value;
    v.intValue_ = static_cast<int64_t>(value);
    return v;
}

JsonValue JsonValue::makeString(std::string value) {
    JsonValue v;
    v.type_ = Type::String;
    v.stringValue_ = std::move(value);
    return v;
}

JsonValue JsonValue::makeArray(Array value) {
    JsonValue v;
    v.type_ = Type::Array;
    v.arrayValue_ = std::move(value);
    return v;
}

JsonValue JsonValue::makeObject(Object value) {
    JsonValue v;
    v.type_ = Type::Object;
    v.objectValue_ = std::move(value);
    return v;
}

bool JsonValue::asBool(bool fallback) const {
    return type_ == Type::Bool ? boolValue_ : fallback;
}

int64_t JsonValue::asInt(int64_t fallback) const {
    if (type_ == Type::Int) return intValue_;
    if (type_ == Type::Double) return static_cast<int64_t>(doubleValue_);
    return fallback;
}

double JsonValue::asDouble(double fallback) const {
    if (type_ == Type::Double) return doubleValue_;
    if (type_ == Type::Int) return static_cast<double>(intValue_);
    return fallback;
}

const std::string& JsonValue::asString() const {
    static const std::string kEmpty;
    return type_ == Type::String ? stringValue_ : kEmpty;
}

const JsonValue::Array& JsonValue::asArray() const {
    static const Array kEmpty;
    return type_ == Type::Array ? arrayValue_ : kEmpty;
}

JsonValue::Array& JsonValue::asArray() {
    return arrayValue_;
}

const JsonValue::Object& JsonValue::asObject() const {
    static const Object kEmpty;
    return type_ == Type::Object ? objectValue_ : kEmpty;
}

JsonValue::Object& JsonValue::asObject() {
    return objectValue_;
}

const JsonValue* JsonValue::get(const std::string& key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& kv : objectValue_) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

JsonValue* JsonValue::get(const std::string& key) {
    if (type_ != Type::Object) return nullptr;
    for (auto& kv : objectValue_) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

bool JsonValue::contains(const std::string& key) const {
    return get(key) != nullptr;
}

std::string JsonValue::getString(const std::string& key, const std::string& fallback) const {
    const JsonValue* val = get(key);
    return (val && val->isString()) ? val->asString() : fallback;
}

int64_t JsonValue::getInt(const std::string& key, int64_t fallback) const {
    const JsonValue* val = get(key);
    return (val && val->isNumber()) ? val->asInt(fallback) : fallback;
}

void JsonValue::set(const std::string& key, JsonValue value) {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        objectValue_.clear();
    }
    for (auto& kv : objectValue_) {
        if (kv.first == key) {
            kv.second = std::move(value);
            return;
        }
    }
    objectValue_.emplace_back(key, std::move(value));
}

void JsonValue::pushBack(JsonValue value) {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arrayValue_.clear();
    }
    arrayValue_.push_back(std::move(value));
}

bool JsonValue::parse(const std::string& input, JsonValue& out, std::string& error) {
    Parser parser(input);
    return parser.parse(out, error);
}

std::string JsonValue::stringify() const {
    std::string out;
    out.reserve(128);
    writeStringified(*this, out);
    return out;
}

std::string JsonValue::escapeString(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char ch : input) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}
