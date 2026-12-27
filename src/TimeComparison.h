#ifndef SRC_TIME_COMPARISON
#define SRC_TIME_COMPARISON

#include <algorithm>
#include <cmath>

namespace PySysLinkBase
{
    // Whether two times are the same one, computed with different rounding (3 * 0.1 and 0.3)
    inline bool AreTimesEqual(double time1, double time2)
    {
        return std::abs(time1 - time2) <= 1e-12 * std::max(std::abs(time1), std::abs(time2));
    }
} // namespace PySysLinkBase

#endif /* SRC_TIME_COMPARISON */
