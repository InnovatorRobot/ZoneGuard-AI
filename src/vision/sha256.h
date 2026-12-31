#ifndef ZoneGuardAI_VISION_SHA256_H_
#define ZoneGuardAI_VISION_SHA256_H_

#include <string>

namespace ZoneGuardAI
{
namespace Vision
{
/** The SHA-256 of `data` in hexadecimal digits. */
std::string sha256(std::string const& data);

}  // namespace Vision
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_VISION_SHA256_H_
