#!/usr/bin/env python3
"""
FAEST signature size for a given witness length (ell) and QuickSilver
constraint degree (d), at lambda = 128.

Usage:  faest_size.py ELL D [--tau-s N] [--tau-f N] [--em]

Formulas:

  v3 (round-3 spec, Sec. 3.1) -- degree is the explicit parameter d_zk:
      size = tau*ell
           + (d + 3)*nbar_mult        gate corrections c_mult; d+3 = n_mask
           + 4*lam                    VOLE check response u~   (4 masks)
           + (d - 1)*lam              ZK responses a~_1..a~_{d-1}
           + T_open*lam + n_leafcom*lam*tau + lam + 128 + 32

  v2 (round-2 spec, Sec. 3.1) -- published as size = tau*(ell + 3*lam + B),
      which is tau copies of lhat = ell + 3*lam + B, where the 3*lam + B is
      1 VOLE-check mask (lam + B) + d ZK masks (d*lam) at the hard-coded
      d = 2. Generalising that one term to arbitrary d:
      size = tau*(ell + (d + 1)*lam + B)
           + T_open*lam + n_leafcom*lam*tau + lam + 128 + 32
      At d = 2 this is exactly the published formula.

The v2 generalisation is an extrapolation, not something the v2 spec states:
in v2 every mask costs a full lam-bit row in each of the tau small VOLEs,
whereas v3's CRT/free-XOR trick drops a mask to nbar_mult correction bits
(spec: "from (tau-1)*lam correction bits down to n_mult"). That is the whole
reason the two versions scale so differently in d.
"""

import argparse

LAM = 128
B_V2 = 16
NBAR_MULT = 312          # lam=128, both s and f (depends on lam, tau, w_grind)


# name, tau, T_open, n_leafcom, spec ell, spec d, spec size (bytes)
SETS = {
    "v2": {
        "FAEST":    [("128s", 11, 102, 3, 1280, 2, 4506),
                     ("128f", 16, 110, 3, 1280, 2, 5924)],
        "FAEST-EM": [("128s", 11, 103, 2,  960, 2, 3906),
                     ("128f", 16, 112, 2,  960, 2, 5060)],
    },
    "v3": {
        "FAEST":    [("128s", 11, 102, 3,  960, 7, 4066),
                     ("128f", 17, 108, 3,  960, 7, 5170)],
        "FAEST-EM": [("128s", 11, 103, 2,  640, 7, 3466),
                     ("128f", 17, 105, 2,  640, 7, 4170)],
    },
}


def size_v2(ell, d, tau, T_open, n_leafcom, lam=LAM, B=B_V2):
    bits = (tau * (ell + (d + 1) * lam + B)
            + T_open * lam + n_leafcom * lam * tau
            + lam + 128 + 32)
    return bits


def size_v3(ell, d, tau, T_open, n_leafcom, lam=LAM, nbar_mult=NBAR_MULT):
    bits = (tau * ell
            + (d + 3) * nbar_mult
            + 4 * lam
            + (d - 1) * lam
            + T_open * lam + n_leafcom * lam * tau
            + lam + 128 + 32)
    return bits


FN = {"v2": size_v2, "v3": size_v3}


def to_bytes(bits):
    return bits // 8 if bits % 8 == 0 else (bits + 7) // 8


def main():
    ap = argparse.ArgumentParser(description="FAEST v2/v3 signature size at lambda=128")
    ap.add_argument("ell", type=int, help="witness length in bits")
    ap.add_argument("d", type=int, help="QuickSilver constraint degree")
    ap.add_argument("--tau-s", type=int, help="override tau for the 's' variant")
    ap.add_argument("--tau-f", type=int, help="override tau for the 'f' variant")
    ap.add_argument("--em", action="store_true", help="FAEST-EM instead of FAEST")
    args = ap.parse_args()

    if args.d < 2:
        ap.error("degree must be at least 2")

    family = "FAEST-EM" if args.em else "FAEST"
    print(f"\nlambda = 128   {family}   ell = {args.ell}   d = {args.d}\n")
    label_w = len(family) + 10
    print(f"  {'variant':<{label_w}}{'tau':>5}{'T_open':>8}{'size':>10}"
          f"{'vs. spec':>11}   spec default")
    print("  " + "-" * (label_w + 45))

    for ver in ("v2", "v3"):
        for suffix, tau, T_open, nlc, spec_ell, spec_d, spec_size in SETS[ver][family]:
            override = args.tau_s if suffix == "128s" else args.tau_f
            tau_used = override if override else tau
            note = f"ell={spec_ell}, d={spec_d} -> {spec_size} B"
            if override and override != tau:
                note += f"  [tau forced {tau}->{override}, T_open not retuned]"
            size = to_bytes(FN[ver](args.ell, args.d, tau_used, T_open, nlc))
            label = f"{family} {ver}-{suffix}"
            print(f"  {label:<{label_w}}{tau_used:>5}{T_open:>8}"
                  f"{size:>8} B{size - spec_size:>+10}   {note}")

    print()
    dv2_d = SETS["v2"][family][0][1] * LAM // 8
    print(f"  per +1 degree:  v2 = tau*lambda bits "
          f"({dv2_d} B at tau=11, {SETS['v2'][family][1][1] * LAM // 8} B at tau=16)")
    print(f"                  v3 = nbar_mult + lambda = {NBAR_MULT + LAM} bits "
          f"= {(NBAR_MULT + LAM) // 8} B  (independent of tau)")
    print(f"  per +1 witness bit:  tau bits in both versions\n")


if __name__ == "__main__":
    main()