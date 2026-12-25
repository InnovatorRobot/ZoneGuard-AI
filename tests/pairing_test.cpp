#include "core/pairing.h"

#include <algorithm>
#include <random>

#include <gtest/gtest.h>

namespace
{
using ZoneGuardAI::Core::bestPairs;
using Scores = std::vector<std::vector<double>>;

/** The best sum, found by trying everything. */
double bestSum(Scores const& scores, std::size_t row, std::vector<bool>& used)
{
    if (row == scores.size())
    {
        return 0.0;
    }
    double best{bestSum(scores, row + 1U, used)};
    for (std::size_t column{0U}; column < used.size(); ++column)
    {
        if (!used[column] && scores[row][column] > 0.0)
        {
            used[column] = true;
            best = std::max(best, scores[row][column] + bestSum(scores, row + 1U, used));
            used[column] = false;
        }
    }
    return best;
}

TEST(Pairing, FindsTheBestSum)
{
    std::mt19937 random{1U};
    std::uniform_int_distribution<std::size_t> size{0U, 6U};
    // Coarse steps, so that equal scores and scores of zero are common.
    std::uniform_int_distribution<int> tenth{-3, 10};
    for (int run{0}; run < 3000; ++run)
    {
        std::size_t const columns{size(random)};
        Scores scores(size(random), std::vector<double>(columns));
        for (auto& row : scores)
        {
            std::generate(row.begin(), row.end(), [&] { return tenth(random) / 10.0; });
        }

        std::vector<bool> used(columns, false);
        double sum{0.0};
        auto const pairs{bestPairs(scores)};
        ASSERT_EQ(pairs.size(), scores.size());
        for (std::size_t row{0U}; row < pairs.size(); ++row)
        {
            if (pairs[row])
            {
                ASSERT_LT(*pairs[row], columns);
                ASSERT_FALSE(used[*pairs[row]]) << "used twice";
                used[*pairs[row]] = true;
                ASSERT_GT(scores[row][*pairs[row]], 0.0);
                sum += scores[row][*pairs[row]];
            }
        }
        std::vector<bool> unused(columns, false);
        ASSERT_NEAR(sum, bestSum(scores, 0U, unused), 1e-6) << "run " << run;
    }
}
}  // namespace
