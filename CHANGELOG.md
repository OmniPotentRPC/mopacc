# Changelog

All notable user-facing changes to this project are documented in this file.
This project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

<!-- towncrier release notes start -->

## [0.2.3](https://github.com/OmniPotentRPC/mopacc/tree/v0.2.3) - 2026-12-26

**The fixes for wrong electronic states and for MOZYME labels work only in a native Linux build of a shared mopacc against a shared OpenMOPAC built by gfortran, and when the process loads mopacc before OpenMOPAC.** In every other case, so always on macOS and Windows, with a static mopacc or OpenMOPAC, and in a cross build, both errors can still occur. `message` then says so in each result that they can affect.

### Changed

- A conventional result that mopacc could not guard against a higher state says so. On macOS and Windows, with a static mopacc or OpenMOPAC, in a cross build, or when the process loaded OpenMOPAC before mopacc, `message` is no longer the bare `ok` for `ok = 1`: a note follows that the result can belong to a higher state than the ground state. `meson setup` warns in every case but the last. A caller that compares the whole `message` with `ok` has to read the `ok` field instead.

### Fixed

- A `tolerance` below 5e-7 no longer costs 2000 SCF iterations. OpenMOPAC, up to 23.2.6, writes the value with six decimals and then reads 0, a limit that no SCF meets. A positive `tolerance` below 1e-6 now counts as 1e-6.
- A charge and spin that the electrons cannot hold are refused with the reason. OpenMOPAC could report success for them: H2 with `spin = 2` returned the triplet energy, an open shell with the MOZYME solver returned the energy of a closed one (CH3 that of its cation), and a hydrogen atom with `charge = -3` returned the energy of the anion. An oxygen atom with `spin = 2` failed or returned a meaningless energy, depending on the calls before it. Atomic numbers 0 and 108 to 118 are out of range, because OpenMOPAC has no data for them and 118 could end the process.
- MOZYME no longer fails now and then for a valid molecule. The C API of OpenMOPAC, up to 23.2.6, never sets its atom labels, and MOZYME takes a `+` or `-` in that memory for a charge on the atom. In runs of 8,000 calls on nine small molecules, 12 to 112 failed with "ERROR DETECTED IN SUBROUTINE CHECK", and energies that were returned as ok moved by up to 2.7e-5 hartree. The error can be larger: with a `+` in one label, NaCl with PM7 returned 11.56 hartree in place of -0.057. mopacc now blanks the labels in a native Linux build of a shared mopacc against a shared OpenMOPAC built by gfortran. Elsewhere, or when the process loaded OpenMOPAC before mopacc, the message of a MOZYME result says that it could not.
- The conventional SCF no longer ends in a higher electronic state with `ok = 1` when OpenMOPAC, up to 23.2.6, changes its level shift. Pulay's converger then mixed Fock matrices with different shifts, in the middle of the SCF at any `tolerance` or in one more step at its end. With AM1, 589 of 40,000 energies of HCOH near its minimum were 4.3 to 5.1 eV too high, 33 of 223,928 energies of CH3O+ at `tolerance = 1e-5` were 4.5 eV too high, and a periodic chain of (CH)2 cells was 9.6 eV too high in 8 of 300 calls at `tolerance = 1e-6`. mopacc now starts the converger again when the shift changes, in a native Linux build of a shared mopacc against a shared OpenMOPAC built by gfortran, unless the process loaded OpenMOPAC before mopacc.

## [0.2.2](https://github.com/OmniPotentRPC/mopacc/tree/v0.2.2) - 2026-12-23

### Fixed

- Rejected parameter and cell blobs no longer replace a stored value, and a blob that ends inside a field is rejected. Failed jobs drop cached charges. A session drops its OpenMOPAC restart state when the atom count changes or the stored method or cell changes.
- `mopacc_version()` returns `mopacc/X.Y.Z` from a build with OpenMOPAC and `mopacc-stub/X.Y.Z` from a build without it. Both returned the bare version. The header, README and integration guide state what each function returns without OpenMOPAC, and the `stub_abi` test calls all of them.

## [0.2.1](https://github.com/OmniPotentRPC/mopacc/tree/v0.2.1) - 2026-12-08

### Added

- `CITATION.cff`, `codemeta.json` and `.zenodo.json` describe the package and credit the OpenMOPAC paper in the Journal of Open Source Software.

### Changed

- The documentation is written in Org mode and built with Sphinx.

### Fixed

- A relative `mopac_root` is resolved against the source root, also when it contains `..`.

## [0.2.0](https://github.com/OmniPotentRPC/mopacc/tree/v0.2.0) - 2026-11-25

First tagged version, with C ABI 2.

### Added

- Energies, gradients, forces, geometry relaxation and vibrations from OpenMOPAC, for single calls and for sessions that keep the density.
- Every OpenMOPAC model (PM7, PM6-D3H4, PM6-ORG, PM6, AM1, RM1), conventional or MOZYME, with COSMO and periodic cells.
- `mopacc_result_size()` and `mopacc_params_size()`, so that a caller can compare the struct layouts of the library with its own before the first computation.
- `mopacc.pc` and an installed header.
