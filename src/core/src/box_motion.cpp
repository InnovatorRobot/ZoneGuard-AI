#include "core/box_motion.h"

#include <algorithm>
#include <cmath>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
// Typical sizes of errors, in lengths of the person.
constexpr double kBoxError{0.03};         // a measured box, compared with the real one
constexpr double kFirstSpeed{1.5};        // per second, of somebody who was just found
constexpr double kAcceleration{2.5};      // per second squared; free fall is about 6
constexpr double kSizeChange{0.6};        // in one second
constexpr double kSpeedFadeSeconds{2.0};  // until about a third of the speed is left

double square(double value)
{
    return value * value;
}
}  // namespace

BoxMotion::BoxMotion(cv::Vec4f const& box)
{
    width_.value  = std::max(1.0, static_cast<double>(box[2]) - box[0]);
    height_.value = std::max(1.0, static_cast<double>(box[3]) - box[1]);
    x_.position   = (static_cast<double>(box[0]) + box[2]) / 2.0;
    y_.position   = (static_cast<double>(box[1]) + box[3]) / 2.0;

    double const boxError{square(kBoxError * personSize())};
    x_.positionError = y_.positionError = boxError;
    x_.speedError = y_.speedError = square(kFirstSpeed * personSize());
    width_.error = height_.error = boxError;
}

double BoxMotion::personSize() const
{
    // The longer side stays about the same when somebody falls over.
    return std::max(width_.value, height_.value);
}

void BoxMotion::advance(double elapsedMs)
{
    double const seconds{std::max(0.0, elapsedMs) / 1000.0};
    double const acceleration{square(kAcceleration * personSize())};
    x_.advance(seconds, acceleration);
    y_.advance(seconds, acceleration);

    double const sizeChange{square(kSizeChange * personSize()) * seconds};
    width_.error += sizeChange;
    height_.error += sizeChange;
}

void BoxMotion::correct(cv::Vec4f const& measured)
{
    double const error{square(kBoxError * personSize())};
    x_.correct((static_cast<double>(measured[0]) + measured[2]) / 2.0, error);
    y_.correct((static_cast<double>(measured[1]) + measured[3]) / 2.0, error);
    width_.correct(std::max(1.0, static_cast<double>(measured[2]) - measured[0]), error);
    height_.correct(std::max(1.0, static_cast<double>(measured[3]) - measured[1]), error);
}

cv::Vec4f BoxMotion::box() const
{
    return {static_cast<float>(x_.position - width_.value / 2.0),
            static_cast<float>(y_.position - height_.value / 2.0),
            static_cast<float>(x_.position + width_.value / 2.0),
            static_cast<float>(y_.position + height_.value / 2.0)};
}

void BoxMotion::Moving::advance(double seconds, double accelerationError)
{
    // A fading speed covers less than speed * seconds.
    double const remaining{std::exp(-seconds / kSpeedFadeSeconds)};
    double const travel{kSpeedFadeSeconds * (1.0 - remaining)};

    position += speed * travel;
    speed *= remaining;

    // An unknown acceleration a adds a * t^2 / 2 to the position and a * t to the speed.
    double const pushed{square(seconds) / 2.0};
    positionError += 2.0 * travel * sharedError + square(travel) * speedError +
                     square(pushed) * accelerationError;
    sharedError = remaining * (sharedError + travel * speedError) +
                  pushed * seconds * accelerationError;
    speedError = square(remaining) * speedError + square(seconds) * accelerationError;
}

void BoxMotion::Moving::correct(double measured, double measurementError)
{
    double const total{positionError + measurementError};
    double const trust{positionError / total};
    double const speedTrust{sharedError / total};
    double const surprise{measured - position};

    position += trust * surprise;
    speed += speedTrust * surprise;

    speedError -= speedTrust * sharedError;
    sharedError *= 1.0 - trust;
    positionError *= 1.0 - trust;
}

void BoxMotion::Drifting::correct(double measured, double measurementError)
{
    double const trust{error / (error + measurementError)};
    value += trust * (measured - value);
    error *= 1.0 - trust;
}

}  // namespace Core
}  // namespace ZoneGuardAI
