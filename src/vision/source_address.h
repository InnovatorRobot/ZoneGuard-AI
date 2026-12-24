#ifndef ZoneGuardAI_VISION_SOURCE_ADDRESS_H_
#define ZoneGuardAI_VISION_SOURCE_ADDRESS_H_

#include <QString>

namespace ZoneGuardAI
{
namespace Vision
{
/**
 * The source without passwords, for the screen, logs and saved settings.
 *
 * Login details become "***" and everything from the first parameter on "...",
 * because many cameras take the password there. Files and camera numbers are
 * returned unchanged. When in doubt this hides too much rather than too little.
 */
QString hideSecrets(QString const& source);

/** True for text made by `hideSecrets` that is missing something. */
bool hasHiddenSecrets(QString const& source);

/**
 * Identifies a source in the saved settings. It contains no password, stays the
 * same when the password changes, and differs between channels of one camera.
 */
QString sourceKey(QString const& source);

}  // namespace Vision
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_VISION_SOURCE_ADDRESS_H_
