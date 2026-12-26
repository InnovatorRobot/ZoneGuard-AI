#ifndef ZoneGuardAI_CORE_MANIFEST_H_
#define ZoneGuardAI_CORE_MANIFEST_H_

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include <onnxruntime_cxx_api.h>
#include <opencv2/core.hpp>

namespace ZoneGuardAI
{
namespace Core
{
/** Why a model cannot be used, in words for the user. */
class ModelError : public std::runtime_error
{
 public:
    using std::runtime_error::runtime_error;
};

/**
 * The description of a model: its sizes, limits and class names.
 *
 * It is read from `<name>.manifest.json` beside `<name>.onnx`. Without that file,
 * the description in `models/onnx` of this repository is used, which is built into
 * the program. Every value that is asked for must exist; otherwise a ModelError
 * says which one is wrong.
 *
 * Values are found by their path, such as "postprocessing.conf_thres".
 */
class Manifest
{
 public:
    explicit Manifest(std::string const& onnxPath);

    /** What to call the description in messages. */
    std::string const& title() const { return title_; }

    double number(std::string const& path, double min, double max) const;
    std::int32_t integer(std::string const& path, std::int32_t min, std::int32_t max) const;
    std::vector<std::int32_t> integers(std::string const& path) const;
    std::string text(std::string const& path) const;
    std::vector<std::string> texts(std::string const& path) const;

    /** A size of an input or output; -1 stands for "any". */
    using Shape = std::vector<std::int64_t>;
    Shape inputShape(std::size_t index) const { return shape("inputs", index); }
    Shape outputShape(std::size_t index) const { return shape("outputs", index); }

    /** Compares the number and the shapes of all inputs and outputs with the model. */
    void check(Ort::Session const& session) const;

    /** Throws a ModelError that starts with the title. */
    [[noreturn]] void fail(std::string const& problem) const;

 private:
    cv::FileNode find(std::string const& path) const;
    Shape shape(std::string const& list, std::size_t index) const;

    std::string title_{};
    cv::FileStorage file_{};
};

/** Whether two shapes agree. Unknown sizes agree with every size. */
bool sameShape(Manifest::Shape const& lhs, Manifest::Shape const& rhs);

/** For example "1 x 3 x 384 x 384". */
std::string describe(Manifest::Shape const& shape);

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_MANIFEST_H_
