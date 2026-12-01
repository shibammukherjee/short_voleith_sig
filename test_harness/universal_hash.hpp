// MOCK of universal_hash.hpp: records every hashed constraint coefficient.
#ifndef UNIVERSAL_HASH_HPP
#define UNIVERSAL_HASH_HPP
#include <vector>
#include "polynomials.hpp"
namespace faest {
template <secpar S, size_t PREP_KEY_POWS = 8> struct uhasher_gfsecpar {
    struct prep_key_t {};
    static prep_key_t preprocess_key(poly_secpar<S>) { return {}; }
    std::vector<poly_secpar<S>> rec;
    void init(size_t) { rec.clear(); }
    void update(const prep_key_t&, poly_secpar<S> x) { rec.push_back(x); }
    poly_secpar<S> finalize() const { return {}; }
};
template <secpar S> struct uhasher_gfsecpar_64 {
    struct prep_key_t {};
    static prep_key_t preprocess_key(poly64) { return {}; }
    void init(size_t) {}
    void update(const prep_key_t&, poly_secpar<S>) {}
    poly_secpar<S> finalize() const { return {}; }
};
}
#endif
