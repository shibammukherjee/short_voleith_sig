#!/usr/bin/env python3
# Adds the v3_masked parameter sets to the explicit instantiation lists, the roundtrip test and
# the benchmarks. Run from the faest-cpp repo root. Safe to re-run: already-applied edits are skipped.
import re
import sys

M = ["faest_128_s", "faest_128_f", "faest_em_128_s", "faest_em_128_f",
     "faest_128_s_maj7", "faest_128_f_maj7", "faest_em_128_s_maj7", "faest_em_128_f_maj7"]


def read(p):
    return open(p).read()


def write(p, s):
    open(p, "w").write(s)
    print("patched", p)


def insert_after(path, anchor, add, marker):
    s = read(path)
    if marker in s:
        print("already done", path)
        return
    if s.count(anchor) != 1:
        sys.exit(f"{path}: anchor not found exactly once: {anchor!r}")
    write(path, s.replace(anchor, anchor + add))


# 0) masked sets must NOT be in ALL_FAEST_INSTANCES (TV-based tests can't cover them)
s = read("parameters.hpp")
new = re.sub(r"#define ALL_FAEST_INSTANCES[^\n]*(\\\n[^\n]*)*",
             "#define ALL_FAEST_INSTANCES ALL_FAEST_V2_INSTANCES, ALL_FAEST_V3_INSTANCES", s, count=1)
if "ALL_FAEST_V3_MASKED_INSTANCES" not in s:
    sys.exit("parameters.hpp: ALL_FAEST_V3_MASKED_INSTANCES missing - copy the new parameters.hpp first")
if new != s:
    write("parameters.hpp", new)
else:
    print("already done parameters.hpp")

# 1) faest.cpp
insert_after("faest.cpp", "INST_FAEST(v3::faest_em_256_s);",
             "\n\n" + "\n".join(f"INST_FAEST(v3_masked::{m});" for m in M),
             "INST_FAEST(v3_masked::")

# 2) vole_commit.cpp (CRT VOLECommit, like v3)
insert_after("vole_commit.cpp", "INST_CRT_VOLE_COMMIT_RECONSTRUCT(v3::faest_em_256_s);",
             "\n\n" + "\n".join(f"INST_CRT_VOLE_COMMIT_RECONSTRUCT(v3_masked::{m});" for m in M),
             "INST_CRT_VOLE_COMMIT_RECONSTRUCT(v3_masked::")

# 3) small_vole.cpp: sender + receiver (no apply_correction, same as v3)
snd = ("template void vole_sender<v3::faest_em_256_f>(unsigned int, const block_secpar<v3::faest_em_256_f::secpar_v>* __restrict__, "
       "block128, uint32_t, const vole_block* __restrict__, vole_block* __restrict__, vole_block* __restrict__);")
rcv = ("template void vole_receiver<v3::faest_em_256_f>(unsigned int, const block_secpar<v3::faest_em_256_f::secpar_v>* __restrict__, "
       "block128, uint32_t, const vole_block* __restrict__, vole_block* __restrict__, const uint8_t* __restrict__);")
insert_after("small_vole.cpp", snd,
             "".join("\n" + snd.replace("v3::faest_em_256_f", f"v3_masked::{m}") for m in M),
             "vole_sender<v3_masked::")
insert_after("small_vole.cpp", rcv,
             "".join("\n" + rcv.replace("v3::faest_em_256_f", f"v3_masked::{m}") for m in M),
             "vole_receiver<v3_masked::")

# 4) roundtrip test only (the other test cases need known-answer vectors)
p = "test/test_faest.cpp"
s = read(p)
old = 'TEMPLATE_TEST_CASE("keygen/sign/verify", "[faest]", ALL_FAEST_INSTANCES)'
if "ALL_FAEST_V3_MASKED_INSTANCES" in s:
    print("already done", p)
elif s.count(old) == 1:
    write(p, s.replace(old, 'TEMPLATE_TEST_CASE("keygen/sign/verify", "[faest]", ALL_FAEST_INSTANCES,\n'
                            '                   ALL_FAEST_V3_MASKED_INSTANCES)'))
else:
    sys.exit(f"{p}: keygen/sign/verify test case not found")

# 5) benchmarks
p = "test/bench_faest.cpp"
s = read(p)
old = "#define ALL_FAEST_VARIANTS ALL_FAEST_INSTANCES\n"
if "ALL_FAEST_V3_MASKED_INSTANCES" in s:
    print("already done", p)
elif s.count(old) == 1:
    write(p, s.replace(old, "#define ALL_FAEST_VARIANTS ALL_FAEST_INSTANCES, ALL_FAEST_V3_MASKED_INSTANCES\n"))
else:
    sys.exit(f"{p}: ALL_FAEST_VARIANTS define not found")

print("done")
