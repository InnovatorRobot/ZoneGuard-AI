#include "core/drawing.h"

#include <algorithm>
#include <vector>

#include <opencv2/imgproc.hpp>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// OpenCV colours are blue, green, red.
cv::Scalar const kCalm{110, 170, 60};
cv::Scalar const kLying{0, 200, 255};
cv::Scalar const kAlarm{0, 0, 255};
cv::Scalar const kBody{245, 245, 245};
cv::Scalar const kLightText{255, 255, 255};
cv::Scalar const kDarkText{30, 30, 30};

// Joints less certain than this are often at a wrong place.
constexpr float kMinJointScore{0.05F};

// The body as lines from joint to joint, see kJointsPerPose. 13 is the neck.
std::vector<std::vector<std::size_t>> const kLimbs{
    {0, 13},          // head
    {13, 1, 3, 5},    // left arm
    {13, 2, 4, 6},    // right arm
    {13, 7, 9, 11},   // left leg
    {13, 8, 10, 12},  // right leg
};

cv::Scalar colorOf(PersonDrawing const& person)
{
    if (person.isAlert || person.kind == ActionKind::Fall)
    {
        return kAlarm;
    }
    return person.kind == ActionKind::Lying ? kLying : kCalm;
}

void drawBody(cv::Mat& canvas, PoseKeypoints const& joints)
{
    if (joints.size() < kJointsPerPose)
    {
        return;
    }
    for (std::vector<std::size_t> const& limb : kLimbs)
    {
        for (std::size_t i{1U}; i < limb.size(); ++i)
        {
            PoseKeypoint const& from{joints[limb[i - 1U]]};
            PoseKeypoint const& to{joints[limb[i]]};
            if (std::min(from.score, to.score) > kMinJointScore)
            {
                cv::line(canvas,
                         cv::Point2f{from.x, from.y},
                         cv::Point2f{to.x, to.y},
                         kBody,
                         2,
                         cv::LINE_AA);
            }
        }
    }
}
}  // namespace

void draw(cv::Mat& canvas, PersonDrawing const& person)
{
    cv::Scalar const color{colorOf(person)};
    drawBody(canvas, person.pose.keypoints);

    cv::Rect const box{cv::Point2f{person.box[0], person.box[1]},
                       cv::Point2f{person.box[2], person.box[3]}};
    cv::rectangle(canvas, box, color, person.isAlert ? 3 : 2, cv::LINE_AA);

    // The sign stands on the box, moved if it would reach over the edge of the picture.
    constexpr int kFont{cv::FONT_HERSHEY_DUPLEX};
    constexpr double kSize{0.5};
    constexpr int kSpace{5};
    int below{0};
    cv::Size const text{cv::getTextSize(person.text, kFont, kSize, 1, &below)};
    cv::Size const sign{text.width + 2 * kSpace, text.height + below + 2 * kSpace};
    cv::Point const corner{std::max(0, std::min(box.x, canvas.cols - sign.width)),
                           std::max(0, box.y - sign.height)};
    cv::rectangle(canvas, cv::Rect{corner, sign}, color, cv::FILLED);
    cv::putText(canvas,
                person.text,
                corner + cv::Point{kSpace, kSpace + text.height},
                kFont,
                kSize,
                color == kLying ? kDarkText : kLightText,
                1,
                cv::LINE_AA);
}

}  // namespace Core
}  // namespace ZoneGuardAI
