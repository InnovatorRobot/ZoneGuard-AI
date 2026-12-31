#ifndef ZoneGuardAI_ENGINE_JSON_H_
#define ZoneGuardAI_ENGINE_JSON_H_

#include <cmath>
#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace ZoneGuardAI
{
namespace Engine
{
using Json = nlohmann::json;

// Commands and settings files can hold anything, so these never throw: a part that is
// missing or has another type gives the fallback.

/** Null when `text` is not JSON. */
inline Json parseJson(std::string const& text)
{
    Json value = Json::parse(text, nullptr, /*allow_exceptions=*/false);
    return value.is_discarded() ? Json{} : value;
}

/** The text of `value`. Letters that are not valid UTF-8 are replaced. */
inline std::string toText(Json const& value, int indent = -1)
{
    return value.dump(indent, ' ', false, Json::error_handler_t::replace);
}

inline Json part(Json const& object, char const* key)
{
    auto const found = object.is_object() ? object.find(key) : object.end();
    return found == object.end() ? Json{} : *found;
}

inline std::string textIn(Json const& object, char const* key, std::string const& fallback = {})
{
    Json const value = part(object, key);
    return value.is_string() ? value.get<std::string>() : fallback;
}

inline bool boolIn(Json const& object, char const* key, bool fallback)
{
    Json const value = part(object, key);
    return value.is_boolean() ? value.get<bool>() : fallback;
}

inline double numberIn(Json const& object, char const* key, double fallback)
{
    Json const value = part(object, key);
    return value.is_number() ? value.get<double>() : fallback;
}

/** Only whole numbers that fit. */
inline std::int32_t wholeIn(Json const& object, char const* key, std::int32_t fallback)
{
    double const value{numberIn(object, key, fallback)};
    bool const fits{std::fabs(value) <= 2147483647.0 && std::floor(value) == value};
    return fits ? static_cast<std::int32_t>(value) : fallback;
}

}  // namespace Engine
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_ENGINE_JSON_H_
