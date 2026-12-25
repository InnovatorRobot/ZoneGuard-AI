#include "core/pairing.h"

#include <limits>

namespace ZoneGuardAI
{
namespace Core
{
namespace
{
constexpr double kUnreachable{-std::numeric_limits<double>::infinity()};
// Ignores gains that are only rounding, which could otherwise go round in circles.
constexpr double kMinGain{1e-9};
}  // namespace

// Adds one pair at a time, always with the change that raises the sum the most. A
// change may move rows that already have a column to another one: a free row takes
// the column of a second row, which takes that of a third, and so on to a free column.
std::vector<std::optional<std::size_t>> bestPairs(std::vector<std::vector<double>> const& scores)
{
    std::size_t const rows{scores.size()};
    std::size_t const columns{rows == 0U ? 0U : scores.front().size()};
    std::vector<std::optional<std::size_t>> columnOf(rows);
    std::vector<std::optional<std::size_t>> rowOf(columns);

    while (true)
    {
        // The highest gain with which each row can be without a column, and each
        // column can be given to the row in `takenBy`.
        std::vector<double> rowGain(rows, kUnreachable);
        std::vector<double> columnGain(columns, kUnreachable);
        std::vector<std::size_t> takenBy(columns, 0U);
        for (std::size_t row{0U}; row < rows; ++row)
        {
            if (!columnOf[row])
            {
                rowGain[row] = 0.0;
            }
        }

        // Every round makes the possible chains one row longer.
        bool changed{true};
        for (std::size_t round{0U}; round < rows && changed; ++round)
        {
            changed = false;
            for (std::size_t row{0U}; row < rows; ++row)
            {
                for (std::size_t column{0U}; column < columns; ++column)
                {
                    double const gain{rowGain[row] + scores[row][column]};
                    if (scores[row][column] <= 0.0 || columnOf[row] == column ||
                        gain <= columnGain[column] + kMinGain)
                    {
                        continue;
                    }
                    columnGain[column] = gain;
                    takenBy[column]    = row;
                    changed            = true;
                    if (rowOf[column])
                    {
                        rowGain[*rowOf[column]] = gain - scores[*rowOf[column]][column];
                    }
                }
            }
        }

        std::optional<std::size_t> best{};
        for (std::size_t column{0U}; column < columns; ++column)
        {
            if (!rowOf[column] && columnGain[column] > (best ? columnGain[*best] : kMinGain))
            {
                best = column;
            }
        }
        if (!best)
        {
            return columnOf;
        }

        // Follow the chain back to the row that was free.
        std::optional<std::size_t> column{best};
        while (column)
        {
            std::size_t const row{takenBy[*column]};
            std::optional<std::size_t> const previous{columnOf[row]};
            columnOf[row]  = column;
            rowOf[*column] = row;
            column         = previous;
        }
    }
}

}  // namespace Core
}  // namespace ZoneGuardAI
