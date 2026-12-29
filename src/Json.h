#ifndef ZUV_JSON_H
#define ZUV_JSON_H

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

class JsonValue {
public:
    enum class Type {
        Null,
        Bool,
        Int,
        Double,
        String,
        Array,
        Object
    };

    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;

    JsonValue() = default;
    static JsonValue makeNull();
    static JsonValue makeBool(bool value);
    static JsonValue makeInt(int64_t value);
    static JsonValue makeDouble(double value);
    static JsonValue makeString(std::string value);
    static JsonValue makeArray(Array value = {});
    static JsonValue makeObject(Object value = {});

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isInt() const { return type_ == Type::Int; }
    bool isDouble() const { return type_ == Type::Double; }
    bool isNumber() const { return type_ == Type::Int || type_ == Type::Double; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool fallback = false) const;
    int64_t asInt(int64_t fallback = 0) const;
    double asDouble(double fallback = 0.0) const;
    const std::string& asString() const;
    const Array& asArray() const;
    Array& asArray();
    const Object& asObject() const;
    Object& asObject();

    const JsonValue* get(const std::string& key) const;
    JsonValue* get(const std::string& key);
    bool contains(const std::string& key) const;
    std::string getString(const std::string& key, const std::string& fallback = "") const;
    int64_t getInt(const std::string& key, int64_t fallback = 0) const;
    void set(const std::string& key, JsonValue value);
    void pushBack(JsonValue value);

    static bool parse(const std::string& input, JsonValue& out, std::string& error);
    std::string stringify() const;
    static std::string escapeString(const std::string& input);

private:
    Type type_ = Type::Null;
    bool boolValue_ = false;
    int64_t intValue_ = 0;
    double doubleValue_ = 0.0;
    std::string stringValue_;
    Array arrayValue_;
    Object objectValue_;
};

#endif // ZUV_JSON_H
