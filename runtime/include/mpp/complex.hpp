#pragma once

// Complex numbers (ℂ): std::complex<double>, with the same rules as ℝ in
// scalar.hpp: operations stop with an error instead of quietly giving NaN or
// infinity. How they print is in print.hpp.

#include "core.hpp"
#include "print.hpp"
#include "scalar.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <string>

namespace mpp {

using Complex = std::complex<double>;

// î, the imaginary unit.
inline const Complex imaginary_unit{0.0, 1.0};

inline Complex div(int at, Complex a, Complex b) {
    if (b == 0.0) fail_at(at, "division by zero");
    return a / b;
}

// z^n for whole n, by repeated squaring, so i² is exactly −1.
inline Complex pow(int at, Complex base, Int exponent) {
    if (exponent < 0) {
        if (base == 0.0) fail_at(at, "0 to a negative power is undefined");
        // −exponent would overflow for the smallest Int; go one step at a time.
        return div(at, 1.0, pow(at, base, -(exponent + 1)) * base);
    }
    Complex result = 1.0;
    while (exponent > 0) {
        if (exponent & 1) result *= base;
        exponent >>= 1;
        if (exponent > 0) base *= base;
    }
    return result;
}

// The principal value of base^exponent, e^{exponent·ln(base)}.
inline Complex pow(int at, Complex base, Complex exponent) {
    if (base == 0.0) {
        if (exponent == 0.0) return 1.0;
        if (exponent.real() > 0) return 0.0;
        fail_at(at, "0 to the power " + to_text(exponent) + " is undefined");
    }
    return std::pow(base, exponent);
}

// The principal square root: the one with a positive real part.
inline Complex sqrt(int, Complex z) { return std::sqrt(z); }

// The principal n-th root, z^{1/n}.
inline Complex root(int at, Complex z, double n) {
    if (n == 0) fail_at(at, "the 0th root is undefined");
    if (z == 0.0) return 0.0;
    return std::pow(z, 1.0 / n);
}

// Equal up to rounding, as for ℝ: the distance between them is within a
// relative 1e-9 (or 1e-12 absolute near 0).
inline bool approx(Complex a, Complex b) {
    if (a == b) return true;
    const double scale = std::max(std::abs(a), std::abs(b));
    return std::abs(a - b) <= std::max(1e-9 * scale, 1e-12);
}

// --- Parts ------------------------------------------------------------------------------------

inline double re(int, Complex z) { return z.real(); }
inline double im(int, Complex z) { return z.imag(); }
inline Complex conj(int, Complex z) { return std::conj(z); }
inline double abs(int, Complex z) { return std::abs(z); }
inline double norm(int, Complex z) { return std::abs(z); }

// The angle from the positive real axis, in (−π, π].
inline double arg(int at, Complex z) {
    if (z == 0.0) fail_at(at, "arg(0) is undefined");
    return std::arg(z);
}

// --- Functions -------------------------------------------------------------------------------

inline Complex sin(int, Complex z) { return std::sin(z); }
inline Complex cos(int, Complex z) { return std::cos(z); }
inline Complex tan(int, Complex z) { return std::tan(z); }
inline Complex arcsin(int, Complex z) { return std::asin(z); }
inline Complex arccos(int, Complex z) { return std::acos(z); }
inline Complex arctan(int at, Complex z) {
    if (z == imaginary_unit || z == -imaginary_unit) {
        fail_at(at, "arctan(" + to_text(z) + ") is undefined");
    }
    return std::atan(z);
}
inline Complex sinh(int, Complex z) { return std::sinh(z); }
inline Complex cosh(int, Complex z) { return std::cosh(z); }
inline Complex tanh(int, Complex z) { return std::tanh(z); }
inline Complex exp(int, Complex z) { return std::exp(z); }

// The principal logarithm: its imaginary part is arg(z).
inline Complex ln(int at, Complex z) {
    if (z == 0.0) fail_at(at, "ln(0) is undefined");
    return std::log(z);
}
inline Complex log10(int at, Complex z) {
    if (z == 0.0) fail_at(at, "log10(0) is undefined");
    return std::log10(z);
}

}  // namespace mpp
