// Functional test of the masked-PRG constraint system against a reference AES-128.
//
// For each parameter set:
//  1. compute the FAEST extended witness exactly like faest_compute_witness (per-round layout)
//  2. C = ext[lambda..] + PRG(seed), committed witness = key | seed
//  3. random VOLE correlation q_i = v_i + w_i * Delta
//  4. run prover and verifier constraint evaluation and check
//       - every constraint polynomial evaluates to 0 on the honest witness (prover side)
//       - the number of constraints equals OWF_NUM_CONSTRAINTS
//       - sum_i P_i[k] Delta^i == V[k] for all constraints k (MACs consistent at the claimed degree)
//  5. tampering (mask bit, seed bit, key bit) must make some constraint nonzero.

#include "owf_proof.inc"
#include "faest_keys.inc"

#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>

size_t g_assert_failures = 0;

namespace faest
{
static gf128 gf_pow(gf128 a, unsigned __int128 e)
{
    gf128 r{1, 0};
    while (e)
    {
        if (e & 1)
            r = gf_mul(r, a);
        a = gf_mul(a, a);
        e >>= 1;
    }
    return r;
}
gf128 gf_beta()
{
    static gf128 beta = []
    {
        // generator of the GF(2^8)* subgroup, then search a root of x^8+x^4+x^3+x+1
        const unsigned __int128 order = ~(unsigned __int128)0; // 2^128 - 1
        std::mt19937_64 rng(1);
        for (;;)
        {
            gf128 r{rng(), rng()};
            gf128 g = gf_pow(r, order / 255);
            const gf128 one{1, 0};
            if (gf_pow(g, 85) == one || gf_pow(g, 51) == one || gf_pow(g, 15) == one)
                continue;
            gf128 t = one;
            for (int k = 0; k < 255; ++k, t = gf_mul(t, g))
            {
                gf128 t2 = gf_mul(t, t), t4 = gf_mul(t2, t2), t8 = gf_mul(t4, t4);
                gf128 t3 = gf_mul(t2, t);
                if ((t8 ^ t4 ^ t3 ^ t ^ one) == gf128{})
                    return t;
            }
        }
    }();
    return beta;
}
} // namespace faest

using namespace faest;

#include "ref_aes.hpp"
using namespace refaes;
// ---------------------------------------------------------------- test driver
template <typename P> struct instance
{
    using OC = P::OWF_CONSTS;
    constexpr static owf O = P::owf_v;
    constexpr static bool EM = is_owf_with_aes_em(O);
    using PRG = xor_maj_prg<secpar::s128, O>;

    std::array<uint8_t, 16> key{}, pt{}, ct{}, fixed{};
    std::array<uint8_t, 176> fixed_rk{};
    std::array<uint8_t, PRG::SEED_BYTES> seed{};
    std::vector<uint8_t> ext, mask, witness;

    explicit instance(std::mt19937_64& rng)
    {
        for (auto& b : key)
            b = rng();
        key[0] &= ~0x3; // shrunk key space
        for (auto& b : pt)
            b = rng();
        for (auto& b : fixed)
            b = rng();
        // balanced seed
        std::vector<int> bits(PRG::SEED_BITS, 0);
        std::fill(bits.begin(), bits.begin() + PRG::SEED_BITS / 2, 1);
        std::shuffle(bits.begin(), bits.end(), rng);
        for (size_t i = 0; i < PRG::SEED_BITS; ++i)
            seed[i / 8] |= bits[i] << (i % 8);
        if (!PRG::seed_is_balanced(seed.data()))
            abort();

        uint8_t rk[176], st[16], after[16];
        ext.insert(ext.end(), key.begin(), key.end());
        if constexpr (!EM)
        {
            key_expand(key.data(), rk);
            for (int i = 16; i < 176; i += 16)
                ext.insert(ext.end(), rk + i, rk + i + 4);
            for (int j = 0; j < 16; ++j)
                st[j] = pt[j] ^ rk[j];
        }
        else
        {
            key_expand(fixed.data(), rk);
            memcpy(fixed_rk.data(), rk, 176);
            for (int j = 0; j < 16; ++j)
                st[j] = key[j] ^ rk[j];
        }
        for (int r = 1; r <= 10; ++r)
        {
            round_fn(st, after, rk + 16 * r, r == 10);
            if (r < 10)
                ext.insert(ext.end(), after, after + 16);
        }
        for (int j = 0; j < 16; ++j)
            ct[j] = EM ? st[j] ^ key[j] : st[j];
        if (ext.size() * 8 != OC::EXT_WITNESS_BITS)
            abort();

        mask.assign(PRG::OUTPUT_BYTES, 0);
        PRG::expand(seed.data(), mask.data());
        for (size_t i = 0; i < mask.size(); ++i)
            mask[i] ^= ext[16 + i];
        witness.assign(key.begin(), key.end());
        witness.insert(witness.end(), seed.begin(), seed.end());
        if (witness.size() * 8 != OC::WITNESS_BITS)
            abort();
    }
};

template <typename P> bool run(const char* name, std::mt19937_64& rng)
{
    using OC = P::OWF_CONSTS;
    constexpr owf O = P::owf_v;
    constexpr size_t DEG = OC::QS_DEGREE;
    using QSP = quicksilver_state<secpar::s128, false, DEG>;
    using QSV = quicksilver_state<secpar::s128, true, DEG>;
    using blk = block_secpar<secpar::s128>;

    instance<P> inst(rng);
    const size_t n = OC::WITNESS_BITS;

    // VOLE correlation q = v + w * Delta
    blk delta;
    delta.data[0] = rng();
    delta.data[1] = rng();
    const auto Delta = poly_secpar<secpar::s128>::load(&delta);
    std::vector<blk> v(n), q(n);
    for (size_t i = 0; i < n; ++i)
    {
        v[i].data[0] = rng();
        v[i].data[1] = rng();
        const bool w = (inst.witness[i / 8] >> (i % 8)) & 1;
        q[i] = w ? v[i] ^ delta : v[i];
    }
    std::array<uint8_t, 64> chal{};

    block128 in, out;
    memcpy(&in, inst.pt.data(), 16);
    memcpy(&out, inst.ct.data(), 16);
    aes_round_keys<secpar::s128> frk;
    memcpy(&frk, inst.fixed_rk.data(), 176);
    const auto* fk = is_owf_with_aes_em(O) ? &frk : nullptr;

    auto prove = [&](const std::vector<uint8_t>& wit, const std::vector<uint8_t>& mask)
    {
        g_assert_failures = 0;
        QSP qs(wit.data(), v.data(), OC::OWF_NUM_CONSTRAINTS, chal.data());
        zk::masked::owf_constraints<QSP, O>(&qs, &in, &out, mask.data(), fk);
        return qs;
    };

    // --- honest run
    QSP qp = prove(inst.witness, inst.mask);
    const size_t fails = g_assert_failures;
    QSV qv(q.data(), OC::OWF_NUM_CONSTRAINTS, delta, chal.data());
    zk::masked::owf_constraints<QSV, O>(&qv, &in, &out, inst.mask.data(), fk);

    const size_t nc = qp.state_secpar[0].rec.size();
    bool mac_ok = (qv.state_secpar[0].rec.size() == nc);
    for (size_t k = 0; mac_ok && k < nc; ++k)
    {
        auto acc = poly_secpar<secpar::s128>::set_zero();
        auto dp = poly_secpar<secpar::s128>::from_1(1);
        for (size_t i = 0; i < DEG; ++i)
        {
            acc = acc + (qp.state_secpar[i].rec[k] * dp).template reduce_to<128>();
            dp = (dp * Delta).template reduce_to<128>();
        }
        mac_ok &= (acc == qv.state_secpar[0].rec[k]);
    }

    // --- tampering: one mask bit in a middle round state, one seed bit, one key bit
    auto mask2 = inst.mask;
    mask2[mask2.size() / 2] ^= 0x10;
    prove(inst.witness, mask2);
    const size_t fails_mask = g_assert_failures;
    auto wit2 = inst.witness;
    wit2[16 + 5] ^= 0x04;
    prove(wit2, inst.mask);
    const size_t fails_seed = g_assert_failures;
    auto wit3 = inst.witness;
    wit3[7] ^= 0x80;
    prove(wit3, inst.mask);
    const size_t fails_key = g_assert_failures;

    const bool ok = fails == 0 && nc == OC::OWF_NUM_CONSTRAINTS && mac_ok && fails_mask > 0 &&
                    fails_seed > 0 && fails_key > 0;
    printf("%-22s committed=%zu ext=%zu masked=%zu QSdeg=%zu constraints=%zu/%zu  honest_fail=%zu  "
           "mac_consistent=%d  tamper(mask,seed,key)=(%zu,%zu,%zu)  %s\n",
           name, (size_t)OC::WITNESS_BITS, (size_t)OC::EXT_WITNESS_BITS, (size_t)OC::MASKED_BITS,
           DEG, nc, (size_t)OC::OWF_NUM_CONSTRAINTS, fails, (int)mac_ok, fails_mask, fails_seed,
           fails_key, ok ? "PASS" : "FAIL");
    return ok;
}

// End-to-end through the real key code: keygen (rejection sampling) -> pack/unpack ->
// faest::owf_constraints dispatch, and C must match the reference extended witness.
template <typename P> bool run_e2e(const char* name, std::mt19937_64& rng)
{
    using OC = P::OWF_CONSTS;
    constexpr size_t DEG = OC::QS_DEGREE;
    using QSP = quicksilver_state<secpar::s128, false, DEG>;
    using QSV = quicksilver_state<secpar::s128, true, DEG>;
    using blk = block_secpar<secpar::s128>;

    std::array<uint8_t, FAEST_SECRET_KEY_BYTES<P>> sk_packed;
    std::array<uint8_t, FAEST_PUBLIC_KEY_BYTES<P>> pk_packed;
    size_t tries = 0;
    do
    {
        for (auto& b : sk_packed)
            b = rng();
        ++tries;
    } while (!faest_seckey<P>(sk_packed.data()));
    if (!faest_pubkey<P>(pk_packed.data(), sk_packed.data()))
        return false;

    secret_key<P> sk;
    if (!faest_unpack_secret_key<P>(&sk, sk_packed.data()))
        return false;
    public_key<P> pk;
    faest_unpack_public_key<P>(&pk, pk_packed.data());

    // round trip of the packed pk and agreement of the mask with the secret-key side
    std::array<uint8_t, FAEST_PUBLIC_KEY_BYTES<P>> pk_again;
    faest_pack_public_key<P>(pk_again.data(), &pk);
    bool ok = pk_again == pk_packed && pk.owf_mask == sk.pk.owf_mask;

    // reference: recompute the extended witness with the reference AES and compare C
    {
        const auto view = packed_sk_view<P>(sk_packed.data());
        uint8_t rk[176], st[16], after[16], key[16], in[16];
        memcpy(key, view.owf_key().data(), 16);
        memcpy(in, view.owf_input().data(), 16);
        std::vector<uint8_t> ext(key, key + 16);
        if constexpr (is_owf_with_aes_ecb(P::owf_v))
        {
            key_expand(key, rk);
            for (int i = 16; i < 176; i += 16)
                ext.insert(ext.end(), rk + i, rk + i + 4);
            for (int j = 0; j < 16; ++j)
                st[j] = in[j] ^ rk[j];
        }
        else
        {
            key_expand(in, rk);
            for (int j = 0; j < 16; ++j)
                st[j] = key[j] ^ rk[j];
        }
        for (int r = 1; r < 10; ++r)
        {
            round_fn(st, after, rk + 16 * r, false);
            ext.insert(ext.end(), after, after + 16);
        }
        std::vector<uint8_t> y(FAEST_MASK_BYTES<P>);
        xor_maj_prg<secpar::s128, P::owf_v>::expand(view.prg_seed().data(), y.data());
        for (size_t i = 0; i < y.size(); ++i)
            ok &= (pk.owf_mask[i] == (uint8_t)(y[i] ^ ext[16 + i]));
    }

    // QuickSilver through faest::owf_constraints with the committed witness from secret_key
    const size_t n = OC::WITNESS_BITS;
    const uint8_t* wit = reinterpret_cast<const uint8_t*>(sk.witness.data());
    blk delta;
    delta.data[0] = rng();
    delta.data[1] = rng();
    const auto Delta = poly_secpar<secpar::s128>::load(&delta);
    std::vector<blk> v(n), q(n);
    for (size_t i = 0; i < n; ++i)
    {
        v[i].data[0] = rng();
        v[i].data[1] = rng();
        q[i] = ((wit[i / 8] >> (i % 8)) & 1) ? v[i] ^ delta : v[i];
    }
    std::array<uint8_t, 64> chal{};
    g_assert_failures = 0;
    QSP qp(wit, v.data(), OC::OWF_NUM_CONSTRAINTS, chal.data());
    owf_constraints<P, false>(&qp, &sk.pk);
    QSV qv(q.data(), OC::OWF_NUM_CONSTRAINTS, delta, chal.data());
    owf_constraints<P, true>(&qv, &pk);
    ok &= g_assert_failures == 0 && qp.state_secpar[0].rec.size() == OC::OWF_NUM_CONSTRAINTS;
    for (size_t k = 0; ok && k < OC::OWF_NUM_CONSTRAINTS; ++k)
    {
        auto acc = poly_secpar<secpar::s128>::set_zero();
        auto dp = poly_secpar<secpar::s128>::from_1(1);
        for (size_t i = 0; i < DEG; ++i)
        {
            acc = acc + (qp.state_secpar[i].rec[k] * dp).template reduce_to<128>();
            dp = (dp * Delta).template reduce_to<128>();
        }
        ok &= (acc == qv.state_secpar[0].rec[k]);
    }
    printf("e2e %-22s sk=%zuB pk=%zuB keygen_tries=%zu  %s\n", name, sk_packed.size(),
           pk_packed.size(), tries, ok ? "PASS" : "FAIL");
    return ok;
}

int main()
{
    init_sbox();
    if (SBOX[0] != 0x63 || SBOX[0x53] != 0xed)
        return 1;
    // FIPS-197 C.1 sanity check of the reference AES
    {
        uint8_t key[16], pt[16], rk[176], st[16], after[16];
        for (int i = 0; i < 16; ++i)
            key[i] = i, pt[i] = (i << 4) | i;
        key_expand(key, rk);
        for (int j = 0; j < 16; ++j)
            st[j] = pt[j] ^ rk[j];
        for (int r = 1; r <= 10; ++r)
            round_fn(st, after, rk + 16 * r, r == 10);
        const uint8_t exp[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
                                 0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
        if (memcmp(st, exp, 16))
        {
            puts("reference AES wrong");
            return 1;
        }
    }
    std::mt19937_64 rng(42);
    bool ok = true;
    for (int rep = 0; rep < 3; ++rep)
    {
        ok &= run<v3_masked::faest_128_s>("v3_masked 128s", rng);
        ok &= run<v3_masked::faest_em_128_s>("v3_masked em_128s", rng);
        ok &= run<v3_masked::faest_128_f_maj7>("v3_masked 128f_maj7", rng);
        ok &= run<v3_masked::faest_em_128_f_maj7>("v3_masked em_128f_maj7", rng);
    }
    for (int rep = 0; rep < 3; ++rep)
    {
        ok &= run_e2e<v3_masked::faest_128_s>("v3_masked 128s", rng);
        ok &= run_e2e<v3_masked::faest_em_128_s>("v3_masked em_128s", rng);
        ok &= run_e2e<v3_masked::faest_128_s_maj7>("v3_masked 128s_maj7", rng);
        ok &= run_e2e<v3_masked::faest_em_128_f_maj7>("v3_masked em_128f_maj7", rng);
    }
    puts(ok ? "ALL PASS" : "SOME FAILED");
    return ok ? 0 : 1;
}
