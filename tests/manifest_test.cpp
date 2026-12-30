#include "core/manifest.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "core/action_recognizer.h"
#include "core/pipeline.h"

namespace
{
namespace fs = std::filesystem;
using ZoneGuardAI::Core::Pipeline;

fs::path const kModels{fs::path{ZONEGUARD_TEST_DATA} / "clean"};
fs::path const kManifests{ZONEGUARD_MANIFESTS};

/** A folder with models that fit; the tests then change one thing. */
class ModelSettings : public ::testing::Test
{
 protected:
    void SetUp() override
    {
        fs::path const base{fs::temp_directory_path() / "zoneguard-models-"};
        folder_ = base.string() + ::testing::UnitTest::GetInstance()->current_test_info()->name();
        fs::remove_all(folder_);
        fs::create_directories(folder_);
        for (std::string const name : {"detector", "pose", "action"})
        {
            fs::copy_file(kModels / (name + ".onnx"), folder_ / (name + ".onnx"));
            fs::copy_file(kManifests / (name + ".manifest.json"),
                          folder_ / (name + ".manifest.json"));
        }
    }

    void TearDown() override { fs::remove_all(folder_); }

    /** Replaces a part of a manifest, which must exist. */
    void change(std::string const& name, std::string const& from, std::string const& to)
    {
        fs::path const path{folder_ / (name + ".manifest.json")};
        std::stringstream content{};
        content << std::ifstream{path}.rdbuf();
        std::string text{content.str()};
        std::size_t const at{text.find(from)};
        ASSERT_NE(at, std::string::npos) << from;
        write(name, text.replace(at, from.size(), to));
    }

    void write(std::string const& name, std::string const& content)
    {
        std::ofstream{folder_ / (name + ".manifest.json")} << content;
    }

    /** Loads the models and returns why the only unusable one is rejected. */
    std::string reason()
    {
        Pipeline pipeline{};
        pipeline.loadModels(folder_.string());
        if (pipeline.modelProblems().empty())
        {
            return "accepted";
        }
        EXPECT_EQ(pipeline.modelProblems().size(), 1U);
        return pipeline.modelProblems().front().reason;
    }

    fs::path folder_{};
};

TEST_F(ModelSettings, MatchingModelsAreAccepted)
{
    EXPECT_EQ(reason(), "accepted");
}

TEST_F(ModelSettings, WithoutManifestsTheBuiltInOnesAreUsed)
{
    for (std::string const name : {"detector", "pose", "action"})
    {
        fs::remove(folder_ / (name + ".manifest.json"));
    }
    EXPECT_EQ(reason(), "accepted");
    fs::copy_file(folder_ / "pose.onnx",
                  folder_ / "detector.onnx",
                  fs::copy_options::overwrite_existing);
    EXPECT_EQ(reason(),
              "The input \"input\" of the model has the size any x 3 x 256 x 192, but the "
              "built-in description says 1 x 3 x 416 x 416");
}

TEST_F(ModelSettings, AModelOfAnotherSizeIsRejected)
{
    change("detector", "416,", "640,");  // the first one is the height
    EXPECT_EQ(reason(),
              "The input \"images\" of the model has the size 1 x 3 x 416 x 416, but "
              "detector.manifest.json says 1 x 3 x 640 x 416");
}

TEST_F(ModelSettings, SwappedModelsAreRejected)
{
    fs::copy_file(folder_ / "detector.onnx",
                  folder_ / "action.onnx",
                  fs::copy_options::overwrite_existing);
    EXPECT_EQ(reason(), "The model has 1 inputs, but action.manifest.json lists 2");
}

TEST_F(ModelSettings, ADamagedModelIsRejected)
{
    std::ofstream{folder_ / "pose.onnx"} << "nothing useful";
    EXPECT_EQ(reason(), "The file is damaged, incomplete or not a model");
}

TEST_F(ModelSettings, ADamagedManifestIsRejected)
{
    for (std::string const content : {"", "hello", "[]", "{\"name\": broken", "{\"a\": [1, 2"})
    {
        write("pose", content);
        EXPECT_EQ(reason(), "pose.manifest.json cannot be read") << content;
    }
}

TEST_F(ModelSettings, MissingAndImpossibleValuesAreNamed)
{
    change("detector", "conf_thres\": 0.45", "conf_thres\": 45");
    EXPECT_EQ(reason(),
              "detector.manifest.json needs a number from 0 to 1 for "
              "\"postprocessing.conf_thres\"");
    change("detector", "conf_thres\"", "limit\"");
    EXPECT_EQ(reason(),
              "detector.manifest.json does not have \"postprocessing.conf_thres\"");
}

TEST_F(ModelSettings, ClassNamesMustFitTheModel)
{
    change("action", "\"Walking\",", "");
    EXPECT_EQ(reason(),
              "action.manifest.json has 6 class names, but the model has the output 1 x 7");
}

TEST_F(ModelSettings, FallClassesMustBeClassNames)
{
    change("action", "\"Fall Down\"", "\"Falling\"");  // the first one is the class name
    EXPECT_EQ(reason(),
              "action.manifest.json has the fall class \"Fall Down\", which is not a class name");
}

TEST_F(ModelSettings, PoseMustKeepTheJointsOfTheActionModel)
{
    change("pose", "15,\n      16", "15,\n      17");
    EXPECT_EQ(reason(), "pose.manifest.json keeps joint 17, but the model has 17");
}
}  // namespace
