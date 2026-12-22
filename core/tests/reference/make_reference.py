#!/usr/bin/env python3
"""Reference values for the tests of ΨView's core, computed with PySCF (https://pyscf.org).

For a few small molecules PySCF writes a Molden file and evaluates, at fixed points, the orbitals, the electron density,
the spin density and the electrostatic potential itself. The tests read the Molden file and must find the same numbers.
Also: a cube file of an orbital and one of the density.

Usage:   python3 core/tests/reference/make_reference.py      (needs pyscf; writes into core/tests/data)
"""
import json
import pathlib

import numpy as np
import pyscf
from pyscf import dft, gto, scf
from pyscf.tools import cubegen, molden

DATA = pathlib.Path(__file__).resolve().parents[1] / "data"

MOLECULES = {
    # spherical d functions
    "water-ccpvdz": dict(atom="O 0 0 0.1173; H 0 0.7572 -0.4692; H 0 -0.7572 -0.4692", basis="cc-pvdz"),
    # spherical f functions, no symmetry
    "hof-ccpvtz": dict(atom="O 0.1 0.0 0.05; H 0.2 0.93 -0.12; F 1.41 -0.22 0.31", basis="cc-pvtz"),
    # Cartesian d functions
    "ammonia-631gs-cart": dict(atom="N 0 0 0.1; H 0 0.94 -0.27; H 0.81 -0.47 -0.27; H -0.81 -0.47 -0.27", basis="6-31g*", cart=True),
    # an open shell: alpha and beta orbitals
    "no2-uhf-631g": dict(atom="N 0 0 0.32; O 0 1.10 -0.14; O 0 -1.10 -0.14", basis="6-31g", spin=1),
}


def main():
    rng = np.random.default_rng(20261222)
    out = {"pyscf": pyscf.__version__, "molecules": []}
    for name, spec in MOLECULES.items():
        mol = gto.M(unit="Angstrom", verbose=0, **spec)
        mf = (scf.UHF if mol.spin else scf.RHF)(mol).run(conv_tol=1e-11)
        molden.from_scf(mf, str(DATA / f"{name}.molden"))
        # points around the nuclei (bohr), none on top of one
        xyz = mol.atom_coords()
        points = np.concatenate([xyz[rng.integers(len(xyz), size=30)] + rng.normal(size=(30, 3)) * 1.3, rng.uniform(-5, 5, size=(10, 3))])
        ao = dft.numint.eval_ao(mol, points)
        dm = mf.make_rdm1()
        total = dm[0] + dm[1] if mol.spin else dm
        c = mf.mo_coeff if mol.spin else [mf.mo_coeff]
        occ = mf.mo_occ if mol.spin else [mf.mo_occ]
        keep = [int(np.count_nonzero(o)) + 3 for o in occ]
        entry = {
            "name": name, "energy": float(mf.e_tot), "functions": int(mol.nao), "points": points.tolist(),
            "orbitals": [(ao @ c[s][:, :keep[s]]).T.tolist() for s in range(len(c))],
            "density": np.einsum("pi,ij,pj->p", ao, total, ao).tolist(),
        }
        if mol.spin:
            entry["spin"] = np.einsum("pi,ij,pj->p", ao, dm[0] - dm[1], ao).tolist()
        potential = []
        for p in points:
            with mol.with_rinv_origin(p):
                electrons = np.einsum("ij,ji->", mol.intor("int1e_rinv"), total)
            nuclei = sum(z / np.linalg.norm(p - r) for z, r in zip(mol.atom_charges(), xyz))
            potential.append(float(nuclei - electrons))
        entry["potential"] = potential
        out["molecules"].append(entry)
        print(name, mf.e_tot, mol.nao)
        if name == "water-ccpvdz":
            cubegen.orbital(mol, str(DATA / "water-homo.cube"), mf.mo_coeff[:, 4], nx=22, ny=24, nz=20, margin=3.0)
            cubegen.density(mol, str(DATA / "water-density.cube"), dm, nx=18, ny=20, nz=16, margin=2.5)
    (DATA / "pyscf_reference.json").write_text(json.dumps(out, indent=None, separators=(",", ":")) + "\n")


if __name__ == "__main__":
    main()
