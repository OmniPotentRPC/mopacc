/* The SCF of OpenMOPAC, up to 23.2.6, can end in another state when it changes
   its level shift while Pulay's converger runs. For HCOH that happens in the
   middle of the SCF at every tolerance, and all steps are 106 kcal/mol too high
   without the guard in src/mopacc_pulay.c. For the other two it happens at the
   end and the last bits of the coordinates decide it, so this counts wrong
   energies over many small steps: about 50 of 1000 for CH3O+ and 8 of 300 for the
   chain, by 105 and 221 kcal/mol. A build without the guard has to say so. */
#include "mopacc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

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
    {"HCOH", 4, 0, 0, 20, 1.0e-6, 1.0, {6, 8, 1, 1},
     {-0.023, 0.007, 0.032, 1.315, 0.071, 0.058, -0.390, 1.040, -0.008, 1.655,
      -0.911, 0.001},
     {0.0},
     0.0311},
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
      if (r.ok != 1 || strcmp(r.message, "ok") != 0 ||
          !(fabs(r.energy_h - s->energy_h) < 1.0e-3)) {
        if (wrong++ == 0) {
          fprintf(stderr, "%s, step %d: ok=%d energy_h=%.8f, expected %.4f: %s\n",
                  s->name, k, r.ok, r.energy_h, s->energy_h, r.message);
        }
      }
    }
    printf("%s: %d of %d wrong\n", s->name, wrong, s->steps);
    failures += wrong != 0;
  }
  return failures != 0;
#else
  const struct system *s = &SYSTEMS[0];
  MopacCResult r = mopacc_energy(s->n, s->pos, s->z, NULL, 0);
  printf("no guard in this build: %s\n", r.message);
  return mopacc_available() &&
         (r.ok != 1 ||
          strstr(r.message, "could not guard OpenMOPAC's SCF") == NULL);
#endif
}
