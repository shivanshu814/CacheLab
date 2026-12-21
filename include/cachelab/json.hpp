#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cachelab {

// Minimal writer for one JSON object. Keys keep insertion order; doubles use the shortest
// representation that round-trips, and non-finite doubles are written as null.
class JsonObject {
public:
    JsonObject& add(std::string_view key, std::string_view value);
    JsonObject& add(std::string_view key, const char* value) { return add(key, std::string_view(value)); }
    JsonObject& add(std::string_view key, bool value);
    JsonObject& add(std::string_view key, double value);
    JsonObject& add(std::string_view key, std::int64_t value);
    JsonObject& add(std::string_view key, std::uint64_t value);
    JsonObject& add(std::string_view key, int value) { return add(key, static_cast<std::int64_t>(value)); }
    JsonObject& add(std::string_view key, const JsonObject& value);
    JsonObject& add_null(std::string_view key);

    std::string str() const { return "{" + body_ + "}"; }
    bool empty() const noexcept { return body_.empty(); }

private:
    void key(std::string_view k);
    std::string body_;
};

std::string json_escape(std::string_view s);
std::string json_number(double value);

}  // namespace cachelab
