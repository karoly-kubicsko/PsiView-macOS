<p align="center"><img src="assets/icon/AppIcon-1024.png" width="160" alt="Icon of ΨView"></p>

<h1 align="center">ΨView</h1>

<p align="center">Molecules and orbitals in 3D, for macOS and Linux</p>

ΨView shows the results of quantum-chemical calculations: molecules, orbitals, electron and spin densities, electrostatic potentials, normal modes, optimisations and scans. It is the viewer that belongs to [ΨLab](https://github.com/karoly-kubicsko/PsiLab-macOS) and opens its output files directly; it also reads the files of Gaussian, ORCA, Psi4, Molpro, CFOUR, Turbomole, PySCF and others.

![ΨView on macOS](docs/macos-benzene.png)

| | |
|---|---|
| ![Potential of caffeine, on Linux](docs/linux-caffeine.jpg) | ![Hydrogen atom, on macOS](docs/macos-hydrogen.png) |

## What it does

**Orbitals and densities** are computed from the basis set, not read from a grid: surfaces are smooth at every isovalue, and the isovalue moves with a slider. ΨView says which share of the density a surface encloses, and finds the surface that encloses 50, 80, 90 or 95 %. Alpha, beta and natural orbitals, energy levels to click, electron density, spin density, and the electrostatic potential painted on the density.

**Slices** with contour lines in the molecular plane, any principal plane or the plane through three atoms, for orbitals, densities and potentials.

**Molecules** as balls and sticks, sticks, spheres or lines, with bond orders found from the geometry, labels, partial charges and bond lengths. Click two, three or four atoms for a distance, an angle or a dihedral; measurements can be kept.

**Motion**: normal modes with arrows, chosen from the infrared spectrum; optimisations, scans, reaction paths and trajectories, played or stepped through along their energy profile.

**Pictures** as PNG, PDF and SVG, with or without a background. PDF and SVG files are drawings of areas, lines and letters, sharp at every size. *Ray (slow)* follows the light, as in PyMOL, with soft shadows. See [Pictures](#pictures). Geometries are exported as XYZ, orbitals and densities as cube files, surfaces as coloured OBJ meshes for Blender or MeshLab.

**The hydrogen atom**, and any ion with one electron, with its exact orbitals up to n = 7.

## Files

| Format | Extensions | What is read |
|---|---|---|
| ΨLab results | `.out`, `.json` | everything: orbitals, modes, optimisations, scans, energies |
| Molden | `.molden`, `.molden.input`, `.molf` | geometry, basis set, orbitals, modes, geometries |
| Gaussian formatted checkpoint | `.fchk`, `.fch` | geometry, basis set, orbitals, charges, optimisation, modes |
| Cube | `.cube`, `.cub` | orbitals, densities and potentials on a grid |
| Gaussian and ORCA output | `.log`, `.out` | geometries, energies, modes |
| Gaussian, ORCA and ΨLab input | `.gjf`, `.com`, `.inp` | geometry |
| XYZ | `.xyz` | one geometry or a trajectory |
| PDB, MOL, SDF, MOL2 | `.pdb`, `.mol`, `.sdf`, `.mol2` | geometry and bonds |

Programs write basis functions with different orders, signs and normalisations. ΨView therefore tests whether the orbitals of a file are orthonormal in its basis set, uses that to recognise the conventions, and warns if none fits.

Files that hold orbitals: ΨLab writes them into every output file. Gaussian: `formchk job.chk`. ORCA: `orca_2mkl job -molden`. Psi4: `psi4.molden(wfn, "job.molden")`. PySCF: `pyscf.tools.molden.from_scf(mf, "job.molden")`.

## Install

### macOS 14 or later

The [latest release](../../releases/latest) has the application for Apple silicon and Intel, `PsiView-….app.zip`: unzip it and move ΨView to *Applications*. It is not notarised by Apple, so macOS stops it the first time: open it once, then choose *Open Anyway* in *System Settings ▸ Privacy & Security*.

To build it, with Xcode 26:

```bash
brew install xcodegen
cd macos && xcodegen generate
open PsiView.xcodeproj
```

Liquid Glass appears on macOS 26; macOS 14 and 15 show materials instead.

### Linux

The [latest release](../../releases/latest) has a package for Ubuntu 24.04 and later (x86-64). To install it, in the folder of the file:

```bash
sudo apt install ./psiview_*_amd64.deb
```

For other systems with GTK 4.14 and libadwaita 1.5 there is an archive: unpack it and start `usr/bin/psiview` in it. To build ΨView, on Ubuntu 24.04 or any system with these libraries:

```bash
sudo apt install cmake ninja-build g++ zlib1g-dev libgtk-4-dev libadwaita-1-dev libepoxy-dev
```

```bash
cmake -S . -B build -G Ninja && cmake --build build && sudo cmake --install build
```

It needs OpenGL 3.3; without a graphics card it draws with the processor.

## Use

| | |
|---|---|
| Turn | drag, or the arrow keys |
| Turn about the line of sight | <kbd>⌥</kbd> / <kbd>Alt</kbd> and drag |
| Move | <kbd>⇧</kbd> and drag, or drag with the right button |
| Zoom | scroll, pinch, <kbd>+</kbd> and <kbd>−</kbd> |
| Along x, y, z | <kbd>X</kbd>, <kbd>Y</kbd>, <kbd>Z</kbd> |
| Reset the view | <kbd>⌘0</kbd> / <kbd>Ctrl</kbd>+<kbd>0</kbd>, or a double click beside the molecule |
| Measure | click two, three or four atoms; <kbd>K</kbd> keeps, <kbd>Esc</kbd> clears |
| Previous, next orbital, mode or geometry | <kbd>,</kbd> and <kbd>.</kbd> |
| Play, pause | <kbd>Space</kbd> |
| Molecule, orbitals, motion | <kbd>⌘1</kbd> … <kbd>⌘3</kbd> / <kbd>Ctrl</kbd>+<kbd>1</kbd> … <kbd>3</kbd> |
| Save, copy a picture | <kbd>⌘S</kbd>, <kbd>⇧⌘C</kbd> / <kbd>Ctrl</kbd>+<kbd>S</kbd>, <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>C</kbd> |
| Sidebar, inspector | <kbd>⌃⌘S</kbd>, <kbd>⌥⌘I</kbd> / <kbd>F9</kbd>, <kbd>Shift</kbd>+<kbd>F9</kbd> |

### Pictures

*File ▸ Save Picture…* (<kbd>⌘S</kbd>) or the camera in the toolbar:

| Format | Rendering | |
|---|---|---|
| PNG | Draw (fast) | by the graphics card, as on the screen |
| PNG | Ray (slow) | follows the light: soft shadows, every translucent layer |
| PDF, SVG | Vector | areas, lines and letters, sharp at every size; without soft shadows |
| PDF, SVG | Ray (slow) | the ray-traced picture, with the labels as letters above it |

*Transparent background* works with all of them. For a paper in LaTeX take PDF: the font is embedded, and `\includegraphics` takes the file as it is. In an SVG every atom and bond is a group with a name (`atom-C1`, `bond-C1-C2`), to be found in Inkscape or Illustrator. Some programs, PowerPoint among them, may not know the masks that make surfaces translucent in an SVG without a background: take PNG there, or an SVG with a background.

On Linux pictures can also be drawn without a window, for scripts:

```bash
psiview water.out --show LUMO --view y --size 2400x1800 --transparent --ray --picture lumo.png
psiview water.out --show LUMO --view y --width 8.4 --transparent --picture lumo.pdf
```

`psiview --help` lists the options.

## Accuracy

The core is compared with [PySCF](https://pyscf.org) for closed and open shells, spherical functions up to f and Cartesian ones up to d: the values of orbitals agree within 10⁻⁷, those of densities within 10⁻¹⁴ and exact electrostatic potentials within 2·10⁻⁹ atomic units. For drawing, the potential on a surface is interpolated between exact values: the error is typically below 10⁻⁴ E<sub>h</sub>/e and checked on a sample every time. The tests also check the orthonormality of the orbitals of every example, closed surfaces and their volumes, the exact orbitals of the hydrogen atom, about 1800 damaged files, and, pixel by pixel, what both renderers draw.

## How it is built

```
core/       C++17 and zlib: files, chemistry, basis functions, potentials, surfaces, slices, camera, picking, pictures;
            the C interface for Swift is core/include/psiview_c.h
macos/      SwiftUI and Metal (macos/project.yml for XcodeGen)
linux/      GTK 4, libadwaita and OpenGL 3.3
examples/   ten calculations made with ΨLab, and their input files
assets/     the icon and the program that draws it
```

Both applications draw the same lists of spheres, bars and meshes with the same shaders: they are written in GLSL (`linux/src/shaders.h`) and translated to Metal by `macos/tools/translate_shaders.py`. Atoms and bonds are ray-traced in the shaders and exact at any size; ambient occlusion follows McGuire, Mara and Luebke (2012); translucent surfaces are sorted by depth peeling; a picture at rest is averaged from a series, which smooths its edges and shadows. Potentials are evaluated analytically after McMurchie and Davidson (1978).

A drawing for PDF or SVG is made from lines of sight: where neighbouring ones meet different things the edge between them is found by bisection, colours are cut into bands of 2/255 or so, and their outlines are fitted with Bézier curves (Schneider, 1990). The tests paint such drawings and compare them with the ray-traced picture.

```bash
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
```

runs the tests of the core and of the OpenGL renderer; the tests of the macOS application run in Xcode (<kbd>⌘U</kbd>).

The workflow [CI](../../actions/workflows/ci.yml) builds and tests everything for every pull request and for `main`; the applications are artifacts of each run. On `main` it also publishes the release of a version that has none yet: a new version is published by merging a change that raises it (`CMakeLists.txt`, `macos/project.yml` and the metainfo file in `linux/data`) and describes it in [CHANGELOG.md](CHANGELOG.md).

## Third-party software

[JSON for Modern C++](https://github.com/nlohmann/json) by Niels Lohmann is part of the source (MIT licence, `third_party/nlohmann/LICENSE.MIT`), and a part of the font [Inter](https://github.com/rsms/inter) (SIL Open Font License, `third_party/inter/LICENSE.txt`) for the labels in pictures. The Linux application uses GTK, libadwaita, Pango, cairo and libepoxy of the system.
