// MOCK of aes.hpp backed by the reference AES-128 (only s128 is implemented).
#ifndef AES_HPP
#define AES_HPP
#include "aes_defs.hpp"
#include "block.hpp"
#include "constants.hpp"
#include "ref_aes.hpp"
namespace faest {
template <secpar S> inline void aes_keygen(aes_round_keys<S>* rk, block_secpar<S> key)
{ refaes::key_expand(reinterpret_cast<const uint8_t*>(&key), reinterpret_cast<uint8_t*>(rk)); }
template <secpar S> inline void rijndael_keygen(rijndael_round_keys<S>* rk, block_secpar<S> key)
{ aes_keygen<S>(rk, key); }
template <secpar S>
inline void aes_round_function(const aes_round_keys<S>* rk, block128* blk, block128* after, size_t round)
{
    refaes::round_fn(reinterpret_cast<uint8_t*>(blk), reinterpret_cast<uint8_t*>(after),
                     reinterpret_cast<const uint8_t*>(rk) + 16 * round, round == AES_ROUNDS<S>);
}
void rijndael192_round_function(const rijndael192_round_keys*, block192*, block192*, size_t);
void rijndael256_round_function(const rijndael256_round_keys*, block256*, block256*, size_t);
template <secpar S, size_t num_keys, size_t blocks_per_key>
void aes_keygen_ecb(const block_secpar<S>*, aes_round_keys<S>*, block128*);
template <secpar S, size_t num_keys, uint32_t num_blocks>
void rijndael_fixed_key_ctr(const rijndael_round_keys<S>*, const block_secpar<S>*, const block_secpar<S>&,
                            const uint32_t*, const uint32_t*, block_secpar<S>*);
}
#endif
