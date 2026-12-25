#ifndef ZoneGuardAI_CORE_SESSION_H_
#define ZoneGuardAI_CORE_SESSION_H_

#include <memory>
#include <string>

#include <onnxruntime_cxx_api.h>

#include "core/manifest.h"

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Opens a model on the device named by the environment variable
 * ZONEGUARD_DEVICE: "cpu" (default) or "cuda" for an NVIDIA graphics card.
 *
 * When the graphics card cannot be used, the reason is logged and the model
 * runs on the CPU. Throws Ort::Exception when it does not work there either.
 */
std::unique_ptr<Ort::Session> openSession(Ort::Env const& env,
                                          std::string const& onnxPath,
                                          Ort::SessionOptions const& cpuOptions);

/**
 * Opens a model and checks it against its description. Throws a ModelError with
 * the reason, in words for the user, when the model cannot be used.
 */
std::unique_ptr<Ort::Session> openModel(Ort::Env const& env,
                                        std::string const& onnxPath,
                                        Ort::SessionOptions const& cpuOptions,
                                        Manifest const& manifest);

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_SESSION_H_
