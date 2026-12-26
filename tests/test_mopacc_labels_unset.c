/* A process that loaded OpenMOPAC before mopacc keeps OpenMOPAC's own setup and
   SCF routines. Both solvers then have to say so. meson.build fills new memory
   with zeros, which are no charges, and then with '-'.
   Usage: test LIBMOPAC LIBMOPACC [fails] */
#include "mopacc.h"

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

typedef MopacCResult (*energy_fn)(int, const double *, const int *,
                                  const void *, size_t);

static const int Z[4] = {6, 1, 1, 1};
static const double POS[12] = {0.0,   0.0,    0.0, 1.08,  0.0,     0.0,
                               -0.54, 0.9353, 0.0, -0.54, -0.9353, 0.0};

static const char LABELS[] = "could not blank OpenMOPAC's atom labels";
static const char STATE[] = "could not guard OpenMOPAC's SCF";

static int check(energy_fn energy, int solver, int ok, const char *note,
                 const char *no_note) {
  MopacCParams p = {
      .charge = 1,
      .model = MOPACC_MODEL_AM1,
      .tolerance = 1.0,
      .max_time = 120,
      .epsilon = 1.0,
      .solver = solver,
  };
  MopacCResult r = energy(4, POS, Z, &p, sizeof(p));
  if (r.ok != ok || strstr(r.message, note) == NULL ||
      strstr(r.message, no_note) != NULL) {
    fprintf(stderr, "solver %d: ok=%d, expected %d: %s\n", solver, r.ok, ok,
            r.message);
    return 1;
  }
  return 0;
}

int main(int argc, char **argv) {
  void *mopacc;
  void *symbol;
  energy_fn energy;
  int ok = argc == 3;

  if (argc < 3 || dlopen(argv[1], RTLD_NOW) == NULL ||
      (mopacc = dlopen(argv[2], RTLD_NOW)) == NULL ||
      (symbol = dlsym(mopacc, "mopacc_energy")) == NULL) {
    fprintf(stderr, "%s\n", argc < 3 ? "missing library paths" : dlerror());
    return 1;
  }
  memcpy(&energy, &symbol, sizeof(energy));
  return check(energy, MOPACC_SOLVER_MOZYME, ok, LABELS, STATE) |
         check(energy, MOPACC_SOLVER_MOPAC, 1, STATE, LABELS);
}
