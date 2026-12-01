#!/usr/bin/env python3
# Adds the smaller-tau MAJ7 parameter sets to the explicit instantiation lists.
# Run from the faest-cpp repo root after copying in parameters.hpp, owf_proof_v3_masked.cpp,
# meson.build and tools/vole_mult_tables.py. Safe to re-run.
import sys

M = ["faest_128_maj7_tau10", "faest_128_maj7_tau9", "faest_128_maj7_tau8",
     "faest_em_128_maj7_tau10", "faest_em_128_maj7_tau9", "faest_em_128_maj7_tau8"]

if "faest_128_maj7_tau8" not in open("parameters.hpp").read():
    sys.exit("parameters.hpp has no tau sets - copy the new parameters.hpp first")
if "128_tau8" not in open("tools/vole_mult_tables.py").read():
    sys.exit("tools/vole_mult_tables.py lacks the new presets - copy it into tools/ first")


def anchor_of(s, fmt):
    for last in ("faest_em_128_f_maj15", "faest_em_128_f_maj7"):
        a = fmt.format(last)
        if s.count(a) == 1:
            return a
    return None


for path, fmt in (("faest.cpp", "INST_FAEST(v3_masked::{});"),
                  ("vole_commit.cpp", "INST_CRT_VOLE_COMMIT_RECONSTRUCT(v3_masked::{});")):
    s = open(path).read()
    if "maj7_tau" in s:
        print("already done", path)
        continue
    a = anchor_of(s, fmt)
    if not a:
        sys.exit(f"{path}: no v3_masked anchor found (run patch_masked.py / patch_maj15.py first)")
    open(path, "w").write(s.replace(a, a + "".join("\n" + fmt.format(m) for m in M)))
    print("patched", path)

s = open("small_vole.cpp").read()
if "maj7_tau" in s:
    print("already done small_vole.cpp")
else:
    last = "faest_em_128_f_maj15" if "faest_em_128_f_maj15" in s else "faest_em_128_f_maj7"
    lines, out = s.split("\n"), []
    for line in lines:
        out.append(line)
        if f"v3_masked::{last}>" in line:
            out += [line.replace(last, m) for m in M]
    if len(out) - len(lines) != 2 * len(M):
        sys.exit("small_vole.cpp: expected one vole_sender and one vole_receiver line to extend")
    open("small_vole.cpp", "w").write("\n".join(out))
    print("patched small_vole.cpp")
print("done")
