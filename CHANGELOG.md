# Changelog

All notable user-facing changes to this project are documented in this file.
This project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

<!-- towncrier release notes start -->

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
