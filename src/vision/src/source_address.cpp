#include "vision/source_address.h"

#include <algorithm>
#include <cctype>
#include <regex>

#include "vision/sha256.h"

namespace ZoneGuardAI
{
namespace Vision
{
namespace
{
std::string const kHiddenLogin{"***@"};
std::string const kHiddenParameters{"..."};

/** Index just after "scheme://", or `npos` when the source is not an address. */
std::size_t addressStart(std::string const& source)
{
    std::size_t const separator{source.find("://")};
    if (separator == 0 || separator == std::string::npos || isFileAddress(source))
    {
        return std::string::npos;
    }
    return separator + 3;
}
}  // namespace

bool isFileAddress(std::string const& source)
{
    std::string const scheme{"file://"};
    return source.size() >= scheme.size() &&
           std::equal(scheme.begin(), scheme.end(), source.begin(), [](char lhs, char rhs) {
               return lhs == std::tolower(static_cast<unsigned char>(rhs));
           });
}

std::string hideSecrets(std::string const& source)
{
    std::size_t const start{addressStart(source)};
    if (start == std::string::npos)
    {
        return source;
    }

    std::string const scheme{source.substr(0, start)};
    std::string rest{source.substr(start)};
    std::string login{};
    // Passwords may contain '@' or '/', so search for the last '@'.
    std::size_t const at{rest.rfind('@')};
    if (at != std::string::npos)
    {
        login = kHiddenLogin;
        rest  = rest.substr(at + 1);
    }
    std::size_t const parameters{rest.find_first_of("?=;#")};
    if (parameters != std::string::npos)
    {
        rest = rest.substr(0, parameters + 1) + kHiddenParameters;
    }
    return scheme + login + rest;
}

bool hasHiddenSecrets(std::string const& source)
{
    std::size_t const start{addressStart(source)};
    if (start == std::string::npos)
    {
        return false;
    }
    bool const hasHiddenEnd{source.size() >= kHiddenParameters.size() &&
                            source.compare(source.size() - kHiddenParameters.size(),
                                           std::string::npos,
                                           kHiddenParameters) == 0};
    return hasHiddenEnd || source.compare(start, kHiddenLogin.size(), kHiddenLogin) == 0;
}

std::string sourceKey(std::string const& source)
{
    std::size_t const start{addressStart(source)};
    if (start == std::string::npos)
    {
        return source;
    }

    std::string address{source};
    std::size_t const at{address.rfind('@')};
    if (at != std::string::npos && at >= start)
    {
        address.erase(start, at + 1 - start);
    }
    static std::regex const kSecretValue{"((?:pas|pwd|token|secret|key|auth)[^=&/]*=)[^&/]*",
                                         std::regex::ECMAScript | std::regex::icase};
    address = std::regex_replace(address, kSecretValue, "$1");

    if (hideSecrets(address) == address)
    {
        return address;
    }
    // Other parameters tell channels apart, but could still be private.
    return "sha256:" + sha256(address);
}

}  // namespace Vision
}  // namespace ZoneGuardAI
