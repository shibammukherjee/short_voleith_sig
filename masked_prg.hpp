#ifndef MASKED_PRG_HPP
#define MASKED_PRG_HPP

// Goldreich PRG with the XOR_a-MAJ_b predicate, used to mask the internal OWF states.
//
//   y_j = s[i_{j,0}] + ... + s[i_{j,a-1}] + MAJ(s[i_{j,a}], ..., s[i_{j,a+b-1}])
//
// The index sets {i_{j,t}} form a fixed public random hypergraph: every output bit reads a+b
// distinct seed positions. The hypergraph is derived deterministically from a public constant, so
// prover and verifier (and every implementation) agree on it without storing it in the keys.
//
// NOTE: the hypergraph generator below (SplitMix64 + rejection sampling) is a self-contained,
// portable choice for prototyping. A specification should fix the derivation, e.g. via SHAKE with a
// domain separator.

#include "constants.hpp"
#include "parameters.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace faest
{

template <secpar S, owf O>
    requires(is_owf_with_masked_prg(O))
struct xor_maj_prg
{
    using PRM = masked_prg_params<S, O>;
    using OC = OWF_CONSTANTS<S, O>;

    constexpr static std::size_t SEED_BITS = PRM::SEED_BITS;
    constexpr static std::size_t SEED_BYTES = SEED_BITS / 8;
    constexpr static std::size_t XOR_ARITY = PRM::XOR_ARITY;
    constexpr static std::size_t MAJ_ARITY = PRM::MAJ_ARITY;
    constexpr static std::size_t ARITY = XOR_ARITY + MAJ_ARITY;
    // Number of output bits = number of masked extended-witness bits.
    constexpr static std::size_t OUTPUT_BITS = OC::MASKED_BITS;
    constexpr static std::size_t OUTPUT_BYTES = (OUTPUT_BITS + 7) / 8;

    static_assert(SEED_BITS <= (1u << 16), "indices are stored as uint16_t");
    static_assert(ARITY <= SEED_BITS, "need at least ARITY distinct seed positions");

    // Row j holds the XOR_ARITY linear positions followed by the MAJ_ARITY majority positions.
    using index_table_t = std::array<std::array<uint16_t, ARITY>, OUTPUT_BITS>;

    static const index_table_t& index_table()
    {
        static const index_table_t table = make_index_table();
        return table;
    }

    // Expand the seed (SEED_BYTES bytes, bits LSB-first) into OUTPUT_BITS bits, packed LSB-first.
    static void expand(const uint8_t* seed, uint8_t* out)
    {
        const auto& table = index_table();
        std::memset(out, 0, OUTPUT_BYTES);
        for (std::size_t j = 0; j < OUTPUT_BITS; ++j)
        {
            const auto& idx = table[j];
            unsigned int y = 0;
            for (std::size_t t = 0; t < XOR_ARITY; ++t)
                y ^= seed_bit(seed, idx[t]);
            unsigned int weight = 0;
            for (std::size_t t = 0; t < MAJ_ARITY; ++t)
                weight += seed_bit(seed, idx[XOR_ARITY + t]);
            y ^= (weight > MAJ_ARITY / 2) ? 1 : 0;
            out[j / 8] |= static_cast<uint8_t>(y << (j % 8));
        }
    }

    // The seed must have Hamming weight exactly SEED_BITS / 2 (counters the common-bias attacks on
    // XOR-MAJ, see Sec. 4.3). Key generation enforces this by rejection sampling.
    static bool seed_is_balanced(const uint8_t* seed)
    {
        std::size_t weight = 0;
        for (std::size_t i = 0; i < SEED_BYTES; ++i)
            weight += std::popcount(seed[i]);
        return weight == SEED_BITS / 2;
    }

  private:
    static unsigned int seed_bit(const uint8_t* seed, std::size_t i)
    {
        return (seed[i / 8] >> (i % 8)) & 1;
    }

    struct splitmix64
    {
        uint64_t state;
        uint64_t next()
        {
            uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return z ^ (z >> 31);
        }
        // Uniform in [0, n) by rejection sampling.
        uint64_t uniform(uint64_t n)
        {
            const uint64_t limit = (UINT64_MAX / n) * n;
            uint64_t r;
            do
                r = next();
            while (r >= limit);
            return r % n;
        }
    };

    static index_table_t make_index_table()
    {
        // Domain-separated by the PRG shape, so different parameter sets get unrelated graphs.
        splitmix64 rng{0x464145535450524bULL ^ (uint64_t(SEED_BITS) << 32) ^
                       (uint64_t(OUTPUT_BITS) << 16) ^ (uint64_t(XOR_ARITY) << 8) ^
                       uint64_t(MAJ_ARITY)};
        index_table_t table{};
        for (std::size_t j = 0; j < OUTPUT_BITS; ++j)
        {
            for (std::size_t t = 0; t < ARITY; ++t)
            {
                uint16_t candidate;
                bool fresh;
                do
                {
                    candidate = static_cast<uint16_t>(rng.uniform(SEED_BITS));
                    fresh = true;
                    for (std::size_t u = 0; u < t; ++u)
                        fresh &= (table[j][u] != candidate);
                } while (!fresh);
                table[j][t] = candidate;
            }
        }
        return table;
    }
};

} // namespace faest

#endif
