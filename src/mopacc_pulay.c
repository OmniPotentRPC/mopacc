/* Keeps Pulay's converger of OpenMOPAC from filling the wrong orbitals.
 *
 * Up to 23.2.6 iter.F90 of OpenMOPAC sets its level shift to zero when the SCF
 * has converged. When one more step follows, pulay.F90 mixes the new Fock
 * matrix with older ones that still hold the shift. Its weights cannot see the
 * difference, because a shift does not change the commutator [F,P]. The mixed
 * shift can take empty levels below filled ones, and the SCF then ends in
 * another state with ok = 1. This file takes the place of pulay, calls it, and
 * starts it again without the older matrices when it moved the levels that way.
 * Delete it and its uses once the oldest supported OpenMOPAC starts pulay again
 * itself when the shift changes.
 *
 * It needs the ELF symbol lookup of Linux and gfortran's names. meson.build
 * defines MOPACC_WRAP_MOPAC_PULAY where they are there. */
#ifdef MOPACC_WRAP_MOPAC_PULAY

#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef void (*pulay_fn)(double *f, double *p, int *n, double *fppf,
                         double *fock, double *emat, int *lfock, int *nfock,
                         int *msize, int *start, double *pl);

/* A shift moves the levels by eV while [F,P] is almost zero. In 165,000 steps
 * of 12 systems, real steps that moved them by more than 0.1 eV did so by at
 * most 3.3 times the norm of [F,P], and the wrong ones by 2e8 times. */
static const double SHIFT_EV = 0.5;
static const double SHIFT_PER_ERROR = 30.0;

/* The part of after - before that a level shift explains: s * (P - 1). */
static double level_shift(const double *before, const double *after,
                          const double *p, int n) {
  double dq = 0.0;
  double qq = 0.0;
  int i;
  int j;
  int k = 0;
  for (i = 0; i < n; ++i) {
    for (j = 0; j <= i; ++j, ++k) {
      double weight = i == j ? 1.0 : 2.0;
      double q = i == j ? p[k] - 1.0 : p[k];
      dq += weight * (after[k] - before[k]) * q;
      qq += weight * q * q;
    }
  }
  return qq > 0.0 ? dq / qq : 0.0;
}

void pulay_(double *f, double *p, int *n, double *fppf, double *fock,
            double *emat, int *lfock, int *nfock, int *msize, int *start,
            double *pl);

void pulay_(double *f, double *p, int *n, double *fppf, double *fock,
            double *emat, int *lfock, int *nfock, int *msize, int *start,
            double *pl) {
  /* A process can hold two OpenMOPAC libraries: use the one that calls. */
  Dl_info caller;
  void *lib = NULL;
  void *found = NULL;
  pulay_fn pulay;
  size_t size = (size_t)*n * ((size_t)*n + 1) / 2;
  double *before = NULL;

  if (dladdr(__builtin_return_address(0), &caller) != 0) {
    lib = dlopen(caller.dli_fname, RTLD_LAZY | RTLD_NOLOAD);
  }
  if (lib != NULL) {
    found = dlsym(lib, "pulay_");
    dlclose(lib);
  }
  memcpy(&pulay, &found, sizeof(pulay));
  if (pulay == NULL || pulay == pulay_) {
    found = dlsym(RTLD_NEXT, "pulay_");
    memcpy(&pulay, &found, sizeof(pulay));
  }

  if (!*start) {
    before = malloc(size * sizeof(*before));
  }
  if (before != NULL) {
    memcpy(before, f, size * sizeof(*before));
  }
  pulay(f, p, n, fppf, fock, emat, lfock, nfock, msize, start, pl);
  if (before != NULL) {
    double shift = fabs(level_shift(before, f, p, *n));
    if (shift > SHIFT_EV && shift > SHIFT_PER_ERROR * sqrt(*pl * (double)size)) {
      memcpy(f, before, size * sizeof(*before));
      *start = 1;
      pulay(f, p, n, fppf, fock, emat, lfock, nfock, msize, start, pl);
    }
    free(before);
  }
}

#else
typedef int mopacc_pulay_is_not_replaced;
#endif
