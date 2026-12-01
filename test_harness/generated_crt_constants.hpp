// MOCK of the generated CRT headers (only N_MULT is needed here)
namespace faest {
template <> struct N_MULT_TRAIT<secpar::s128, 11, 121> { static constexpr size_t N_MULT = 312; };
template <> struct N_MULT_TRAIT<secpar::s128, 17, 120> { static constexpr size_t N_MULT = 312; };
}
