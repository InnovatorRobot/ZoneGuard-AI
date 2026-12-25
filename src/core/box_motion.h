#ifndef ZoneGuardAI_CORE_BOX_MOTION_H_
#define ZoneGuardAI_CORE_BOX_MOTION_H_

#include <opencv2/core.hpp>

namespace ZoneGuardAI
{
namespace Core
{
/**
 * Where a person's box is, and where it will be next.
 *
 * The centre moves with a speed that is learned from the measurements. The speed
 * fades while nobody measures, because people stop or turn and do not glide on.
 * Width and height are only smoothed: they change when somebody bends or falls,
 * but not at a steady speed. All limits are relative to the size of the person, so
 * that they fit people near to and far from the camera, and per second, so that
 * they fit every frame rate.
 */
class BoxMotion
{
 public:
    /** Starts at rest. Boxes are (left, top, right, bottom) in pixels. */
    explicit BoxMotion(cv::Vec4f const& box);

    void advance(double elapsedMs);
    void correct(cv::Vec4f const& measured);

    cv::Vec4f box() const;
    /** Pixels per second. */
    cv::Point2d speed() const { return {x_.speed, y_.speed}; }

 private:
    /** One coordinate of the centre: a Kalman filter for position and speed. */
    struct Moving
    {
        double position{0.0};
        double speed{0.0};
        // How uncertain both are (variances), and how much they go together.
        double positionError{0.0};
        double sharedError{0.0};
        double speedError{0.0};

        void advance(double seconds, double accelerationError);
        void correct(double measured, double measurementError);
    };

    /** Width or height: a Kalman filter for a value that drifts. */
    struct Drifting
    {
        double value{0.0};
        double error{0.0};

        void correct(double measured, double measurementError);
    };

    double personSize() const;

    Moving x_{};
    Moving y_{};
    Drifting width_{};
    Drifting height_{};
};

}  // namespace Core
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_CORE_BOX_MOTION_H_
