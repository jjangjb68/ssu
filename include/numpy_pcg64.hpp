#ifndef IITM_NUMPY_PCG64_HPP
#define IITM_NUMPY_PCG64_HPP

#include <cstdint>
#include <limits>

namespace iitm {

// NumPy SeedSequence + PCG XSL-RR 128/64 raw-bit compatible engine.
class NumpyPcg64 {
public:
    using result_type = std::uint64_t;

    explicit NumpyPcg64(std::uint64_t seed = 0);

    static constexpr result_type min() {
        return std::numeric_limits<result_type>::min();
    }
    static constexpr result_type max() {
        return std::numeric_limits<result_type>::max();
    }
    result_type operator()();

private:
    struct UInt128 {
        std::uint64_t high = 0;
        std::uint64_t low = 0;
    };

    UInt128 state_;
    UInt128 increment_;

    void step();
};

}  // namespace iitm

#endif
