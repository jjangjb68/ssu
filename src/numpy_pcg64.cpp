#include "numpy_pcg64.hpp"

#include <array>

namespace iitm {
namespace {

constexpr std::uint32_t init_a = 0x43b0d7e5U;
constexpr std::uint32_t mult_a = 0x931e8875U;
constexpr std::uint32_t init_b = 0x8b51f9ddU;
constexpr std::uint32_t mult_b = 0x58f38dedU;
constexpr std::uint32_t mix_mult_l = 0xca01f9ddU;
constexpr std::uint32_t mix_mult_r = 0x4973f715U;
constexpr std::uint64_t multiplier_high = 2549297995355413924ULL;
constexpr std::uint64_t multiplier_low = 4865540595714422341ULL;

std::uint32_t hash_mix(std::uint32_t value, std::uint32_t &hash_constant) {
    value ^= hash_constant;
    hash_constant *= mult_a;
    value *= hash_constant;
    value ^= value >> 16U;
    return value;
}

std::uint32_t mix(std::uint32_t x, std::uint32_t y) {
    std::uint32_t result = mix_mult_l * x - mix_mult_r * y;
    result ^= result >> 16U;
    return result;
}

std::array<std::uint64_t, 4> seed_sequence_state(std::uint64_t seed) {
    std::array<std::uint32_t, 2> entropy = {
        static_cast<std::uint32_t>(seed),
        static_cast<std::uint32_t>(seed >> 32U)};
    const std::size_t entropy_size = entropy[1] == 0 ? 1 : 2;
    std::array<std::uint32_t, 4> pool{};
    std::uint32_t hash_constant = init_a;
    for (std::size_t i = 0; i < pool.size(); ++i) {
        pool[i] = hash_mix(i < entropy_size ? entropy[i] : 0U, hash_constant);
    }
    for (std::size_t source = 0; source < pool.size(); ++source) {
        for (std::size_t destination = 0; destination < pool.size(); ++destination) {
            if (source != destination) {
                pool[destination] = mix(
                    pool[destination],
                    hash_mix(pool[source], hash_constant));
            }
        }
    }

    std::array<std::uint32_t, 8> generated{};
    hash_constant = init_b;
    for (std::size_t i = 0; i < generated.size(); ++i) {
        std::uint32_t value = pool[i % pool.size()] ^ hash_constant;
        hash_constant *= mult_b;
        value *= hash_constant;
        value ^= value >> 16U;
        generated[i] = value;
    }
    std::array<std::uint64_t, 4> result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i] = static_cast<std::uint64_t>(generated[2 * i]) |
                    (static_cast<std::uint64_t>(generated[2 * i + 1]) << 32U);
    }
    return result;
}

void multiply_64(
    std::uint64_t x,
    std::uint64_t y,
    std::uint64_t &high,
    std::uint64_t &low) {
    const std::uint64_t x0 = x & 0xffffffffULL;
    const std::uint64_t x1 = x >> 32U;
    const std::uint64_t y0 = y & 0xffffffffULL;
    const std::uint64_t y1 = y >> 32U;
    const std::uint64_t w0 = x0 * y0;
    const std::uint64_t t = x1 * y0 + (w0 >> 32U);
    std::uint64_t w1 = t & 0xffffffffULL;
    const std::uint64_t w2 = t >> 32U;
    w1 += x0 * y1;
    high = x1 * y1 + w2 + (w1 >> 32U);
    low = x * y;
}

std::uint64_t rotate_right(std::uint64_t value, unsigned int rotation) {
    return (value >> rotation) | (value << ((-rotation) & 63U));
}

}  // namespace

NumpyPcg64::NumpyPcg64(std::uint64_t seed) {
    const auto initialized = seed_sequence_state(seed);
    const UInt128 initial_state{initialized[0], initialized[1]};
    const UInt128 initial_sequence{initialized[2], initialized[3]};
    increment_.high = (initial_sequence.high << 1U) |
                      (initial_sequence.low >> 63U);
    increment_.low = (initial_sequence.low << 1U) | 1U;
    state_ = {};
    step();
    const std::uint64_t old_low = state_.low;
    state_.low += initial_state.low;
    state_.high += initial_state.high + (state_.low < old_low ? 1ULL : 0ULL);
    step();
}

void NumpyPcg64::step() {
    std::uint64_t product_high = 0;
    std::uint64_t product_low = 0;
    multiply_64(state_.low, multiplier_low, product_high, product_low);
    product_high += state_.high * multiplier_low + state_.low * multiplier_high;
    const std::uint64_t old_low = product_low;
    state_.low = product_low + increment_.low;
    state_.high = product_high + increment_.high +
                  (state_.low < old_low ? 1ULL : 0ULL);
}

NumpyPcg64::result_type NumpyPcg64::operator()() {
    step();
    return rotate_right(
        state_.high ^ state_.low,
        static_cast<unsigned int>(state_.high >> 58U));
}

}  // namespace iitm
