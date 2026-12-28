#pragma once

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wimplicit-int-conversion"
#pragma clang diagnostic ignored "-Wundef"
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wdouble-promotion"
#pragma clang diagnostic ignored "-Wconversion"
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wundef"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wconversion"
#endif

#include <glaze/glaze.hpp>
#include <glaze/json/json_t.hpp>

#ifdef __clang__
#pragma clang diagnostic pop
#endif

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace mp_ar::json {

using Value = glz::json_t;
using Object = glz::json_t::object_t;
using Array = glz::json_t::array_t;

[[nodiscard]] inline Value make_object(std::initializer_list<std::pair<std::string, Value>> pairs = {}) {
    Object obj;
    for (const auto& [k, v] : pairs) {
        obj.emplace(k, v);
    }
    return Value(std::move(obj));
}

[[nodiscard]] inline Value make_array(std::initializer_list<Value> items = {}) {
    Array arr;
    arr.reserve(items.size());
    for (const auto& item : items) {
        arr.push_back(item);
    }
    return Value(std::move(arr));
}

[[nodiscard]] inline const Value* find_field(const Value& obj, std::string_view key) {
    if (!obj.is_object()) {
        return nullptr;
    }
    const auto& map = obj.get_object();
    auto it = map.find(std::string(key));
    if (it == map.end()) {
        return nullptr;
    }
    return &it->second;
}

[[nodiscard]] inline std::string get_string_or(
    const Value& obj,
    std::string_view key,
    std::string_view fallback = {}) {
    const auto* val = find_field(obj, key);
    if (val == nullptr || val->is_null()) {
        return std::string(fallback);
    }
    if (val->is_string()) {
        return val->get_string();
    }
    if (val->is_number()) {
        const double num = val->get_number();
        if (std::isfinite(num) && std::floor(num) == num) {
            return std::to_string(static_cast<std::int64_t>(std::llround(num)));
        }
        return std::to_string(num);
    }
    return std::string(fallback);
}

[[nodiscard]] inline double get_double_or(
    const Value& obj,
    std::string_view key,
    double fallback = 0.0) {
    const auto* val = find_field(obj, key);
    if (val == nullptr || !val->is_number()) {
        return fallback;
    }
    return val->get_number();
}

[[nodiscard]] inline std::int64_t get_int64_or(
    const Value& obj,
    std::string_view key,
    std::int64_t fallback = 0) {
    const auto* val = find_field(obj, key);
    if (val == nullptr || !val->is_number()) {
        return fallback;
    }
    return static_cast<std::int64_t>(std::llround(val->get_number()));
}

[[nodiscard]] inline bool get_bool_or(
    const Value& obj,
    std::string_view key,
    bool fallback = false) {
    const auto* val = find_field(obj, key);
    if (val == nullptr || !val->is_boolean()) {
        return fallback;
    }
    return val->get_boolean();
}

[[nodiscard]] inline std::string dump_compact(const Value& val) {
    std::string out;
    if (glz::write_json(val, out) != glz::error_code::none) {
        return "{}";
    }
    return out;
}

[[nodiscard]] inline std::string dump_pretty(const Value& val) {
    std::string out;
    if (glz::write<glz::opts{.prettify = true}>(val, out) != glz::error_code::none) {
        return "{}";
    }
    return out;
}

} // namespace mp_ar::json
