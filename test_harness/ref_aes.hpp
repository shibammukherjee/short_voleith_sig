#ifndef REF_AES_HPP
#define REF_AES_HPP
#include <cstdint>
#include <cstring>
#include "aes_defs.hpp"
namespace refaes {
using faest::aes_round_constants;
// ---------------------------------------------------------------- reference AES-128
inline uint8_t SBOX[256];
inline void init_sbox()
{
    auto mul = [](uint8_t a, uint8_t b)
    {
        uint8_t r = 0;
        for (int i = 0; i < 8; ++i)
        {
            if (b & 1)
                r ^= a;
            a = (a << 1) ^ ((a & 0x80) ? 0x1b : 0);
            b >>= 1;
        }
        return r;
    };
    for (int x = 0; x < 256; ++x)
    {
        uint8_t inv = 0;
        for (int y = 1; y < 256 && x; ++y)
            if (mul(x, y) == 1)
                inv = y;
        uint8_t s = inv;
        for (int i = 1; i < 5; ++i)
            s ^= (uint8_t)((inv << i) | (inv >> (8 - i)));
        SBOX[x] = s ^ 0x63;
    }
}
inline uint8_t xt(uint8_t a) { return (a << 1) ^ ((a & 0x80) ? 0x1b : 0); }
inline void key_expand(const uint8_t key[16], uint8_t rk[176])
{
    memcpy(rk, key, 16);
    for (int i = 4; i < 44; ++i)
    {
        uint8_t t[4];
        memcpy(t, rk + 4 * (i - 1), 4);
        if (i % 4 == 0)
        {
            uint8_t u[4] = {SBOX[t[1]], SBOX[t[2]], SBOX[t[3]], SBOX[t[0]]};
            u[0] ^= aes_round_constants[i / 4 - 1];
            memcpy(t, u, 4);
        }
        for (int j = 0; j < 4; ++j)
            rk[4 * i + j] = rk[4 * (i - 4) + j] ^ t[j];
    }
}
// after = ShiftRows(SubBytes(st)); st = (MixColumns unless last)(after) ^ rk_round
inline void round_fn(uint8_t st[16], uint8_t after[16], const uint8_t* rk, bool last)
{
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            after[4 * c + r] = SBOX[st[4 * ((c + r) % 4) + r]];
    for (int c = 0; c < 4; ++c)
    {
        const uint8_t* a = after + 4 * c;
        for (int r = 0; r < 4; ++r)
            st[4 * c + r] = last ? a[r]
                                 : (uint8_t)(xt(a[r]) ^ xt(a[(r + 1) % 4]) ^ a[(r + 1) % 4] ^
                                             a[(r + 2) % 4] ^ a[(r + 3) % 4]);
        for (int r = 0; r < 4; ++r)
            st[4 * c + r] ^= rk[4 * c + r];
    }
}

}
#endif
