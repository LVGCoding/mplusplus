#include "Builtins.h"

#include <array>
#include <initializer_list>

namespace lang {

namespace {
using R = BuiltinFunction::Result;

// The runtime (runtime/include/mpp/scalar.hpp) has a function of the same
// name in namespace mpp for each of these, except print.
constexpr std::array<BuiltinFunction, 49> FUNCTIONS = {{
    {"print", 0, -1, R::Void},
    {"sin"}, {"cos"}, {"tan"},
    {"arcsin"}, {"arccos"}, {"arctan"},
    {"sinh"}, {"cosh"}, {"tanh"},
    {"exp"}, {"ln"}, {"log10"}, {"log2"},
    {"sqrt"},
    {"abs", 1, 1, R::Numeric},
    {"floor", 1, 1, R::Int},
    {"ceil", 1, 1, R::Int},
    {"round", 1, 1, R::Int},
    {"sign", 1, 1, R::Int},
    {"min", 2, -1, R::Numeric},
    {"max", 2, -1, R::Numeric},
    {"binom", 2, 2, R::Special},  // \binom{n}{k}
    // Complex numbers.
    {"re", 1, 1, R::Part},
    {"im", 1, 1, R::Part},
    {"arg", 1, 1, R::Part},
    {"conj", 1, 1, R::Part},
    // Vectors and matrices.
    {"det", 1, 1, R::Special},
    {"trace", 1, 1, R::Special},
    {"rank", 1, 1, R::Special},
    {"inverse", 1, 1, R::Special},
    {"transpose", 1, 1, R::Special},
    {"solve", 2, 2, R::Special},
    {"eigenvalues", 1, 1, R::Special},
    {"eigenvectors", 1, 1, R::Special},
    {"eigenvector", 2, 2, R::Special},  // eigenvector(A, λ)
    {"norm", 1, 1, R::Special},
    {"length", 1, 1, R::Special},
    {"rows", 1, 1, R::Special},
    {"columns", 1, 1, R::Special},
    {"identity", 1, 1, R::Special},
    {"zeros", 1, 2, R::Special},
    {"ones", 1, 2, R::Special},
    // Random numbers.
    {"random", 0, 0, R::Special},    // a real number from 0 up to 1
    {"randint", 2, 2, R::Special},   // randint(a, b): a whole number from a to b
    {"poisson", 1, 1, R::Special},   // poisson(λ)
    {"binomial", 2, 2, R::Special},  // binomial(n, p)
    {"normal", 2, 2, R::Special},    // normal(μ, σ)
    {"seed", 1, 1, R::Void},         // seed(n): repeatable random numbers
}};
}  // namespace

std::span<const BuiltinFunction> BuiltinFunctions() {
    return FUNCTIONS;
}

const BuiltinFunction* FindBuiltinFunction(std::string_view name) {
    for (const BuiltinFunction& function : FUNCTIONS) {
        if (function.name == name) {
            return &function;
        }
    }
    return nullptr;
}

bool ComplexCapable(std::string_view name) {
    // The runtime (runtime/include/mpp/complex.hpp) has these for ℂ.
    for (std::string_view capable : {"sin", "cos", "tan", "arcsin", "arccos", "arctan", "sinh",
                                     "cosh", "tanh", "exp", "ln", "log10", "sqrt"}) {
        if (name == capable) {
            return true;
        }
    }
    return false;
}

}  // namespace lang
