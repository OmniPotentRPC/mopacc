/* The SCF of OpenMOPAC, up to 23.2.6, can end in another state when it switches
   its level shift off and then needs one more step. The last bits of the
   coordinates decide that, so this counts wrong energies over geometries that
   lie within 0.001 angstrom. Without the guard in src/mopacc_pulay.c, about 50
   of the 1000 energies of CH3O+ and 8 of the 300 of the chain are too high, by
   105 and 221 kcal/mol. */
#include "mopacc.h"

#include <math.h>
#include <stdio.h>

struct system {
  const char *name;
  int n;
  int charge;
  int nlattice;
  int steps;
  double step;
  double tolerance;
  int z[5];
  double pos[15];
  double lattice[9];
  double energy_h;
};

static const struct system SYSTEMS[] = {
    {"CH3O+", 5, 1, 0, 1000, 1.0e-6, 1.0e-5, {6, 8, 1, 1, 1},
     {0.0558, 0.0, 0.0067, 0.0215, 0.0002, 1.2355, -0.8725, 0.0, -0.6196,
      1.0703, 0.5404, -0.5430, 1.0728, -0.5407, -0.5429},
     {0.0},
     0.3659},
    {"polyene chain", 4, 0, 1, 300, 1.0e-7, 1.0e-6, {6, 6, 1, 1},
     {0.0, 0.0, 0.0, 1.23, 0.65, 0.0, 0.0, -1.08, 0.01, 1.23, 1.73, 0.0},
     {2.47, 0.0, 0.0},
     -0.0284},
};

int main(void) {
#ifdef PULAY_IS_GUARDED
  int failures = 0;
  size_t i;
  for (i = 0; i < sizeof(SYSTEMS) / sizeof(SYSTEMS[0]); ++i) {
    const struct system *s = &SYSTEMS[i];
    MopacCParams p = {
        .charge = s->charge,
        .model = MOPACC_MODEL_AM1,
        .tolerance = s->tolerance,
        .max_time = 120,
        .epsilon = 1.0,
    };
    double pos[15];
    int wrong = 0;
    int k;
    if (mopacc_set_cell(s->nlattice > 0 ? s->lattice : NULL, s->nlattice, 0,
                        0.0) != 0) {
      fprintf(stderr, "%s: %s\n", s->name, mopacc_last_error());
      return 1;
    }
    for (k = 0; k < 3 * s->n; ++k) {
      pos[k] = s->pos[k];
    }
    for (k = 0; k < s->steps; ++k) {
      MopacCResult r;
      pos[0] = s->pos[0] + k * s->step;
      r = mopacc_energy(s->n, pos, s->z, &p, sizeof(p));
      if (r.ok != 1 || !(fabs(r.energy_h - s->energy_h) < 1.0e-3)) {
        if (wrong++ == 0) {
          fprintf(stderr, "%s, step %d: ok=%d energy_h=%.8f, expected %.4f\n",
                  s->name, k, r.ok, r.energy_h, s->energy_h);
        }
      }
    }
    printf("%s: %d of %d wrong\n", s->name, wrong, s->steps);
    failures += wrong != 0;
  }
  return failures != 0;
#else
  puts("no guard in this build");
  return SYSTEMS[0].n != 5;
#endif
}
