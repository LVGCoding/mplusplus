#pragma once

// Random numbers: random(), randint(a, b), poisson(λ), binomial(n, p),
// normal(μ, σ), and seed(n) to make a run repeatable. Every program shares one
// generator, seeded from the system unless seed(n) is called.

#include "core.hpp"
#include "scalar.hpp"

#include <random>

namespace mpp {

inline std::mt19937_64& generator() {
    static std::mt19937_64 engine{std::random_device{}()};
    return engine;
}

// seed(n): the same n gives the same random numbers on every run.
inline void seed(int, Int n) { generator().seed(static_cast<std::uint64_t>(n)); }

// random(): a real number from 0 up to (not including) 1.
inline double random(int) { return std::uniform_real_distribution<double>(0.0, 1.0)(generator()); }

// randint(a, b): a whole number from a to b, both included.
inline Int randint(int at, Int a, Int b) {
    if (a > b) {
        fail_at(at, "randint(a, b) needs a ≤ b, but " + to_text(a) + " > " + to_text(b));
    }
    return std::uniform_int_distribution<Int>(a, b)(generator());
}

// poisson(λ): how many events happen when λ are expected.
inline Int poisson(int at, double lambda) {
    if (!(lambda >= 0) || lambda == infinity) {
        fail_at(at, "poisson(λ) needs a finite λ ≥ 0, but λ is " + to_text(lambda));
    }
    if (lambda == 0) return 0;
    return std::poisson_distribution<Int>(lambda)(generator());
}

// binomial(n, p): how many of n tries succeed, each with chance p.
inline Int binomial(int at, Int n, double p) {
    if (n < 0) {
        fail_at(at, "binomial(n, p) needs n ≥ 0, but n is " + to_text(n));
    }
    if (!(p >= 0 && p <= 1)) {
        fail_at(at, "binomial(n, p) needs 0 ≤ p ≤ 1, but p is " + to_text(p));
    }
    return std::binomial_distribution<Int>(n, p)(generator());
}

// normal(μ, σ): a real number from the bell curve with mean μ and standard
// deviation σ.
inline double normal(int at, double mean, double sd) {
    if (!(sd >= 0) || sd == infinity) {
        fail_at(at, "normal(μ, σ) needs a finite σ ≥ 0, but σ is " + to_text(sd));
    }
    if (sd == 0) return mean;
    return std::normal_distribution<double>(mean, sd)(generator());
}

}  // namespace mpp
