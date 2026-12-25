#ifndef ZoneGuardAI_CORE_SESSION_H_
#define ZoneGuardAI_CORE_SESSION_H_

#include <memory>
#include <string>

#include <onnxruntime_cxx_api.h>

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

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_SESSION_H_
