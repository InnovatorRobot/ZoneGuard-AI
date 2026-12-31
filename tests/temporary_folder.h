#ifndef ZoneGuardAI_TESTS_TEMPORARY_FOLDER_H_
#define ZoneGuardAI_TESTS_TEMPORARY_FOLDER_H_

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

/** A new, empty folder that is deleted at the end. */
class TemporaryFolder
{
 public:
    TemporaryFolder()
    {
        std::string name{(std::filesystem::temp_directory_path() / "zoneguard-XXXXXX").string()};
        if (::mkdtemp(name.data()) == nullptr)
        {
            throw std::runtime_error{"No temporary folder"};
        }
        path_ = name;
    }
    ~TemporaryFolder()
    {
        std::error_code ignored{};
        std::filesystem::remove_all(path_, ignored);
    }
    TemporaryFolder(TemporaryFolder const&)            = delete;
    TemporaryFolder& operator=(TemporaryFolder const&) = delete;

    std::string operator/(std::string const& name) const { return (path_ / name).string(); }

 private:
    std::filesystem::path path_{};
};

inline std::string readFile(std::string const& path)
{
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, {}};
}

inline void writeFile(std::string const& path, std::string const& content)
{
    std::ofstream{path, std::ios::binary} << content;
}

#endif  // ZoneGuardAI_TESTS_TEMPORARY_FOLDER_H_
