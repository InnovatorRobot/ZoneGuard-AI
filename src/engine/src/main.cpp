#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#include <unistd.h>

#include "engine/engine.h"

namespace
{
bool writeAll(int file, std::string const& data)
{
    std::size_t sent{0};
    while (sent < data.size())
    {
        ssize_t const count{
            ::write(file, data.data() + sent, data.size() - sent)};
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            return false;
        }
        sent += static_cast<std::size_t>(count);
    }
    return true;
}

std::string fromEnvironment(char const* name, std::string const& fallback)
{
    char const* const value{std::getenv(name)};
    return value != nullptr ? value : fallback;
}
}  // namespace

/**
 * Commands come in on standard input, one JSON object per line, and messages go
 * out on standard output (see docs/engine-protocol.md). It ends when the input
 * is closed, so it never keeps running after the app that started it.
 */
int main()
{
    std::signal(SIGPIPE, SIG_IGN);

    // Libraries may print to standard output, which would break the messages.
    int const output{::dup(STDOUT_FILENO)};
    if (output < 0 || ::dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
    {
        return EXIT_FAILURE;
    }

    ZoneGuardAI::Engine::Engine engine{
        [output](std::string const& data) { return writeAll(output, data); },
        fromEnvironment("ZONEGUARD_MODELS_DIR", ZONEGUARD_MODELS_DIR),
        fromEnvironment("ZONEGUARD_SETTINGS", "")};

    std::thread reader{[&engine] {
        std::string line{};
        while (std::getline(std::cin, line))
        {
            engine.post(line);
        }
        engine.quit();
    }};

    engine.run();
    reader.join();
    return EXIT_SUCCESS;
}
