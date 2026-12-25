#include "core/kalman_filter.h"

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::KalmanFilter;

// Somebody walks 4 pixels to the right per step.
TEST(KalmanFilter, LearnsTheSpeedAndPredictsTheNextPosition)
{
    KalmanFilter const filter{};
    cv::Mat mean{};
    cv::Mat covariance{};
    filter.initiate({100.0, 200.0, 0.5, 180.0}, mean, covariance);
    for (int i{1}; i <= 50; ++i)
    {
        filter.predict(mean, covariance);
        filter.update(mean, covariance, {100.0 + 4.0 * i, 200.0, 0.5, 180.0});
    }
    EXPECT_NEAR(mean.at<double>(4, 0), 4.0, 0.2);
    filter.predict(mean, covariance);
    EXPECT_NEAR(mean.at<double>(0, 0), 304.0, 1.0);
    EXPECT_NEAR(mean.at<double>(1, 0), 200.0, 0.1);
}

TEST(KalmanFilter, UncertaintyGrowsUntilThePersonIsSeenAgain)
{
    KalmanFilter const filter{};
    cv::Mat mean{};
    cv::Mat covariance{};
    filter.initiate({100.0, 200.0, 0.5, 180.0}, mean, covariance);
    double const start{covariance.at<double>(0, 0)};
    filter.predict(mean, covariance, 10.0);
    double const unseen{covariance.at<double>(0, 0)};
    EXPECT_GT(unseen, start);
    filter.update(mean, covariance, {100.0, 200.0, 0.5, 180.0});
    EXPECT_LT(covariance.at<double>(0, 0), unseen);
}
}  // namespace
