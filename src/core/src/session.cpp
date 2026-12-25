#include "core/session.h"

#include <cstdlib>
#include <iostream>

namespace ZoneGuardAI
{
namespace Core
{
std::unique_ptr<Ort::Session> openSession(Ort::Env const& env,
                                          std::string const& onnxPath,
                                          Ort::SessionOptions const& cpuOptions)
{
    char const* const requested{std::getenv("ZONEGUARD_DEVICE")};
    std::string const device{requested != nullptr ? requested : ""};
    if (device == "cuda")
    {
        try
        {
            Ort::SessionOptions options{cpuOptions.Clone()};
            options.AppendExecutionProvider_CUDA(OrtCUDAProviderOptions{});
            return std::make_unique<Ort::Session>(env, onnxPath.c_str(), options);
        }
        catch (Ort::Exception const& error)
        {
            std::cerr << "[Session] No graphics card for '" << onnxPath
                      << "', using the CPU: " << error.what() << std::endl;
        }
    }
    else if (!device.empty() && device != "cpu")
    {
        std::cerr << "[Session] Unknown ZONEGUARD_DEVICE '" << device << "', using the CPU"
                  << std::endl;
    }
    return std::make_unique<Ort::Session>(env, onnxPath.c_str(), cpuOptions);
}

std::unique_ptr<Ort::Session> openModel(Ort::Env const& env,
                                        std::string const& onnxPath,
                                        Ort::SessionOptions const& cpuOptions,
                                        Manifest const& manifest)
{
    std::unique_ptr<Ort::Session> session{};
    try
    {
        session = openSession(env, onnxPath, cpuOptions);
    }
    catch (Ort::Exception const& error)
    {
        std::cerr << "[Session] Failed to open '" << onnxPath << "': " << error.what()
                  << std::endl;
        throw ModelError{"The file is damaged, incomplete or not a model"};
    }
    manifest.check(*session);
    return session;
}

}  // namespace Core
}  // namespace ZoneGuardAI
