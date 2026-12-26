/* Keeps Pulay's converger of OpenMOPAC from filling the wrong orbitals.
 *
 * iter.F90 of OpenMOPAC, up to 23.2.6, adds a level shift to the Fock matrix and
 * changes it during the SCF: from -8 eV to 0, for example. pulay.F90 then mixes
 * matrices with different shifts. Its weights cannot see that, because a shift
 * does not change the commutator [F,P]. The mixed shift can take empty levels
 * below filled ones, and the SCF then ends in another state with ok = 1.
 *
 * This file takes the place of fock2 and pulay and calls them. In fock2 it reads
 * the shift, and it makes pulay start again when the shift is not the one of its
 * last call. Delete it and its uses once the oldest supported OpenMOPAC does the
 * same in iter.F90.
 *
 * It needs the ELF symbol lookup of Linux and gfortran's names and array layout.
 * meson.build defines MOPACC_WRAP_MOPAC_PULAY where they are there. Whatever is
 * missing leaves the SCF as it is, and mopacc_pulay_guarded() says so. */
#define _GNU_SOURCE
#include "mopacc_pulay.h"

#ifdef MOPACC_WRAP_MOPAC_PULAY

#include <dlfcn.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

typedef void (*fock2_fn)(double *f, double *ptot, double *p, double *w,
                         double *wj, double *wk, int *numat, int *nfirst,
                         int *nlast, int *mode);
typedef void (*pulay_fn)(double *f, double *p, int *n, double *fppf,
                         double *fock, double *emat, int *lfock, int *nfock,
                         int *msize, int *start, double *pl);

/* gfortran's descriptor of an array with one dimension, since GCC 8. */
struct real_array {
  double *base;
  size_t offset;
  size_t elem_len;
  int version;
  signed char rank;
  signed char type;
  signed short attribute;
  ptrdiff_t span;
  ptrdiff_t stride;
  ptrdiff_t lower;
  ptrdiff_t upper;
};

enum { GFORTRAN_REAL = 3, WHOLE_SYSTEM = 2 };

/* The alpha and the beta density, or the one of a closed shell. */
static _Thread_local struct {
  const double *p;
  double shift; /* in the newest Fock matrix */
  double mixed; /* in the matrices that pulay holds */
} g_spin[2];

static _Thread_local int g_shifts_read;
static _Thread_local int g_shifts_missed;

int mopacc_pulay_guarded(void) {
  int guarded = g_shifts_read > 0 && g_shifts_missed == 0;
  g_shifts_read = 0;
  g_shifts_missed = 0;
  return guarded;
}

/* A process can hold two OpenMOPAC libraries: use the one that calls. */
static void *routine_of(void *caller, const char *name, void *own) {
  Dl_info info;
  void *lib = NULL;
  void *found = NULL;
  if (dladdr(caller, &info) != 0) {
    lib = dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD);
  }
  if (lib != NULL) {
    found = dlsym(lib, name);
    dlclose(lib);
  }
  return found == NULL || found == own ? dlsym(RTLD_NEXT, name) : found;
}

/* Before fock2 adds the electrons, f is h + shift * (p - 1). */
static int read_shift(void *caller, const double *f, const double *p,
                       int numat, const int *nlast) {
  const struct real_array *h =
      routine_of(caller, "__common_arrays_c_MOD_h", NULL);
  double dq = 0.0;
  double qq = 0.0;
  ptrdiff_t k = 0;
  ptrdiff_t orbitals = 0;
  ptrdiff_t i;
  ptrdiff_t j;
  int spin = g_spin[0].p == p ? 0 : 1;
  for (i = 0; i < numat; ++i) {
    orbitals = nlast[i] > orbitals ? nlast[i] : orbitals;
  }
  if (h == NULL || h->base == NULL || h->rank != 1 ||
      h->type != GFORTRAN_REAL || h->elem_len != sizeof(double) ||
      h->stride != 1 || h->lower != 1 ||
      h->upper < orbitals * (orbitals + 1) / 2) {
    return 0;
  }
  /* The arrays can be longer than the triangle of the orbitals. */
  for (i = 0; i < orbitals; ++i) {
    for (j = 0; j <= i; ++j, ++k) {
      double q = i == j ? p[k] - 1.0 : p[k];
      dq += (f[k] - h->base[k]) * q;
      qq += q * q;
    }
  }
  if (g_spin[spin].p != p) {
    g_spin[0] = g_spin[1];
    spin = 1;
    g_spin[1].p = p;
    g_spin[1].mixed = 0.0;
  }
  g_spin[spin].shift = qq > 0.0 ? dq / qq : 0.0;
  return 1;
}

void fock2_(double *f, double *ptot, double *p, double *w, double *wj,
            double *wk, int *numat, int *nfirst, int *nlast, int *mode);

void fock2_(double *f, double *ptot, double *p, double *w, double *wj,
            double *wk, int *numat, int *nfirst, int *nlast, int *mode) {
  /* The derivatives call this for every pair of atoms: look it up once. */
  static _Thread_local void *known_caller;
  static _Thread_local fock2_fn fock2;
  void *caller = __builtin_return_address(0);
  if (*mode == WHOLE_SYSTEM && *numat > 0) {
    if (read_shift(caller, f, p, *numat, nlast)) {
      g_shifts_read = 1;
    } else {
      g_shifts_missed = 1;
    }
  }
  if (caller != known_caller) {
    void *found = routine_of(caller, "fock2_", (void *)(size_t)fock2_);
    memcpy(&fock2, &found, sizeof(fock2));
    known_caller = caller;
  }
  fock2(f, ptot, p, w, wj, wk, numat, nfirst, nlast, mode);
}

void pulay_(double *f, double *p, int *n, double *fppf, double *fock,
            double *emat, int *lfock, int *nfock, int *msize, int *start,
            double *pl);

void pulay_(double *f, double *p, int *n, double *fppf, double *fock,
            double *emat, int *lfock, int *nfock, int *msize, int *start,
            double *pl) {
  void *found = routine_of(__builtin_return_address(0), "pulay_",
                           (void *)(size_t)pulay_);
  pulay_fn pulay;
  int spin;
  memcpy(&pulay, &found, sizeof(pulay));
  for (spin = 0; spin < 2; ++spin) {
    if (g_spin[spin].p == p) {
      if (fabs(g_spin[spin].shift - g_spin[spin].mixed) > 1.0e-6) {
        *start = 1;
      }
      g_spin[spin].mixed = g_spin[spin].shift;
    }
  }
  pulay(f, p, n, fppf, fock, emat, lfock, nfock, msize, start, pl);
}

#else
int mopacc_pulay_guarded(void) { return 0; }
#endif
