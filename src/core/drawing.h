#ifndef ZoneGuardAI_CORE_DRAWING_H_
#define ZoneGuardAI_CORE_DRAWING_H_

#include <string>

#include <opencv2/core.hpp>

#include "core/types.h"

namespace ZoneGuardAI
{
namespace Core
{
/** What is shown about one person on the picture of the Qt app. */
struct PersonDrawing
{
    cv::Vec4f box{};  // x1, y1, x2, y2
    Pose pose{};
    std::string text{};
    ActionKind kind{ActionKind::Other};
    bool isAlert{false};
};

/** Draws the box, the body and a sign with the text. */
void draw(cv::Mat& canvas, PersonDrawing const& person);

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_DRAWING_H_
