#include "core/quiet_scene.h"

#include <gtest/gtest.h>
#include <opencv2/imgproc.hpp>

namespace
{
using ZoneGuardAI::Core::QuietScene;

constexpr double kFrameMs{40.0};

/** A room with a little noise, like that of a real camera. */
cv::Mat room(int brightness = 120)
{
    cv::Mat picture(720, 1280, CV_8UC3, cv::Scalar::all(brightness));
    cv::rectangle(picture, {200, 300, 400, 200}, cv::Scalar{90, 110, 60}, cv::FILLED);
    cv::Mat noise(picture.size(), CV_8UC3);
    cv::randn(noise, cv::Scalar::all(20), cv::Scalar::all(8));
    cv::add(picture, noise, picture);
    return picture;
}

/** How many of `count` pictures are looked at. */
int looks(QuietScene& scene, int count, bool nobody = true)
{
    int result{0};
    for (int i{0}; i < count; ++i)
    {
        if (scene.mustLook(room(), kFrameMs))
        {
            ++result;
            scene.looked(nobody);
        }
    }
    return result;
}

TEST(QuietScene, LooksTwiceASecondInAnEmptyRoom)
{
    QuietScene scene{};
    EXPECT_LE(looks(scene, 25), 7);  // the first ones to be sure
    int const tenSeconds{looks(scene, 250)};
    EXPECT_GE(tenSeconds, 18);
    EXPECT_LE(tenSeconds, 21);
}

TEST(QuietScene, LooksAtEveryPictureWhileSomebodyIsThere)
{
    QuietScene scene{};
    EXPECT_EQ(looks(scene, 50, false), 50);
}

TEST(QuietScene, LooksAtOnceWhenSomebodyAppears)
{
    QuietScene scene{};
    looks(scene, 50);
    // The smallest person who should be found, in a colour close to the wall.
    cv::Mat picture{room()};
    picture(cv::Rect{900, 400, 24, 72}) -= cv::Scalar::all(20);
    ASSERT_TRUE(scene.mustLook(picture, kFrameMs));
    scene.looked(true);
    // Not found in the first picture: the next ones are looked at as well.
    for (int i{0}; i < 3; ++i)
    {
        EXPECT_TRUE(scene.mustLook(picture, kFrameMs));
        scene.looked(true);
    }
}

TEST(QuietScene, LooksWhenTheLightOrTheSizeChanges)
{
    QuietScene scene{};
    looks(scene, 50);
    EXPECT_TRUE(scene.mustLook(room(80), kFrameMs));
    scene.looked(true);
    cv::Mat other{};
    cv::resize(room(200), other, {640, 480});
    EXPECT_TRUE(scene.mustLook(other, kFrameMs));
}
}  // namespace
