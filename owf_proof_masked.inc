#ifndef OWF_PROOF_MASKED_INC
#define OWF_PROOF_MASKED_INC

// Constraint system for the masked-PRG variant ("Smaller VOLEitH Proofs and Signatures With
// Additional PRG Assumption").
//
// Committed witness:  key (lambda bits) | seed (n bits).
// Public mask:        C = w_ext[lambda..] + PRG(seed), where w_ext is the usual per-round FAEST
//                     extended witness (key-schedule S-box words and the encryption states after
//                     ShiftRows o SubBytes for rounds 1..R-1).
//
// Every masked extended-witness bit is reconstructed inside QuickSilver as
//     w_ext[lambda + j] = PRG(seed)_j + C_j,
// a polynomial of degree D = deg(MAJ_b) in the committed bits, and then fed into the standard
// per-round S-box checks  x^2 * y = x  and  x * y^2 = y  (y = x^-1, zero allowed).  The
// constraint degree is therefore 2D.
//
// Implementation note: the paper writes the relation as z = x + y + C with x the S-box input.
// Here the mask is applied directly to the committed-state bits (C = z + y). Both are one-time
// pads by y of a key-dependent value (they differ by the key-dependent x), but this form keeps
// every reconstructed bit at degree D regardless of how x is computed.

#include "aes_defs.hpp"
#include "constants.hpp"
#include "masked_prg.hpp"
#include "owf_proof_tools.hpp"
#include "parameters.hpp"
#include "quicksilver.hpp"

#include <cstdio>
#include <span>

namespace faest::zk::masked
{

// NOTE: all arithmetic here uses quicksilver_gfsecpar, also for values that are bits. The
// QuickSilver framework only supports products of quicksilver_gfsecpar values (gf2 x gf2 is not
// implemented for the prover), and a bit embedded in GF(2^lambda) behaves identically.

template <typename QS, std::size_t D> using qbit_t = quicksilver_gfsecpar<QS, D>;

// ---------------------------------------------------------------------------------------------
// Debug diagnostics (prover side, only without NDEBUG): report the first failing building block
// with its location instead of only the generic assertion in quicksilver_state::add_constraint.
// ---------------------------------------------------------------------------------------------
#ifndef NDEBUG
inline int& diag_failures()
{
    static int n = 0;
    return n;
}
inline void diag_report(const char* what, const char* where, std::size_t a, std::size_t b)
{
    if (diag_failures()++ < 8)
        std::fprintf(stderr, "[masked-diag] %s failed at %s (%zu, %zu)\n", what, where, a, b);
}
#endif

// Raise the degree of a QuickSilver value to D (no-op if it already has degree D).
template <std::size_t D, typename QS, std::size_t deg>
inline quicksilver_gfsecpar<QS, D> lift(const quicksilver_gfsecpar<QS, deg>& x)
{
    static_assert(deg <= D);
    if constexpr (deg == D)
        return x;
    else
        return quicksilver_gfsecpar<QS, D>(x);
}

// Prefix values of the elementary symmetric polynomial sigma_K:
//   out[j] = sigma_K(x[0], ..., x[j-1])   for j = 0, ..., B.
// Computed with sigma_K(x_0..x_j) = sigma_K(x_0..x_{j-1}) + x_j * sigma_{K-1}(x_0..x_{j-1}),
// which keeps the exact degree K in the type.
template <std::size_t K, typename QS, std::size_t B>
inline std::array<qbit_t<QS, K>, B + 1> esym_prefixes(const QS* state,
                                                       const std::array<qbit_t<QS, 1>, B>& x)
{
    static_assert(K >= 1 && K <= B);
    auto out = state->template const_gfsecpar_array<B + 1, K>();
    if constexpr (K == 1)
    {
        for (std::size_t j = 1; j <= B; ++j)
            out[j] = out[j - 1] + x[j - 1];
    }
    else
    {
        const auto prev = esym_prefixes<K - 1, QS, B>(state, x);
        for (std::size_t j = K; j <= B; ++j)
        {
            const qbit_t<QS, K> term = x[j - 1] * prev[j - 1];
            out[j] = (j == K) ? term : out[j - 1] + term;
        }
    }
    return out;
}

// acc += MAJ_B(x) using its ANF  MAJ_B = sum_{k : maj_anf_coeff(B, k)} sigma_k.
template <std::size_t K, std::size_t D, typename QS, std::size_t B>
inline void add_maj_terms(const QS* state, qbit_t<QS, D>& acc,
                          const std::array<qbit_t<QS, 1>, B>& x)
{
    if constexpr (K <= B)
    {
        if constexpr (maj_anf_coeff(B, K))
        {
            static_assert(K <= D);
            acc = acc + lift<D>(esym_prefixes<K, QS, B>(state, x)[B]);
        }
        add_maj_terms<K + 1, D, QS, B>(state, acc, x);
    }
}

// View of the extended witness inside QuickSilver: committed key bits as they are, every other
// bit reconstructed as PRG(seed)_j + C_j.
template <typename QS, owf O> struct masked_witness
{
    constexpr static secpar S = QS::secpar_v;
    using OC = OWF_CONSTANTS<S, O>;
    using PRG = xor_maj_prg<S, O>;
    constexpr static std::size_t D = OC::WITNESS_BIT_DEGREE;
    constexpr static std::size_t KEY_BITS = secpar_to_bits(S);
    // The seed directly follows the key in the committed witness.
    constexpr static std::size_t SEED_OFFSET = KEY_BITS;

    using bit_t = qbit_t<QS, D>;

    const QS* state;
    const uint8_t* mask; // C, OC::MASKED_BITS bits packed LSB-first

    qbit_t<QS, 1> committed_bit(std::size_t i) const
    {
        return qbit_t<QS, 1>(state->get_witness_bit(i));
    }

    // Committed key bit, lifted to degree D.
    bit_t key_bit(std::size_t i) const
    {
        FAEST_ASSERT(i < KEY_BITS);
        return lift<D>(committed_bit(i));
    }

    // j-th PRG output bit evaluated on the committed seed (degree D).
    bit_t prg_bit(std::size_t j) const
    {
        const auto& idx = PRG::index_table()[j];
        auto linear = committed_bit(SEED_OFFSET + idx[0]);
        for (std::size_t t = 1; t < PRG::XOR_ARITY; ++t)
            linear = linear + committed_bit(SEED_OFFSET + idx[t]);

        auto maj_in = state->template const_gfsecpar_array<PRG::MAJ_ARITY, 1>();
        for (std::size_t t = 0; t < PRG::MAJ_ARITY; ++t)
            maj_in[t] = committed_bit(SEED_OFFSET + idx[PRG::XOR_ARITY + t]);

        bit_t acc = lift<D>(linear);
        add_maj_terms<1, D, QS, PRG::MAJ_ARITY>(state, acc, maj_in);
        return acc;
    }

    // Bit `i` of the (uncommitted) extended witness.
    bit_t bit(std::size_t i) const
    {
        if (i < KEY_BITS)
            return key_bit(i);
        const std::size_t j = i - KEY_BITS;
        FAEST_ASSERT(j < OC::MASKED_BITS);
        bit_t out = prg_bit(j) + poly1::load(mask[j / 8], j % 8);
#ifndef NDEBUG
        if constexpr (!QS::is_verifier)
        {
            // compare with the plain PRG on the committed seed
            const uint8_t* seed = state->witness + KEY_BITS / 8;
            const auto& idx = PRG::index_table()[j];
            unsigned y = 0, wt = 0;
            for (std::size_t t = 0; t < PRG::XOR_ARITY; ++t)
                y ^= (seed[idx[t] / 8] >> (idx[t] % 8)) & 1;
            for (std::size_t t = 0; t < PRG::MAJ_ARITY; ++t)
                wt += (seed[idx[PRG::XOR_ARITY + t] / 8] >> (idx[PRG::XOR_ARITY + t] % 8)) & 1;
            y ^= (wt > PRG::MAJ_ARITY / 2) ? 1 : 0;
            if (!(prg_bit(j).value() == poly_secpar<S>::from_1(poly1::load(uint8_t(y), 0))))
                diag_report("PRG-in-QuickSilver vs plain PRG", "masked bit", j, y);
        }
#endif
        return out;
    }
};

template <typename QS, typename OC, std::size_t D>
using round_key_bits_t = std::array<qbit_t<QS, D>, 8 * OC::OWF_BLOCK_SIZE*(OC::OWF_ROUNDS + 1)>;

template <typename QS, std::size_t D> using byte_bits_t = std::array<qbit_t<QS, D>, 8>;

// Combine 8 bits into the GF(2^8) subfield element sum_j bit_j * beta^j.
template <typename QS, std::size_t D> inline qbit_t<QS, D> combine_8(const qbit_t<QS, D>* bits)
{
    constexpr secpar S = QS::secpar_v;
    qbit_t<QS, D> out = bits[0];
    for (std::size_t j = 1; j < 8; ++j)
        out = out + poly_secpar<S>::from_8_byte(static_cast<uint8_t>(1u << j)) * bits[j];
    return out;
}

// Squaring in GF(2^8) is linear on the bits (same formulas as square_8_bits).
template <typename QS, std::size_t D>
inline void square_8(qbit_t<QS, D>* y, const qbit_t<QS, D>* x)
{
    y[7] = x[6] + x[7];
    y[0] = x[0] + x[4] + x[6];
    y[1] = x[4] + y[7];
    y[2] = x[1] + x[5];
    y[3] = x[4] + x[5] + y[7];
    y[4] = x[2] + x[4] + x[7];
    y[5] = x[5] + x[6];
    y[6] = x[3] + x[5];
}

// Add the two constraints x^2 * y = x and x * y^2 = y (i.e. x * y = 1, or x = y = 0) for S-box
// input x given as bits and (pre-affine) S-box output y given as bits.
template <typename QS, std::size_t D>
inline void add_sbox_constraints(QS* state, const qbit_t<QS, D>* x_bits,
                                 const qbit_t<QS, D>* y_bits, const char* where = "?",
                                 std::size_t a = 0, std::size_t b = 0)
{
    auto sq = state->template const_gfsecpar_array<8, D>();
    const auto x = combine_8<QS, D>(x_bits);
    square_8<QS, D>(sq.data(), x_bits);
    const auto x_sq = combine_8<QS, D>(sq.data());
    const auto y = combine_8<QS, D>(y_bits);
    square_8<QS, D>(sq.data(), y_bits);
    const auto y_sq = combine_8<QS, D>(sq.data());
#ifndef NDEBUG
    if constexpr (!QS::is_verifier)
    {
        constexpr secpar S = QS::secpar_v;
        const auto xv = x.value(), yv = y.value();
        if (!((xv * xv).template reduce_to<secpar_to_bits(S)>() == x_sq.value()))
            diag_report("bitwise square of S-box input", where, a, b);
        if (!((x_sq * y + x).value() == poly_secpar<S>::set_zero()) ||
            !((x * y_sq + y).value() == poly_secpar<S>::set_zero()))
        {
            const bool x_zero = xv == poly_secpar<S>::set_zero();
            const bool y_zero = yv == poly_secpar<S>::set_zero();
            diag_report(x_zero != y_zero ? "S-box (exactly one side zero)" : "S-box x*y=1", where,
                        a, b);
        }
    }
#endif
    state->add_constraint(x_sq * y + x);
    state->add_constraint(x * y_sq + y);
}

// Inverse affine map of the AES S-box on bits: b_i = a_{i+2} + a_{i+5} + a_{i+7} + 0x05_i.
template <typename QS, std::size_t D>
inline void inverse_sbox_affine(qbit_t<QS, D>* out, const qbit_t<QS, D>* in)
{
    for (std::size_t i = 0; i < 8; ++i)
    {
        out[i] = in[(i + 2) % 8] + in[(i + 5) % 8] + in[(i + 7) % 8];
        if (i == 0 || i == 2)
            out[i] = out[i] + poly1::set_one();
    }
}

// MixColumns followed by AddRoundKey on bits (same formulas as
// bitwise_mix_columns_and_add_roundkey_inplace).
template <secpar S, owf O, typename QS, std::size_t D>
inline void mix_columns_and_add_roundkey(
    const QS* state,
    std::array<byte_bits_t<QS, D>, OWF_CONSTANTS<S, O>::OWF_BLOCK_SIZE>& st,
    const qbit_t<QS, D>* round_key_bits)
{
    constexpr auto NUM_COLS_ = OWF_CONSTANTS<S, O>::OWF_BLOCK_SIZE / 4;
    std::array<byte_bits_t<QS, D>, 4> a, b;
    a.fill(state->template const_gfsecpar_array<8, D>());
    b = a;
    for (std::size_t col_j = 0; col_j < NUM_COLS_; ++col_j)
    {
        const std::size_t col_byte_offset = col_j * 4;
        const std::size_t col_bit_offset = col_j * 32;
        std::copy_n(&st[col_byte_offset], 4, a.begin());
        for (std::size_t row_k = 0; row_k < 4; ++row_k)
        {
            // b = 2 * a in GF(2^8)
            b[row_k][0] = a[row_k][7];
            b[row_k][1] = a[row_k][0] + a[row_k][7];
            b[row_k][2] = a[row_k][1];
            b[row_k][3] = a[row_k][2] + a[row_k][7];
            b[row_k][4] = a[row_k][3] + a[row_k][7];
            b[row_k][5] = a[row_k][4];
            b[row_k][6] = a[row_k][5];
            b[row_k][7] = a[row_k][6];
        }
        for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
        {
            st[col_byte_offset][bit_i] = round_key_bits[col_bit_offset + bit_i] + b[0][bit_i] +
                                         a[3][bit_i] + a[2][bit_i] + b[1][bit_i] + a[1][bit_i];
            st[col_byte_offset + 1][bit_i] = round_key_bits[col_bit_offset + bit_i + 8] +
                                             b[1][bit_i] + a[0][bit_i] + a[3][bit_i] +
                                             b[2][bit_i] + a[2][bit_i];
            st[col_byte_offset + 2][bit_i] = round_key_bits[col_bit_offset + bit_i + 16] +
                                             b[2][bit_i] + a[1][bit_i] + a[0][bit_i] +
                                             b[3][bit_i] + a[3][bit_i];
            st[col_byte_offset + 3][bit_i] = round_key_bits[col_bit_offset + bit_i + 24] +
                                             b[3][bit_i] + a[2][bit_i] + a[1][bit_i] +
                                             b[0][bit_i] + a[0][bit_i];
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Key schedule (AES): same structure as owf_proof_key_sched.inc, on masked witness bits.
// ---------------------------------------------------------------------------------------------

template <typename QS, owf O>
void key_sched_fwd(const masked_witness<QS, O>& w,
                   round_key_bits_t<QS, OWF_CONSTANTS<QS::secpar_v, O>,
                                    OWF_CONSTANTS<QS::secpar_v, O>::WITNESS_BIT_DEGREE>& out)
{
    constexpr secpar S = QS::secpar_v;
    for (std::size_t bit_i = 0; bit_i < secpar_to_bits(S); ++bit_i)
        out[bit_i] = w.key_bit(bit_i);

    // current index in the extended witness
    std::size_t i_wd = secpar_to_bits(S);
    for (std::size_t word_j = N_WD<S>; word_j < 4 * (AES_ROUNDS<S> + 1); ++word_j)
    {
        if (word_j % N_WD<S> == 0 || (N_WD<S> > 6 && word_j % N_WD<S> == 4))
        {
            for (std::size_t bit_i = 0; bit_i < 32; ++bit_i)
                out[32 * word_j + bit_i] = w.bit(i_wd + bit_i);
            i_wd += 32;
        }
        else
        {
            for (std::size_t bit_i = 0; bit_i < 32; ++bit_i)
                out[32 * word_j + bit_i] =
                    out[32 * (word_j - N_WD<S>)+bit_i] + out[32 * (word_j - 1) + bit_i];
        }
    }
}

template <typename QS, owf O>
void key_sched_constraints(
    QS* state, const masked_witness<QS, O>& w,
    const round_key_bits_t<QS, OWF_CONSTANTS<QS::secpar_v, O>,
                           OWF_CONSTANTS<QS::secpar_v, O>::WITNESS_BIT_DEGREE>& round_key_bits)
{
    constexpr secpar S = QS::secpar_v;
    using OC = OWF_CONSTANTS<S, O>;
    constexpr std::size_t D = OC::WITNESS_BIT_DEGREE;

    std::size_t i_wd = 0;         // bit offset of the round-key word that was xored in
    std::size_t i_rcon = 0;       // round constant index
    bool remove_rcon = true;      // for 256 bit, every second word has no round constant
    std::size_t i_in = 4 * (N_WD<S> - 1); // byte index of the S-box input word in the round keys
    bool rotate_word = true;      // for 256 bit we only rotate every second time

    auto sbox_out = state->template const_gfsecpar_array<8, D>();
    auto inv_out = state->template const_gfsecpar_array<8, D>();
    auto in_bits = state->template const_gfsecpar_array<8, D>();

#ifndef NDEBUG
    if constexpr (!QS::is_verifier)
    {
        // dump the committed key and the reconstructed first key-schedule word (once)
        static bool dumped = false;
        if (!dumped)
        {
            dumped = true;
            auto bit_value = [&](const auto& b)
            { return b.value() == poly_secpar<S>::set_zero() ? 0u : 1u; };
            std::fprintf(stderr, "[masked-diag sign] key=");
            for (std::size_t i = 0; i < secpar_to_bits(S) / 8; ++i)
                std::fprintf(stderr, "%02x", state->witness[i]);
            std::fprintf(stderr, " w4(reconstructed)=");
            for (std::size_t byte = 0; byte < 4; ++byte)
            {
                unsigned v = 0;
                for (std::size_t bit = 0; bit < 8; ++bit)
                    v |= bit_value(w.bit(secpar_to_bits(S) + 8 * byte + bit)) << bit;
                std::fprintf(stderr, "%02x", v);
            }
            std::fprintf(stderr, " C[0..4]=%02x%02x%02x%02x seed[0..4]=%02x%02x%02x%02x\n",
                         w.mask[0], w.mask[1], w.mask[2], w.mask[3], state->witness[16],
                         state->witness[17], state->witness[18], state->witness[19]);
        }
    }
#endif
    for (std::size_t sbox_j = 0; sbox_j < OC::OWF_KEY_SCHEDULE_SBOXES; ++sbox_j)
    {
        // S-box output: witness word minus the word that was xored in (and the round constant)
        for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
            sbox_out[bit_i] = w.bit(secpar_to_bits(S) + sbox_j * 8 + bit_i) +
                              round_key_bits[i_wd + 8 * (sbox_j % 4) + bit_i];
        if (sbox_j % 4 == 0 && remove_rcon)
        {
            for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
                if ((aes_round_constants[i_rcon] >> bit_i) & 1)
                    sbox_out[bit_i] = sbox_out[bit_i] + poly1::set_one();
            ++i_rcon;
        }
        inverse_sbox_affine<QS, D>(inv_out.data(), sbox_out.data());

        // S-box input: byte of the previous round key word (rotated for RotWord)
        const std::size_t row_k = sbox_j % 4;
        const std::size_t in_byte = rotate_word ? i_in + (row_k + 1) % 4 : i_in + row_k;
        for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
            in_bits[bit_i] = round_key_bits[8 * in_byte + bit_i];

        add_sbox_constraints<QS, D>(state, in_bits.data(), inv_out.data(), "key schedule sbox",
                                    sbox_j, 0);

        if (sbox_j % 4 == 3)
        {
            if (S == secpar::s192)
            {
                i_wd += 192;
                i_in += 24;
            }
            else
            {
                i_wd += 128;
                i_in += 16;
                if (S == secpar::s256)
                {
                    remove_rcon = !remove_rcon;
                    rotate_word = !rotate_word;
                }
            }
        }
    }
}

// Round keys of the public fixed key (EM), with the secret EM key baked into round key 0.
template <typename QS, owf O>
void load_fixed_round_key(
    const QS* state, const masked_witness<QS, O>& w,
    round_key_bits_t<QS, OWF_CONSTANTS<QS::secpar_v, O>,
                     OWF_CONSTANTS<QS::secpar_v, O>::WITNESS_BIT_DEGREE>& round_key_bits,
    const rijndael_round_keys<QS::secpar_v>* fixed_key)
{
    constexpr secpar S = QS::secpar_v;
    using OC = OWF_CONSTANTS<S, O>;
    constexpr std::size_t D = OC::WITNESS_BIT_DEGREE;
    const uint8_t* rk_bytes = reinterpret_cast<const uint8_t*>(fixed_key);

    for (std::size_t byte_j = 0; byte_j < OC::OWF_BLOCK_SIZE * (OC::OWF_ROUNDS + 1); ++byte_j)
    {
        for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
        {
            const auto c = poly1::load(rk_bytes[byte_j], bit_i);
            if (byte_j < OC::OWF_BLOCK_SIZE)
                round_key_bits[8 * byte_j + bit_i] = w.key_bit(8 * byte_j + bit_i) + c;
            else
                round_key_bits[8 * byte_j + bit_i] = qbit_t<QS, D>(c, state);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Encryption: one pair of S-box constraints per S-box, R rounds.
// ---------------------------------------------------------------------------------------------

template <typename QS, owf O>
void enc_constraints(
    QS* state, const masked_witness<QS, O>& w,
    const round_key_bits_t<QS, OWF_CONSTANTS<QS::secpar_v, O>,
                           OWF_CONSTANTS<QS::secpar_v, O>::WITNESS_BIT_DEGREE>& round_key_bits,
    std::size_t block_num, const owf_block<QS::secpar_v, O>& in,
    const owf_block<QS::secpar_v, O>& out)
{
    constexpr secpar S = QS::secpar_v;
    using OC = OWF_CONSTANTS<S, O>;
    constexpr std::size_t D = OC::WITNESS_BIT_DEGREE;
    constexpr std::size_t BS = OC::OWF_BLOCK_SIZE;
    using state_bits_t = std::array<byte_bits_t<QS, D>, BS>;

    // Extended-witness offset of the states of this block (same layout as faest_compute_witness).
    std::size_t witness_bit_offset =
        OC::OWF_KEY_WITNESS_BITS + block_num * OC::OWF_ENC_WITNESS_BITS_PER_BLOCK;

    state_bits_t sbox_in;   // S-box inputs of the current round (state positions)
    state_bits_t sbox_out;  // ShiftRows(SubBytes(sbox_in))
    state_bits_t inv_bits;  // S-box output before the affine map, back in state positions
    const auto zero = state->template const_gfsecpar_array<8, D>();
    sbox_in.fill(zero);
    sbox_out.fill(zero);
    inv_bits.fill(zero);

    // AddRoundKey with the input block
    const uint8_t* in_bytes = reinterpret_cast<const uint8_t*>(&in);
    for (std::size_t byte_j = 0; byte_j < BS; ++byte_j)
        for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
            sbox_in[byte_j][bit_i] = round_key_bits[8 * byte_j + bit_i] +
                                     poly1::load_offset8(&in_bytes[byte_j], bit_i);

    for (std::size_t round_j = 1; round_j <= OC::OWF_ROUNDS; ++round_j)
    {
        if (round_j < OC::OWF_ROUNDS)
        {
            // reconstructed from PRG(seed) + C
            for (std::size_t byte_j = 0; byte_j < BS; ++byte_j)
                for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
                    sbox_out[byte_j][bit_i] = w.bit(witness_bit_offset + 8 * byte_j + bit_i);
            witness_bit_offset += 8 * BS;
        }
        else
        {
            // last round, computed backwards from the output and the last round key
            const auto* last_round_key_bits = &round_key_bits[8 * BS * OC::OWF_ROUNDS];
            const uint8_t* out_bytes = reinterpret_cast<const uint8_t*>(&out);
            for (std::size_t byte_j = 0; byte_j < BS; ++byte_j)
                for (std::size_t bit_i = 0; bit_i < 8; ++bit_i)
                {
                    sbox_out[byte_j][bit_i] = last_round_key_bits[8 * byte_j + bit_i] +
                                              poly1::load_offset8(&out_bytes[byte_j], bit_i);
                    if constexpr (is_owf_with_aes_em(O))
                        // EM: output = E(k) + k
                        sbox_out[byte_j][bit_i] =
                            sbox_out[byte_j][bit_i] + w.key_bit(8 * byte_j + bit_i);
                }
        }

        // undo ShiftRows and the S-box affine map, so inv_bits[pos] = sbox_in[pos]^-1
        for (std::size_t col_j = 0; col_j < NUM_COLS<S, O>; ++col_j)
            for (std::size_t row_k = 0; row_k < 4; ++row_k)
            {
                const std::size_t in_index = 4 * col_j + row_k;
                const std::size_t pos = shift_rows_perm<S, O>(row_k, col_j);
                inverse_sbox_affine<QS, D>(inv_bits[pos].data(), sbox_out[in_index].data());
            }

        for (std::size_t byte_j = 0; byte_j < BS; ++byte_j)
            add_sbox_constraints<QS, D>(state, sbox_in[byte_j].data(), inv_bits[byte_j].data(),
                                        "encryption round/byte", round_j, byte_j);

        if (round_j < OC::OWF_ROUNDS)
        {
            // MixColumns and AddRoundKey give the next S-box inputs
            sbox_in = sbox_out;
            mix_columns_and_add_roundkey<S, O, QS, D>(state, sbox_in,
                                                       &round_key_bits[8 * BS * round_j]);
        }
    }
}

// Entry point: all constraints for the masked-PRG OWF relation.
//
// - `in`, `out`: OWF_BLOCKS input / output blocks (`in` is ignored for EM)
// - `mask`: the public mask C (OC::MASKED_BITS bits)
// - `fixed_key`: expanded public fixed key (EM only, nullptr otherwise)
template <typename QS, owf O>
void owf_constraints(QS* state, const owf_block<QS::secpar_v, O>* in,
                     const owf_block<QS::secpar_v, O>* out, const uint8_t* mask,
                     const rijndael_round_keys<QS::secpar_v>* fixed_key)
{
    constexpr secpar S = QS::secpar_v;
    using OC = OWF_CONSTANTS<S, O>;
    constexpr std::size_t D = OC::WITNESS_BIT_DEGREE;
    static_assert(QS::max_degree >= OC::QS_DEGREE);

    // committed witness (key | seed) consists of bits
    if constexpr (is_owf_with_witness_bits_check(O))
    {
        for (std::size_t i = 0; i < OC::WITNESS_BITS; ++i)
            state->add_bit_constraint(quicksilver_gfsecpar<QS>(state->get_witness_bit(i)));
    }
    if constexpr (is_owf_with_shrunk_keyspace(O))
    {
        const auto k0 = quicksilver_gfsecpar<QS>(state->get_witness_bit(0));
        const auto k1 = quicksilver_gfsecpar<QS>(state->get_witness_bit(1));
        state->add_constraint(k0 * k1);
    }

#ifndef NDEBUG
    if constexpr (!QS::is_verifier)
    {
        // combine_8 (via from_8_byte) must agree with the framework's combine_8_bits embedding
        for (unsigned c = 1; c < 256; c <<= 1)
        {
            auto gbits = state->template const_gf2_array<8>();
            auto sbits = state->template const_gfsecpar_array<8, 1>();
            for (std::size_t i = 0; i < 8; ++i)
            {
                gbits[i] = quicksilver_gf2<QS>(poly1::load(uint8_t(c), i), state);
                sbits[i] = quicksilver_gfsecpar<QS, 1>(poly1::load(uint8_t(c), i), state);
            }
            const auto ref = quicksilver_gfsecpar<QS>::combine_8_bits(gbits.data());
            if (!(combine_8<QS, 1>(sbits.data()).value() == ref.value()))
                diag_report("GF(2^8) embedding (combine_8 vs combine_8_bits)", "byte", c, 0);
        }
    }
#endif
    const masked_witness<QS, O> w{state, mask};
    auto round_key_bits =
        state->template const_gfsecpar_array<8 * OC::OWF_BLOCK_SIZE*(OC::OWF_ROUNDS + 1), D>();

    if constexpr (is_owf_with_aes_ecb(O))
    {
        key_sched_fwd<QS, O>(w, round_key_bits);
        key_sched_constraints<QS, O>(state, w, round_key_bits);
        for (std::size_t i = 0; i < OC::OWF_BLOCKS; ++i)
            enc_constraints<QS, O>(state, w, round_key_bits, i, in[i], out[i]);
    }
    else if constexpr (is_owf_with_aes_em(O))
    {
        static_assert(OC::OWF_BLOCKS == 1);
        load_fixed_round_key<QS, O>(state, w, round_key_bits, fixed_key);
        const auto zero_block = owf_block<S, O>::set_low32(0);
        enc_constraints<QS, O>(state, w, round_key_bits, 0, zero_block, out[0]);
        (void)in;
    }
    else
    {
        static_assert(false, "unsupported OWF");
    }
}

} // namespace faest::zk::masked

#endif
