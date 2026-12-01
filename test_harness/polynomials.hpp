// MOCK of polynomials.hpp for testing: GF(2^128) = F2[x]/(x^128+x^7+x^2+x+1), plain C++.
#ifndef POLYNOMIALS_HPP
#define POLYNOMIALS_HPP
#include <array>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "block.hpp"
#include "parameters.hpp"

extern size_t g_assert_failures;
#define FAEST_ASSERT(x) do { if (!(x)) ++g_assert_failures; } while (0)
#ifndef ALWAYS_INLINE
#define ALWAYS_INLINE inline
#endif

namespace faest {

struct gf128 {
    uint64_t lo = 0, hi = 0;
    bool operator==(const gf128&) const = default;
    gf128 operator^(const gf128& o) const { return {lo ^ o.lo, hi ^ o.hi}; }
};
inline gf128 gf_mul(gf128 a, gf128 b) {
    gf128 r;
    for (int i = 0; i < 128; ++i) {
        uint64_t bit = i < 64 ? (b.lo >> i) & 1 : (b.hi >> (i - 64)) & 1;
        if (bit) r = r ^ a;
        uint64_t carry = a.hi >> 63;
        a.hi = (a.hi << 1) | (a.lo >> 63);
        a.lo <<= 1;
        if (carry) a.lo ^= 0x87;
    }
    return r;
}
gf128 gf_beta(); // root of the AES polynomial, defined in the test

struct poly1 {
    uint8_t b = 0;
    poly1(int v = 0) : b(v & 1) {}
    static poly1 set_zero() { return 0; }
    static poly1 set_one() { return 1; }
    static poly1 load(uint8_t byte, size_t bit) { return (byte >> bit) & 1; }
    static poly1 load_offset8(const uint8_t* p, size_t bit) { return load(*p, bit); }
    poly1 operator+(poly1 o) const { return b ^ o.b; }
    poly1 operator*(poly1 o) const { return b & o.b; }
    bool operator==(const poly1& o) const { return b == o.b; }
};

template <secpar S> struct poly_secpar;
template <secpar S> struct poly_2secpar {
    gf128 v;
    template <size_t bits> poly_secpar<S> reduce_to() const { poly_secpar<S> r; r.v = v; return r; }
    static poly_2secpar from(const poly_secpar<S>& x) { return {x.v}; }
    static poly_2secpar set_zero() { return {}; }
    poly_2secpar operator+(const poly_2secpar& o) const { return {v ^ o.v}; }
    poly_2secpar& operator+=(const poly_2secpar& o) { v = v ^ o.v; return *this; }
};
template <secpar S> struct poly_secpar {
    gf128 v;
    static poly_secpar set_zero() { return {}; }
    static poly_secpar from_1(poly1 b) { poly_secpar r; r.v.lo = b.b; return r; }
    static poly_secpar from_8_self(const poly_secpar* x) {
        poly_secpar r; gf128 p{1, 0};
        for (int j = 0; j < 8; ++j) { r.v = r.v ^ gf_mul(x[j].v, p); p = gf_mul(p, gf_beta()); }
        return r;
    }
    static poly_secpar from_8_poly1(const poly1* x) {
        poly_secpar t[8];
        for (int j = 0; j < 8; ++j) t[j] = from_1(x[j]);
        return from_8_self(t);
    }
    static poly_secpar from_8_byte(uint8_t c) {
        poly1 b[8];
        for (int j = 0; j < 8; ++j) b[j] = (c >> j) & 1;
        return from_8_poly1(b);
    }
    static poly_secpar load(const void* p) { poly_secpar r; std::memcpy(&r.v, p, 16); return r; }
    static poly_secpar load_dup(const void* p) { return load(p); }
    template <typename B> static poly_secpar from_block(const B& b) { return load(&b); }
    poly_secpar operator+(const poly_secpar& o) const { return {v ^ o.v}; }
    poly_secpar& operator+=(const poly_secpar& o) { v = v ^ o.v; return *this; }
    poly_2secpar<S> operator*(const poly_secpar& o) const { return {gf_mul(v, o.v)}; }
    bool operator==(const poly_secpar& o) const { return v == o.v; }
};
template <secpar S> inline poly_secpar<S> operator*(poly1 a, const poly_secpar<S>& b) {
    return a.b ? b : poly_secpar<S>::set_zero();
}
struct poly64 { uint64_t v; static poly64 load_dup(const void* p) { poly64 r; std::memcpy(&r.v, p, 8); return r; } };

} // namespace faest
#endif
