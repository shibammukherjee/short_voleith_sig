#!/usr/bin/env python3
# Makes the explicit instantiation lists match the MAJ-7-only parameter sets: removes every
# v3_masked entry from faest.cpp, vole_commit.cpp and small_vole.cpp and re-adds exactly the
# sets below. Also adds a v3_masked run to bench.sh. Run from the faest-cpp repo root after
# copying in parameters.hpp and owf_proof_v3_masked.cpp. Safe to re-run.
import re
import sys

KEEP = ["faest_128_s_maj7", "faest_128_f_maj7", "faest_em_128_s_maj7", "faest_em_128_f_maj7",
        "faest_128_maj7_tau10", "faest_128_maj7_tau9", "faest_128_maj7_tau8",
        "faest_em_128_maj7_tau10", "faest_em_128_maj7_tau9", "faest_em_128_maj7_tau8"]

ps = open("parameters.hpp").read()
if "faest_128_maj7_tau8" not in ps or "faest_128_s_maj15" in ps:
    sys.exit("parameters.hpp is not the MAJ-7-only version - copy the new one first")


def rewrite(path, anchor_pat, make):
    lines = [l for l in open(path).read().split("\n") if "v3_masked::" not in l]
    idx = [i for i, l in enumerate(lines) if re.search(anchor_pat, l)]
    if not idx:
        sys.exit(f"{path}: no line matching {anchor_pat!r}")
    out = []
    for i, l in enumerate(lines):
        out.append(l)
        if i in idx:
            out += make(l)
    # collapse runs of blank lines left behind by removals
    s = re.sub(r"\n{3,}", "\n\n", "\n".join(out))
    open(path, "w").write(s)
    print(f"rewrote {path}: {sum('v3_masked::' in l for l in s.split(chr(10)))} v3_masked lines")


rewrite("faest.cpp", r"^INST_FAEST\(v3::faest_em_256_s\);",
        lambda l: [""] + [f"INST_FAEST(v3_masked::{k});" for k in KEEP])
rewrite("vole_commit.cpp", r"^INST_CRT_VOLE_COMMIT_RECONSTRUCT\(v3::faest_em_256_s\);",
        lambda l: [""] + [f"INST_CRT_VOLE_COMMIT_RECONSTRUCT(v3_masked::{k});" for k in KEEP])
rewrite("small_vole.cpp", r"^template void vole_(sender|receiver)<v3::faest_em_256_f>",
        lambda l: [l.replace("v3::faest_em_256_f", f"v3_masked::{k}") for k in KEEP])

# bench.sh: add a v3_masked run next to every v3 run, and to the tarball
try:
    b = open("bench.sh").read()
except FileNotFoundError:
    b = None
if b is None:
    print("bench.sh not found - skipped")
elif "v3_masked" in b:
    print("already done bench.sh")
else:
    out, n = [], 0
    for l in b.split("\n"):
        if "tar " in l and "_bench_v3.xml" in l:
            l = re.sub(r'("?\$\{?prefix\}?_bench_v3\.xml"?)',
                       lambda m: m.group(1) + " " + m.group(1).replace("_bench_v3.xml", "_bench_v3_masked.xml"), l)
        out.append(l)
        if "bench variants - v3::" in l and "_bench_v3.xml" in l:
            out.append(l.replace("bench variants - v3::", "bench variants - v3_masked::")
                        .replace("_bench_v3.xml", "_bench_v3_masked.xml"))
            n += 1
    if n:
        open("bench.sh", "w").write("\n".join(out))
        print(f"patched bench.sh ({n} v3_masked run(s) added)")
    else:
        print("bench.sh: no v3 benchmark line recognised - add the v3_masked run by hand")
print("done")
