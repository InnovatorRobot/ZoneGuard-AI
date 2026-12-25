#include "core/manifest.h"

#include <cmath>
#include <filesystem>
#include <map>
#include <sstream>

#include "builtin_manifests.h"

namespace ZoneGuardAI
{
namespace Core
{
Manifest::Manifest(std::string const& onnxPath)
{
    std::filesystem::path const model{onnxPath};
    std::string const name{model.stem().string()};
    std::filesystem::path const beside{model.parent_path() / (name + ".manifest.json")};
    title_ = beside.filename().string();

    std::error_code ignored{};
    bool const own{std::filesystem::exists(beside, ignored)};
    std::string content{};
    if (!own)
    {
        std::map<std::string, char const*> const builtIn{{"detector", kDetectorManifest},
                                                         {"pose", kPoseManifest},
                                                         {"action", kActionManifest}};
        auto const found = builtIn.find(name);
        if (found == builtIn.end())
        {
            throw ModelError{title_ + " is missing"};
        }
        content = found->second;
        title_  = "the built-in description";
    }

    try
    {
        int const mode{cv::FileStorage::READ | cv::FileStorage::FORMAT_JSON};
        bool const opened{own ? file_.open(beside.string(), mode)
                              : file_.open(content, mode | cv::FileStorage::MEMORY)};
        if (!opened || !file_.root().isMap())
        {
            fail("cannot be read");
        }
    }
    catch (cv::Exception const&)
    {
        fail("cannot be read");
    }
}

void Manifest::fail(std::string const& problem) const
{
    throw ModelError{title_ + " " + problem};
}

cv::FileNode Manifest::find(std::string const& path) const
{
    cv::FileNode node{file_.root()};
    std::istringstream parts{path};
    for (std::string part{}; std::getline(parts, part, '.');)
    {
        node = node.isMap() ? node[part] : cv::FileNode{};
    }
    if (node.empty())
    {
        fail("does not have \"" + path + "\"");
    }
    return node;
}

double Manifest::number(std::string const& path, double min, double max) const
{
    cv::FileNode const node{find(path)};
    double const value{node.isInt() || node.isReal() ? node.real() : std::nan("")};
    if (!(value >= min && value <= max))
    {
        std::ostringstream range{};
        range << "needs a number from " << min << " to " << max << " for \"" << path << "\"";
        fail(range.str());
    }
    return value;
}

std::int32_t Manifest::integer(std::string const& path, std::int32_t min, std::int32_t max) const
{
    double const value{number(path, min, max)};
    if (value != std::floor(value))
    {
        fail("needs a whole number for \"" + path + "\"");
    }
    return static_cast<std::int32_t>(value);
}

std::vector<std::int32_t> Manifest::integers(std::string const& path) const
{
    std::vector<std::int32_t> values{};
    for (cv::FileNode const item : find(path))
    {
        if (!item.isInt())
        {
            fail("needs whole numbers for \"" + path + "\"");
        }
        values.push_back(static_cast<int>(item));
    }
    return values;
}

std::string Manifest::text(std::string const& path) const
{
    cv::FileNode const node{find(path)};
    if (!node.isString())
    {
        fail("needs a text for \"" + path + "\"");
    }
    return node.string();
}

std::vector<std::string> Manifest::texts(std::string const& path) const
{
    std::vector<std::string> values{};
    for (cv::FileNode const item : find(path))
    {
        if (!item.isString())
        {
            fail("needs texts for \"" + path + "\"");
        }
        values.push_back(item.string());
    }
    return values;
}

Manifest::Shape Manifest::shape(std::string const& list, std::size_t index) const
{
    cv::FileNode const items{find(list)};
    cv::FileNode const sizes{items.isSeq() && index < items.size()
                                 ? items[static_cast<int>(index)]["shape"]
                                 : cv::FileNode{}};
    if (!sizes.isSeq())
    {
        fail("does not have the shape of " + list + " " + std::to_string(index + 1U));
    }
    Shape shape{};
    for (cv::FileNode const size : sizes)
    {
        shape.push_back(size.isInt() ? static_cast<int>(size) : -1);  // names mean "any"
    }
    return shape;
}

void Manifest::check(Ort::Session const& session) const
{
    Ort::AllocatorWithDefaultOptions allocator{};
    auto const compare = [&](std::string const& list, char const* kind, std::size_t count,
                             auto const& nameOf, auto const& typeOf) {
        std::size_t const expected{find(list).size()};
        if (count != expected)
        {
            throw ModelError{"The model has " + std::to_string(count) + " " + list + ", but " +
                             title_ + " lists " + std::to_string(expected)};
        }
        for (std::size_t i{0U}; i < count; ++i)
        {
            Ort::TypeInfo const type{typeOf(i)};
            std::string const name{nameOf(i).get()};
            if (type.GetONNXType() != ONNX_TYPE_TENSOR ||
                type.GetTensorTypeAndShapeInfo().GetElementType() !=
                    ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
            {
                throw ModelError{std::string{"The "} + kind + " \"" + name +
                                 "\" of the model does not use 32-bit floating point numbers"};
            }
            Shape const actual{type.GetTensorTypeAndShapeInfo().GetShape()};
            Shape const described{shape(list, i)};
            if (!sameShape(actual, described))
            {
                throw ModelError{std::string{"The "} + kind + " \"" + name +
                                 "\" of the model has the size " + describe(actual) + ", but " +
                                 title_ + " says " + describe(described)};
            }
        }
    };
    compare("inputs", "input", session.GetInputCount(),
            [&](std::size_t i) { return session.GetInputNameAllocated(i, allocator); },
            [&](std::size_t i) { return session.GetInputTypeInfo(i); });
    compare("outputs", "output", session.GetOutputCount(),
            [&](std::size_t i) { return session.GetOutputNameAllocated(i, allocator); },
            [&](std::size_t i) { return session.GetOutputTypeInfo(i); });
}

bool sameShape(Manifest::Shape const& lhs, Manifest::Shape const& rhs)
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }
    for (std::size_t i{0U}; i < lhs.size(); ++i)
    {
        if (lhs[i] >= 0 && rhs[i] >= 0 && lhs[i] != rhs[i])
        {
            return false;
        }
    }
    return true;
}

std::string describe(Manifest::Shape const& shape)
{
    std::string text{};
    for (std::int64_t const size : shape)
    {
        text += (text.empty() ? "" : " x ") + (size < 0 ? "any" : std::to_string(size));
    }
    return text.empty() ? "nothing" : text;
}

}  // namespace Core
}  // namespace ZoneGuardAI
