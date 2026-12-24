# Changes

## 2.0

- **Pictures as PDF and SVG**, as real drawings of areas, lines and letters: sharp at every size, atoms and bonds as named groups, the font embedded, ready for LaTeX and for Inkscape or Illustrator.
- **Ray (slow)**, as in PyMOL: pictures made by following the light, with soft shadows and every translucent layer; also inside a PDF or SVG.
- **Transparent background** for every format and both ways of rendering.
- **Copy** a picture with these options instead of saving it. What takes a while is made in the background, with its progress and a button to stop it.
- PNG files say that they have 300 dots per inch.
- On Linux the same in the dialog and from the command line: `--picture out.pdf`, `out.svg`, `--ray`, `--width`.

## 1.0

The first version of ΨView, the viewer for molecules and orbitals that belongs to [ΨLab](https://github.com/karoly-kubicsko/PsiLab-macOS).

- **Orbitals, densities and potentials** computed from the basis set, with the isovalue on a slider: alpha, beta and natural orbitals, energy levels, electron and spin density, the electrostatic potential on the density. ΨView says which share of the density a surface encloses, and finds the surface for a share.
- **Slices** with contour lines in a principal plane or through three atoms.
- **Motion:** normal modes with the infrared spectrum, optimisations, scans, reaction paths and trajectories along their energies.
- **Molecules** with bond orders, labels, partial charges and bond lengths; distances, angles and dihedral angles by clicking on atoms.
- **Pictures** of any size, also with a transparent background; export as XYZ, cube and OBJ. On Linux also from the command line, without a window.
- **The hydrogen atom** and ions with one electron, with their exact orbitals up to n = 7.
- **Files** of ΨLab, Molden, Gaussian and ORCA, and cube, XYZ, PDB, MOL, SDF and MOL2.
