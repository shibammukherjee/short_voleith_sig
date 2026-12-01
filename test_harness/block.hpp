// MOCK of block.hpp
#ifndef BLOCK_HPP
#define BLOCK_HPP
#include <cstdint>
#include <cstring>
namespace faest {
template <std::size_t bits> struct block {
    uint64_t data[(bits + 63) / 64];
    static block set_zero() { block b; std::memset(&b, 0, sizeof(b)); return b; }
    static block set_low32(uint32_t x) { block b = set_zero(); b.data[0] = x; return b; }
    bool any_zeros() const;
    block operator^(const block& o) const { block r; for (size_t i = 0; i < sizeof(data) / 8; ++i) r.data[i] = data[i] ^ o.data[i]; return r; }
};
using block128 = block<128>;
using block192 = block<192>;
using block256 = block<256>;
using vole_block = block<256>;
}
#ifndef ALWAYS_INLINE
#define ALWAYS_INLINE inline
#endif
#endif
