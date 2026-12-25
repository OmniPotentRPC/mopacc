/* Blanks OpenMOPAC's atom labels.
 *
 * Up to 23.2.6 the C API of OpenMOPAC allocates the labels and never sets
 * them, and MOZYME takes a '+' or '-' that is left in that memory for a charge
 * on the atom. A valid molecule then fails or gets a wrong energy. This file
 * takes the place of OpenMOPAC's setup routine, calls it, and blanks the
 * labels. Delete it, its header and its uses once the oldest supported
 * OpenMOPAC sets the labels in setup_mopac_arrays.F90.
 *
 * It needs the ELF symbol lookup of Linux and gfortran's names and array
 * layout. meson.build defines MOPACC_WRAP_MOPAC_SETUP where they are there.
 * Whatever is missing at run time leaves the labels as they are, and
 * mopacc_labels_blanked() says so. */
#define _GNU_SOURCE
#include "mopacc_labels.h"

static _Thread_local int g_blanked;

int mopacc_labels_blanked(void) {
  int blanked = g_blanked;
  g_blanked = 0;
  return blanked;
}

#ifdef MOPACC_WRAP_MOPAC_SETUP

#include <dlfcn.h>
#include <stddef.h>
#include <string.h>

typedef void (*setup_fn)(int *n, int *mode);

/* gfortran's descriptor of an array with one dimension, since GCC 8. */
struct label_array {
  char *base;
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

enum { GFORTRAN_CHARACTER = 6, LABEL_LENGTH = 27 };

static int blank(void *lib, const char *name, int n) {
  const struct label_array *a = dlsym(lib, name);
  if (a == NULL || a->base == NULL || a->rank != 1 ||
      a->type != GFORTRAN_CHARACTER || a->elem_len != LABEL_LENGTH ||
      a->stride != 1 || a->lower != 1 || a->upper != n) {
    return 0;
  }
  memset(a->base, ' ', (size_t)n * LABEL_LENGTH);
  return 1;
}

void setup_mopac_arrays_(int *n, int *mode);

void setup_mopac_arrays_(int *n, int *mode) {
  /* A process can hold two OpenMOPAC libraries: use the one that calls. */
  Dl_info caller;
  void *lib = NULL;
  void *found = NULL;
  setup_fn setup;
  int natoms = *n;
  int allocates = *mode == 1;

  if (dladdr(__builtin_return_address(0), &caller) != 0) {
    lib = dlopen(caller.dli_fname, RTLD_LAZY | RTLD_NOLOAD);
  }
  if (lib != NULL) {
    found = dlsym(lib, "setup_mopac_arrays_");
  }
  memcpy(&setup, &found, sizeof(setup));
  if (setup == NULL || setup == setup_mopac_arrays_) {
    found = dlsym(RTLD_NEXT, "setup_mopac_arrays_");
    memcpy(&setup, &found, sizeof(setup));
  }
  setup(n, mode);
  if (lib == NULL) {
    return;
  }
  if (allocates && natoms > 0) {
    g_blanked = blank(lib, "__common_arrays_c_MOD_txtatm", natoms) &&
                blank(lib, "__common_arrays_c_MOD_txtatm1", natoms);
  }
  dlclose(lib);
}

#endif
