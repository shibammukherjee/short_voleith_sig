#include "owf_proof.inc"

namespace faest
{

// Only the XOR_22-MAJ_7 predicate is instantiated.
INST_OWF_CONSTRAINTS(v3_masked::faest_128_s_maj7);
INST_OWF_CONSTRAINTS(v3_masked::faest_128_f_maj7);
INST_OWF_CONSTRAINTS(v3_masked::faest_em_128_s_maj7);
INST_OWF_CONSTRAINTS(v3_masked::faest_em_128_f_maj7);
INST_OWF_CONSTRAINTS(v3_masked::faest_128_maj7_tau10);
INST_OWF_CONSTRAINTS(v3_masked::faest_128_maj7_tau9);
INST_OWF_CONSTRAINTS(v3_masked::faest_128_maj7_tau8);
INST_OWF_CONSTRAINTS(v3_masked::faest_em_128_maj7_tau10);
INST_OWF_CONSTRAINTS(v3_masked::faest_em_128_maj7_tau9);
INST_OWF_CONSTRAINTS(v3_masked::faest_em_128_maj7_tau8);

} // namespace faest
