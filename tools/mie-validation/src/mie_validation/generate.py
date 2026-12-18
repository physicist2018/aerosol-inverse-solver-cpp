# SPDX-License-Identifier: GPL-3.0-or-later
"""Regenerate a sphere Mie base with miepython (mkbase format).

Takes the m-grid labels and the shared x grid from a reference base
(default: bases/base_sph_25/average) and writes an equivalent base whose
content is exact miepython Mie theory at the *labeled* m values, so that
directory labels and table content agree.  Columns and formatting match
the original mkbase layout:

    x Cext Cabs Cback Qext Qabs Qback S11 S22 n

with the conventions (x is the size parameter for lambda = 6.28 um,
k = 2*pi/lambda = 1 um^-1):

    C* = Q* * pi * x^2 [um^2]
    S11 = S22 = Cback/(4 pi) = qback * x^2 / 4
    n = 1
    Qabs = 0 exactly for mIm = 0

Usage: uv run python -m mie_validation.generate [--src DIR] [--out DIR] [--force]
"""

from __future__ import annotations

import argparse
from pathlib import Path

import miepython
import numpy as np

from .validate import HEADER, find_repo_root, parse_dirname


def main(argv=None):
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--src", type=Path, default=None,
                    help="reference base for labels and the x grid "
                         "(default: <repo>/bases/base_sph_25/average)")
    ap.add_argument("--out", type=Path, default=None,
                    help="output base directory (mre_*_mim_* parent, "
                         "layout mirrors base_sph_25/average) "
                         "(default: <repo>/bases/base_sph_25_corr/average)")
    ap.add_argument("--force", action="store_true",
                    help="overwrite existing tables in --out")
    args = ap.parse_args(argv)

    root = find_repo_root(Path(__file__).resolve())
    src = args.src if args.src is not None else root / "bases" / "base_sph_25" / "average"
    out = args.out if args.out is not None else root / "bases" / "base_sph_25_corr" / "average"
    if not src.is_dir():
        raise SystemExit(f"reference base not found: {src}")
    if out.exists() and any(out.glob("mre_*")) and not args.force:
        raise SystemExit(f"{out} already contains tables; use --force to overwrite")

    dirs = sorted(src.glob("mre_*_mim_*"), key=lambda p: parse_dirname(p.name))
    if not dirs:
        raise SystemExit(f"no mre_*_mim_* tables under {src}")

    x = np.loadtxt(dirs[0] / "data.txt", usecols=0)
    if x.ndim != 1 or np.any(np.diff(x) <= 0):
        raise SystemExit(f"{dirs[0]}: bad x grid")

    n_tables = 0
    for tdir in dirs:
        mre, mim = parse_dirname(tdir.name)
        if not np.array_equal(np.loadtxt(tdir / "data.txt", usecols=0), x):
            raise SystemExit(f"{tdir}: x grid differs from {dirs[0]}")

        qext, qsca, qback, _ = miepython.efficiencies_mx(complex(mre, -mim), x)
        qabs = qext - qsca
        qabs[np.abs(qabs) < 1e-12 * np.abs(qext)] = 0.0
        pix2 = np.pi * x * x
        cols = np.column_stack([qext * pix2, qabs * pix2, qback * pix2,
                                qext, qabs, qback,
                                qback * x * x / 4.0, qback * x * x / 4.0])

        outdir = out / tdir.name
        outdir.mkdir(parents=True, exist_ok=True)
        with (outdir / "data.txt").open("w") as f:
            f.write("# " + " ".join(HEADER) + "\n")
            for i in range(x.size):
                row = "%.10g" % x[i]
                row += "".join(" %.11e" % v for v in cols[i])
                f.write(row + " 1\n")
        n_tables += 1

    print(f"wrote {n_tables} tables ({x.size} rows each) to {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
