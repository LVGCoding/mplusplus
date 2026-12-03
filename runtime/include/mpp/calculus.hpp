#pragma once

// Numerical calculus: integrals (∫_a^b f(x) dx) and derivatives (d/dx f,
// f′(a)). The compiler passes the function as a lambda of one real variable,
// giving ℝ or ℂ; a complex function is done part by part.

#include "complex.hpp"
#include "core.hpp"
#include "print.hpp"

#include <boost/math/quadrature/tanh_sinh.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <string>
#include <type_traits>

namespace mpp {

namespace detail {

// ∫_a^b f by tanh-sinh quadrature, which also takes infinite limits and
// functions that blow up at the ends (∫_0^1 1/√x dx).
template <class F>
double integrate_real(int at, const F& f, double a, double b) {
    if (std::isnan(a) || std::isnan(b)) fail_at(at, "an integral's limits must be numbers");
    if (a == b) return 0;
    if (a > b) return -integrate_real(at, f, b, a);
    static const boost::math::quadrature::tanh_sinh<double> quadrature;
    double result = 0;
    double error = 0;
    try {
        result = quadrature.integrate(f, a, b, 1e-9, &error);
    } catch (const Error&) {
        throw;  // the function itself failed, e.g. √ of a negative number
    } catch (const std::exception&) {
        fail_at(at, "this integral can't be worked out: the function isn't finite on the "
                    "interval, or the integral doesn't converge");
    }
    if (!std::isfinite(result) || !(error <= 1e-6 * std::max(1.0, std::abs(result)))) {
        fail_at(at, "this integral doesn't converge (or the function is too rough to integrate "
                    "accurately)");
    }
    return result;
}

// f′(x) or f″(x) by Ridders' method: a central difference,
//   (f(x+h) − f(x−h)) / 2h   or   (f(x+h) − 2f(x) + f(x−h)) / h²,
// for shrinking h, extrapolated to h = 0, stopping when rounding starts to
// win. Much more accurate than any single step.
template <class F>
double ridders(const F& f, double x, int order, double h) {
    constexpr int SIZE = 10;
    constexpr double SHRINK = 1.4;
    double table[SIZE][SIZE];
    const double fx = order == 2 ? f(x) : 0.0;
    auto difference = [&](double step) {
        const double exact = (x + step) - x;  // a step that is exactly representable
        return order == 1 ? (f(x + exact) - f(x - exact)) / (2 * exact)
                          : (f(x + exact) - 2 * fx + f(x - exact)) / (exact * exact);
    };
    table[0][0] = difference(h);
    double best = table[0][0];
    double error = std::numeric_limits<double>::infinity();
    for (int i = 1; i < SIZE; ++i) {
        h /= SHRINK;
        table[0][i] = difference(h);
        double factor = SHRINK * SHRINK;
        for (int j = 1; j <= i; ++j) {
            table[j][i] = (table[j - 1][i] * factor - table[j - 1][i - 1]) / (factor - 1);
            factor *= SHRINK * SHRINK;
            const double estimate = std::max(std::abs(table[j][i] - table[j - 1][i]),
                                             std::abs(table[j][i] - table[j - 1][i - 1]));
            if (estimate <= error) {
                error = estimate;
                best = table[j][i];
            }
        }
        if (std::abs(table[i][i] - table[i - 1][i - 1]) >= 2 * error) break;
    }
    return best;
}

// f′(x) or f″(x), stopping with an error if it can't be worked out.
template <class F>
double derivative_real(int at, const F& f, double x, int order) {
    if (!std::isfinite(x)) fail_at(at, "a derivative needs a finite point, not " + to_text(x));
    double result = 0;
    try {
        // Start with a step a tenth of x's size; if the function fails
        // that far away (ln′ near 0), try again closer.
        double h = 0.1 * std::max(std::abs(x), 0.01);
        for (int attempt = 0;; ++attempt) {
            try {
                result = ridders(f, x, order, h);
                break;
            } catch (const Error&) {
                if (attempt == 6) throw;
                h /= 10;
            }
        }
    } catch (const Error& error) {
        // Without the advice after "; ", which is about the function, not this.
        const std::string message = error.what();
        fail_at(at, "the derivative at " + to_text(x) + " can't be worked out: near it, " +
                        message.substr(0, message.find("; ")));
    }
    if (!std::isfinite(result)) {
        fail_at(at, "the derivative at " + to_text(x) + " isn't finite");
    }
    return result;
}

}  // namespace detail

template <class F>
auto integrate(int at, const F& f, double a, double b) {
    if constexpr (std::is_same_v<std::invoke_result_t<const F&, double>, Complex>) {
        const double re = detail::integrate_real(at, [&](double x) { return f(x).real(); }, a, b);
        const double im = detail::integrate_real(at, [&](double x) { return f(x).imag(); }, a, b);
        return Complex(re, im);
    } else {
        return detail::integrate_real(at, [&](double x) { return double(f(x)); }, a, b);
    }
}

template <class F>
auto derivative(int at, const F& f, double x, int order) {
    if constexpr (std::is_same_v<std::invoke_result_t<const F&, double>, Complex>) {
        const double re =
            detail::derivative_real(at, [&](double t) { return f(t).real(); }, x, order);
        const double im =
            detail::derivative_real(at, [&](double t) { return f(t).imag(); }, x, order);
        return Complex(re, im);
    } else {
        return detail::derivative_real(at, [&](double t) { return double(f(t)); }, x, order);
    }
}

}  // namespace mpp
