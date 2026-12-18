# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate a sphere Mie base (mkbase format) against miepython.

The base `bases/base_sph_25/average` stores one `data.txt` per (mRe, mIm)
grid point with the mkbase columns

    x Cext Cabs Cback Qext Qabs Qback S11 S22 n

and the conventions (lambda_ref = 2*pi um, so x = r[um] and k = 1 um^-1):

    x                      size parameter for lambda = 6.28 um
    Q*                     Mie efficiencies
    C* = Q* * pi * x^2     cross sections [um^2]
    S11 = S22 = Cback/(4 pi)   dSigma/dOmega(theta=pi) [um^2/sr]
    Cback                  4*pi*dSigma/dOmega(pi)  (sphere family convention)

Every table row is recomputed with miepython (efficiencies_mx for the
efficiencies, S1_S2 with norm='wiscombe' for the backscatter amplitudes)
and compared; the table-internal identities are checked as well.

Because a mismatch can come from the *labels* rather than the content, the
tool also extracts the effective (n, k) of each table from its Rayleigh
limits and repeats the comparison at that effective m.  The error profile
vs size parameter x shows where agreement degrades.
"""

from __future__ import annotations

import argparse
import cmath
import json
import math
import re
from importlib.metadata import version as pkg_version
from pathlib import Path

import miepython
import numpy as np

HEADER = ["x", "Cext", "Cabs", "Cback", "Qext", "Qabs", "Qback", "S11", "S22", "n"]
DIR_RE = re.compile(r"mre_([0-9.]+)_mim_([0-9.]+)")
# With norm='wiscombe' (|S1|^2 + |S2|^2)/2 at mu equals dSigma/dOmega(theta)
# in units of 1/k^2; the base is tabulated at k = 1 um^-1.
AMPS_NORM = "wiscombe"
IDENT_TOL = 1e-8
AMP_TOL = 1e-6
TINY = np.finfo(float).tiny
# Rayleigh-limit window for the effective-m fit (row 0 of the base is an
# outlier, so the window starts above it).
FIT_WINDOW = (0.02, 0.06)
XBINS = [(0.0, 0.1), (0.1, 0.5), (0.5, 5.0), (5.0, 50.0), (50.0, math.inf)]


def find_repo_root(start: Path) -> Path:
    for p in (start, *start.parents):
        if (p / "bases").is_dir():
            return p
    raise SystemExit("cannot locate the repo root (no bases/ directory above)")


def parse_dirname(name: str):
    m = DIR_RE.fullmatch(name)
    if not m:
        raise SystemExit(f"unexpected table directory name: {name}")
    return float(m.group(1)), float(m.group(2))


def load_table(path: Path):
    with path.open() as f:
        header = f.readline().lstrip("#").split()
    if header != HEADER:
        raise SystemExit(f"{path}: unexpected header {header}")
    data = np.loadtxt(path)
    if data.ndim != 2 or data.shape[1] != len(HEADER):
        raise SystemExit(f"{path}: expected {len(HEADER)} columns")
    return {name: data[:, i] for i, name in enumerate(HEADER)}


def compute_theory(m: complex, x: np.ndarray):
    """Mie theory for one (m, x-grid): qext, qabs, qback, dSigma/dOmega(pi)."""
    qext, qsca, qback, _ = miepython.efficiencies_mx(m, x)
    qabs = qext - qsca
    s11 = np.empty_like(x)
    for i, xi in enumerate(x):
        s1, s2 = miepython.S1_S2(m, float(xi), [-1.0], norm=AMPS_NORM)
        s11[i] = (abs(s1[0]) ** 2 + abs(s2[0]) ** 2) / 2.0
    return qext, qabs, qback, s11


def fit_effective_m(x: np.ndarray, qext: np.ndarray, qabs: np.ndarray):
    """Effective (n, k) from the Rayleigh limits of a table.

    Qsca/x^4 -> (8/3)|u|^2 and Qabs/x -> 4*Im(u) with u = (m^2-1)/(m^2+2);
    m = n + i*k follows from m^2 = (1+2u)/(1-u).  Verified against synthetic
    miepython tables on the same grid: |dn| <= 3e-5, |dk| <= 2e-6.
    """
    qsca = qext - qabs
    w = (x > FIT_WINDOW[0]) & (x < FIT_WINDOW[1])
    a = float(np.mean(qsca[w] / x[w] ** 4))   # (8/3)|u|^2
    b = float(np.mean(qabs[w] / x[w]))        # 4*Im(u)
    im_u = b / 4.0
    re_u = math.sqrt(max(3.0 * a / 8.0 - im_u * im_u, 0.0))
    u = complex(re_u, im_u)
    m = cmath.sqrt((1.0 + 2.0 * u) / (1.0 - u))
    return m.real, abs(m.imag)


def rel_err(got, want, scale):
    """Row-wise relative error with Acc semantics for zero-valued theory."""
    diff = np.abs(got - want)
    zero = np.abs(want) < 1e-12 * scale
    out = diff / np.maximum(np.abs(want), TINY)
    out[zero] = diff[zero] / scale[zero]
    return out


class Acc:
    """Max relative deviation with a scale floor for zero-valued theory."""

    def __init__(self):
        self.rel_max = 0.0
        self.zero_max = 0.0  # max |got-want|/scale where |want| < 1e-12*scale

    def add(self, got, want, scale):
        diff = np.abs(got - want)
        floor = 1e-12 * scale
        zero = np.abs(want) < floor
        rel_max = 0.0
        zero_max = 0.0
        if (~zero).any():
            rel_max = float((diff[~zero] / np.abs(want[~zero])).max())
        if zero.any():
            zero_max = float((diff[zero] / scale[zero]).max())
        self.rel_max = max(self.rel_max, rel_max)
        self.zero_max = max(self.zero_max, zero_max)
        return rel_max, zero_max


def main(argv=None):
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--base", type=Path, default=None,
                    help="base directory with mre_*_mim_*/data.txt "
                         "(default: <repo>/bases/base_sph_25/average)")
    ap.add_argument("--tol", type=float, default=5e-3,
                    help="gate: max relative deviation vs Mie theory")
    ap.add_argument("--top", type=int, default=5,
                    help="number of worst rows to print")
    ap.add_argument("--json", type=Path, default=None,
                    help="write the full report to this JSON file")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args(argv)

    base = args.base
    if base is None:
        base = find_repo_root(Path(__file__).resolve()) / "bases" / "base_sph_25" / "average"
    if not base.is_dir():
        raise SystemExit(f"base directory not found: {base}")

    tables = sorted(base.glob("mre_*_mim_*"), key=lambda p: parse_dirname(p.name))
    if not tables:
        raise SystemExit(f"no mre_*_mim_* tables under {base}")

    grid_ref = None
    grid_shared = True
    mre_set, mim_set = set(), set()
    cols_cmp = ("Qext", "Qabs", "Qback", "Cext", "Cabs", "Cback", "S11")
    cols_fit = ("Qext", "Qabs", "Qback", "S11")
    acc = {c: Acc() for c in cols_cmp}
    acc_fit = {c: Acc() for c in cols_fit}
    prof = {stage: {c: [0.0] * len(XBINS) for c in ("Qext", "Qback")}
            for stage in ("label", "fit")}
    worst = []  # (err, col, table, x, got, want)
    worst_fit = []
    ident = {"C=Q*pi*x^2": 0.0, "Cback=4pi*S11": 0.0, "S11=S22": 0.0, "n=1": 0.0}
    amp_dev = 0.0
    per_table = []

    for tdir in tables:
        mre, mim = parse_dirname(tdir.name)
        mre_set.add(mre)
        mim_set.add(mim)
        cols = load_table(tdir / "data.txt")
        x = cols["x"]
        if np.any(np.diff(x) <= 0):
            raise SystemExit(f"{tdir}: x grid is not strictly increasing")
        if grid_ref is None:
            grid_ref = x.copy()
        elif not np.array_equal(x, grid_ref):
            grid_shared = False

        m = complex(mre, -mim)
        tqext, tqabs, tqback, ts11 = compute_theory(m, x)
        pix2 = np.pi * x * x
        scale_q = tqext
        scale_c = tqext * pix2
        want = {"Qext": tqext, "Qabs": tqabs, "Qback": tqback,
                "Cext": tqext * pix2, "Cabs": tqabs * pix2,
                "Cback": tqback * pix2, "S11": ts11}

        n_fit, k_fit = fit_effective_m(x, cols["Qext"], cols["Qabs"])
        m_fit = complex(n_fit, -k_fit)
        fext, fabs, fback, fs11 = compute_theory(m_fit, x)
        want_fit = {"Qext": fext, "Qabs": fabs, "Qback": fback, "S11": fs11}

        rec = {"dir": tdir.name, "mRe": mre, "mIm": mim,
               "rows": int(x.size), "nFit": n_fit, "kFit": k_fit,
               "maxRel": {}, "zeroAbs": {}, "maxRelFit": {}}
        for col in cols_cmp:
            g, w = cols[col], want[col]
            scale = scale_c if col.startswith("C") else scale_q
            rec["maxRel"][col], rec["zeroAbs"][col] = acc[col].add(g, w, scale)
        for col in cols_fit:
            g, w = cols[col], want_fit[col]
            rec["maxRelFit"][col] = acc_fit[col].add(g, w, scale_q)[0]

        for stage, wc in (("label", want), ("fit", want_fit)):
            for col in ("Qext", "Qback"):
                err = rel_err(cols[col], wc[col], scale_q)
                for bi, (lo, hi) in enumerate(XBINS):
                    sel = (x >= lo) & (x < hi)
                    if sel.any():
                        prof[stage][col][bi] = max(prof[stage][col][bi],
                                                   float(err[sel].max()))

        for col in ("Qext", "Qabs", "Qback", "S11"):
            g, w = cols[col], want[col]
            err = rel_err(g, w, scale_q)
            j = int(np.argmax(err))
            worst.append((float(err[j]), col, tdir.name, float(x[j]),
                          float(g[j]), float(w[j])))
            errf = rel_err(cols[col], want_fit[col], scale_q)
            j = int(np.argmax(errf))
            worst_fit.append((float(errf[j]), col, tdir.name, float(x[j]),
                              float(cols[col][j]), float(want_fit[col][j])))

        # Table-internal identities (pure text-level consistency).
        with np.errstate(divide="ignore", invalid="ignore"):
            def rel_id(a, b):
                ok = b != 0
                return float(np.max(np.abs(a[ok] / b[ok] - 1.0))) if ok.any() else 0.0

            ident["C=Q*pi*x^2"] = max(
                ident["C=Q*pi*x^2"],
                rel_id(cols["Cext"], cols["Qext"] * pix2),
                rel_id(cols["Cback"], cols["Qback"] * pix2),
                rel_id(cols["Cabs"], cols["Qabs"] * pix2))
            ident["Cback=4pi*S11"] = max(
                ident["Cback=4pi*S11"],
                rel_id(cols["Cback"], 4.0 * np.pi * cols["S11"]))
            ident["S11=S22"] = max(ident["S11=S22"], rel_id(cols["S11"], cols["S22"]))
            ident["n=1"] = max(ident["n=1"], float(np.max(np.abs(cols["n"] - 1.0))))

        # miepython-internal normalization: amplitudes vs qback.
        ratio = ts11 / np.maximum(tqback * x * x / 4.0, TINY)
        amp_dev = max(amp_dev, float(np.max(np.abs(ratio - 1.0))))

        per_table.append(rec)

    # ---- report ----------------------------------------------------------
    if grid_ref is None:
        raise SystemExit("no tables processed")

    def line(s=""):
        if not args.quiet:
            print(s)

    def comp_block(title, accs, rec_key):
        line(f"  {title}")
        line(f"    {'column':6s} {'median':>9s} {'p99':>9s} {'max':>9s}  worst table")
        for col in accs:
            vals = np.array([t[rec_key][col] for t in per_table])
            imax = int(np.argmax(vals))
            line(f"    {col:6s} {np.median(vals):9.2e} {np.percentile(vals, 99):9.2e} "
                 f"{vals[imax]:9.2e}  {per_table[imax]['dir']}")
        for col in accs:
            if accs[col].zero_max > 0:
                line(f"    {'':6s} {col}: zero-regime |got-want|/qext-scale max "
                     f"{accs[col].zero_max:.2e}")

    line(f"Mie validation: {base}")
    line(f"  miepython {pkg_version('miepython')}, numpy {np.__version__}")
    line(f"  tables: {len(tables)} (mRe {len(mre_set)} x mIm {len(mim_set)}), "
         f"x-grid: {grid_ref.size} pts [{grid_ref[0]:.4g} .. {grid_ref[-1]:.4g}], "
         f"shared: {'yes' if grid_shared else 'NO'}")
    line(f"  amplitude check |S(pi)|^2/(qback*x^2/4) - 1|, norm={AMPS_NORM}: "
         f"max {amp_dev:.2e}")
    line()
    line("  table-internal identities (max relative deviation):")
    for k, v in ident.items():
        line(f"    {k:14s} {v:.2e}")
    line()
    comp_block(f"vs Mie at labeled m (max relative deviation over {len(tables)} tables):",
               acc, "maxRel")
    line()

    dn = np.array([t["nFit"] - t["mRe"] for t in per_table])
    kr = np.array([t["kFit"] / t["mIm"] for t in per_table if t["mIm"] > 0])
    nf = np.array([t["nFit"] for t in per_table])
    line(f"  effective m from Rayleigh limits (x window {FIT_WINDOW[0]}..{FIT_WINDOW[1]}):")
    line(f"    n_fit - n_label:  min {dn.min():+.5f}  median {np.median(dn):+.5f}  "
         f"max {dn.max():+.5f}")
    line(f"    k_fit / k_label (k_label > 0):  min {kr.min():.4f}  "
         f"median {np.median(kr):.4f}  max {kr.max():.4f}")
    line(f"    fitted n range: {nf.min():.5f} .. {nf.max():.5f}  "
         f"(label range {min(mre_set):.2f} .. {max(mre_set):.2f})")
    mim0 = [t for t in per_table if t["mIm"] == 0.0]
    line("    sample (label -> fitted, mim=0): "
         + ", ".join(f"{t['mRe']:.2f}->{t['nFit']:.5f}"
                     for t in mim0[::max(len(mim0) // 6, 1)]))
    line()
    comp_block("vs Mie at effective m (max relative deviation):", acc_fit, "maxRelFit")
    line()
    line("  error vs size parameter (max over tables):")
    line(f"    {'x bin':>12s} {'Qext lbl':>9s} {'Qback lbl':>10s} "
         f"{'Qext fit':>9s} {'Qback fit':>10s}")
    for bi, (lo, hi) in enumerate(XBINS):
        hi_s = "inf" if math.isinf(hi) else f"{hi:g}"
        line(f"    [{lo:g},{hi_s}){'':>2s} "
             f"{prof['label']['Qext'][bi]:9.2e} {prof['label']['Qback'][bi]:10.2e} "
             f"{prof['fit']['Qext'][bi]:9.2e} {prof['fit']['Qback'][bi]:10.2e}")
    line()

    for title, rows in (("worst rows at labeled m (top %d):" % args.top, worst),
                        ("worst rows at effective m (top %d):" % args.top, worst_fit)):
        rows.sort(key=lambda t: -t[0])
        line(f"  {title}")
        for err, col, tname, xv, g, w in rows[: args.top]:
            line(f"    {err:.2e}  {col:5s} {tname}  x={xv:.6g}  "
                 f"table={g:.10g}  mie={w:.10g}")
        line()

    gate_rel = max(max(acc[c].rel_max, acc[c].zero_max) for c in cols_fit)
    gate_ident = max(ident.values())
    gate_ok = gate_rel <= args.tol and gate_ident <= IDENT_TOL and amp_dev <= AMP_TOL
    gate_rel_fit = max(acc_fit[c].rel_max for c in cols_fit)
    line(f"  gate (labeled m): max rel dev {gate_rel:.2e} <= {args.tol:.1e} "
         f"| identities {gate_ident:.2e} <= {IDENT_TOL:.0e} "
         f"| amplitudes {amp_dev:.2e} <= {AMP_TOL:.0e}")
    line(f"  gate (effective m): max rel dev {gate_rel_fit:.2e} <= {args.tol:.1e}")
    line(f"  RESULT: {'PASS' if gate_ok else 'FAIL'}")

    if args.json:
        payload = {
            "base": str(base),
            "miepython": pkg_version("miepython"),
            "tables": len(tables),
            "grid_shared": bool(grid_shared),
            "identities": ident,
            "amplitude_dev": amp_dev,
            "fit_window": list(FIT_WINDOW),
            "gate": {"tol": args.tol, "max_rel": gate_rel, "pass": bool(gate_ok)},
            "gate_effective_m": {"max_rel": gate_rel_fit,
                                 "pass": bool(gate_rel_fit <= args.tol)},
            "columns": {
                c: {
                    "median": float(np.median([t["maxRel"][c] for t in per_table])),
                    "p99": float(np.percentile([t["maxRel"][c] for t in per_table], 99)),
                    "max": acc[c].rel_max,
                    "zero_max": acc[c].zero_max,
                }
                for c in cols_cmp
            },
            "columns_fit": {
                c: {
                    "median": float(np.median([t["maxRelFit"][c] for t in per_table])),
                    "p99": float(np.percentile([t["maxRelFit"][c] for t in per_table], 99)),
                    "max": acc_fit[c].rel_max,
                }
                for c in cols_fit
            },
            "profile": {stage: {c: [{"x_lo": XBINS[i][0],
                                     "x_hi": None if math.isinf(XBINS[i][1]) else XBINS[i][1],
                                     "max_rel": prof[stage][c][i]}
                                    for i in range(len(XBINS))]
                                for c in prof[stage]}
                        for stage in prof},
            "worst_rows": [
                {"rel": e, "column": c, "table": t, "x": xv, "table_value": g,
                 "mie_value": w}
                for e, c, t, xv, g, w in sorted(worst, key=lambda t: -t[0])[:50]
            ],
            "worst_rows_fit": [
                {"rel": e, "column": c, "table": t, "x": xv, "table_value": g,
                 "mie_value": w}
                for e, c, t, xv, g, w in sorted(worst_fit, key=lambda t: -t[0])[:50]
            ],
            "per_table": per_table,
        }
        args.json.write_text(json.dumps(payload, indent=2))

    return 0 if gate_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
