/* MOZYME reads the atom labels of OpenMOPAC, which its C API never sets.
   meson.build fills new memory with '-' or '+' first, so labels that mopacc did
   not blank give every atom a charge. */
#include "mopacc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

struct molecule {
  const char *name;
  int n;
  int charge;
  int model;
  int z[6];
  double pos[18];
  double energy_h; /* MOZYME with blank labels */
};

static const struct molecule MOLECULES[] = {
    {"CH3+ AM1", 4, 1, MOPACC_MODEL_AM1, {6, 1, 1, 1},
     {0.0, 0.0, 0.0, 1.08, 0.0, 0.0, -0.54, 0.9353, 0.0, -0.54, -0.9353, 0.0},
     0.40376896},
    {"NaCl PM7", 2, 0, MOPACC_MODEL_PM7, {11, 17},
     {0.0, 0.0, 0.0, 0.0, 0.0, 2.36},
     -0.05685276},
    {"HCN AM1", 3, 0, MOPACC_MODEL_AM1, {1, 6, 7},
     {0.0, 0.0, -1.066, 0.0, 0.0, 0.0, 0.0, 0.0, 1.156},
     0.04944158},
};

int main(void) {
  int failures = 0;
  size_t i;
  int repeat;

  if (!mopacc_available()) {
    return 0;
  }
  for (i = 0; i < sizeof(MOLECULES) / sizeof(MOLECULES[0]); ++i) {
    const struct molecule *m = &MOLECULES[i];
    MopacCParams p = {
        .charge = m->charge,
        .model = m->model,
        .tolerance = 1.0,
        .max_time = 120,
        .epsilon = 1.0,
        .solver = MOPACC_SOLVER_MOZYME,
    };
    for (repeat = 0; repeat < 3; ++repeat) {
      MopacCResult r = mopacc_energy(m->n, m->pos, m->z, &p, sizeof(p));
      if (r.ok != 1 || strcmp(r.message, "ok") != 0 ||
          !(fabs(r.energy_h - m->energy_h) < 1.0e-6)) {
        fprintf(stderr, "%s: ok=%d energy_h=%.8f, expected %.8f: %s\n", m->name,
                r.ok, r.energy_h, m->energy_h, r.message);
        ++failures;
      }
    }
  }
  return failures != 0;
}
