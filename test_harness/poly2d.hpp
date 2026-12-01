// MOCK of poly2d.hpp: a polynomial in Delta with N GF(2^128) coefficients.
#ifndef POLY2D_HPP
#define POLY2D_HPP
#include "polynomials.hpp"
namespace faest {
template <size_t N, size_t B> struct poly2d {
    std::array<poly_secpar<secpar::s128>, N> coeffs{};
    poly2d() = default;
    poly2d(const poly_secpar<secpar::s128>& x) requires(N == 1) { coeffs[0] = x; }
    template <size_t M> poly2d(const poly2d<M, B>& o) requires(M < N) {
        for (size_t i = 0; i < M; ++i) coeffs[i] = o.coeffs[i];
    }
    static poly2d set_zero() { return {}; }
    poly2d operator+(const poly2d& o) const {
        poly2d r; for (size_t i = 0; i < N; ++i) r.coeffs[i] = coeffs[i] + o.coeffs[i]; return r;
    }
    poly2d& operator+=(const poly2d& o) { *this = *this + o; return *this; }
    template <size_t M> auto operator*(const poly2d<M, B>& o) const {
        constexpr size_t R = (N == 0 || M == 0) ? 0 : N + M - 1;
        poly2d<R, B> r;
        for (size_t i = 0; i < N; ++i)
            for (size_t j = 0; j < M; ++j)
                r.coeffs[i + j] = r.coeffs[i + j] + (coeffs[i] * o.coeffs[j]).template reduce_to<128>();
        return r;
    }
    template <size_t K> poly2d<N + K, B> shift_left() const {
        poly2d<N + K, B> r; for (size_t i = 0; i < N; ++i) r.coeffs[i + K] = coeffs[i]; return r;
    }
    template <size_t bits> poly2d<N, bits> reduce_to() const {
        poly2d<N, bits> r; r.coeffs = coeffs; return r;
    }
};
}
#endif
