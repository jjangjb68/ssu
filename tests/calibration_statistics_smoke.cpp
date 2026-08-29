#include "calibration.hpp"

#include <cassert>
#include <cmath>

int main() {
    const auto empty = iitm::summarize_calibration_metric({});
    assert(empty.n == 0);

    const auto singleton = iitm::summarize_calibration_metric({7.5});
    assert(singleton.n == 1);
    assert(singleton.mean == 7.5);
    assert(singleton.ci95_lower == 7.5);
    assert(singleton.ci95_upper == 7.5);

    const auto pair = iitm::summarize_calibration_metric({1.0, 3.0});
    assert(pair.n == 2);
    assert(std::abs(pair.mean - 2.0) < 1e-12);
    assert(std::abs(pair.sample_standard_deviation - std::sqrt(2.0)) < 1e-12);
    assert(std::abs(pair.ci95_lower - (2.0 - 12.7062047364)) < 1e-9);
    assert(std::abs(pair.ci95_upper - (2.0 + 12.7062047364)) < 1e-9);
    return 0;
}
