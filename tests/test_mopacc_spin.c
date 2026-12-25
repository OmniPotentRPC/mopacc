/* Spin states and charges that the electrons cannot hold. OpenMOPAC reports
   success for each of them. */
#include "mopacc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const int Z_H2[2] = {1, 1};
static const double H2[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.74};
static const int Z_CH3[4] = {6, 1, 1, 1};
static const double CH3[12] = {0.0,   0.0,    0.0, 1.08,  0.0,     0.0,
                               -0.54, 0.9353, 0.0, -0.54, -0.9353, 0.0};
static const int Z_ATOM[3] = {1, 8, 118};
static const double ATOM[3] = {0.0, 0.0, 0.0};

static int failures;

static MopacCParams method(int charge, int spin, int solver) {
  MopacCParams p = {
      .charge = charge,
      .spin = spin,
      .model = MOPACC_MODEL_AM1,
      .tolerance = 1.0,
      .max_time = 120,
      .epsilon = 1.0,
      .solver = solver,
  };
  return p;
}

static void refused(const char *label, MopacCResult r, const char *why) {
  if (r.ok != 0 || strstr(r.message, why) == NULL ||
      strcmp(r.message, mopacc_last_error()) != 0) {
    fprintf(stderr, "%s: ok=%d energy_h=%.6f message=%s last=%s\n", label, r.ok,
            r.energy_h, r.message, mopacc_last_error());
    ++failures;
  }
}

static void accepted(const char *label, MopacCResult r, double energy_h) {
  if (r.ok != 1 || !(fabs(r.energy_h - energy_h) < 1.0e-4)) {
    fprintf(stderr, "%s: ok=%d energy_h=%.6f, expected %.6f: %s\n", label, r.ok,
            r.energy_h, energy_h, r.message);
    ++failures;
  }
}

static MopacCResult energy(int n, const double *pos, const int *z, int charge,
                           int spin, int solver) {
  MopacCParams p = method(charge, spin, solver);
  return mopacc_energy(n, pos, z, &p, sizeof(p));
}

static void check_oneshot(void) {
  const int mopac = MOPACC_SOLVER_MOPAC;
  const int mozyme = MOPACC_SOLVER_MOZYME;

  accepted("H2 triplet", energy(2, H2, Z_H2, 0, 1, mopac), 0.263625);
  accepted("H2 triplet, beta excess", energy(2, H2, Z_H2, 0, -1, mopac),
           0.263625);
  refused("H2 spin 2", energy(2, H2, Z_H2, 0, 2, mopac),
          "the electron count does not allow spin 2: it needs 4 unpaired "
          "electrons, and charge 0 leaves 2 valence electrons");
  refused("H2 spin -2", energy(2, H2, Z_H2, 0, -2, mopac),
          "does not allow spin -2");
  refused("H2+ spin 1", energy(2, H2, Z_H2, 1, 1, mopac),
          "charge 1 leaves 1 valence electrons");
  accepted("H2", energy(2, H2, Z_H2, 0, 0, mopac), -0.005878);

  accepted("CH3", energy(4, CH3, Z_CH3, 0, 0, mopac), 0.047806);
  refused("CH3 MOZYME", energy(4, CH3, Z_CH3, 0, 0, mozyme),
          "MOZYME solver handles closed shells only: charge 0 and spin 0 leave "
          "1 of 7 valence electrons unpaired");
  refused("H2 triplet MOZYME", energy(2, H2, Z_H2, 0, 1, mozyme),
          "leave 2 of 2 valence electrons unpaired");
  accepted("H2 MOZYME", energy(2, H2, Z_H2, 0, 0, mozyme), -0.005878);

  accepted("O triplet", energy(1, ATOM, &Z_ATOM[1], 0, 1, mopac), 0.094913);
  refused("O quintet", energy(1, ATOM, &Z_ATOM[1], 0, 2, mopac),
          "put 5 electrons of one spin into the 4 orbitals");
  refused("H, charge -3", energy(1, ATOM, &Z_ATOM[0], -3, 0, mopac),
          "put 2 electrons of one spin into the 1 orbitals");
  refused("H, charge 2", energy(1, ATOM, &Z_ATOM[0], 2, 0, mopac),
          "1 valence electrons too few for charge 2");
  refused("element 118", energy(1, ATOM, &Z_ATOM[2], 0, 0, mopac),
          "atomic number out of range");
}

static void check_entry_points(void) {
  MopacCParams p = method(0, 2, MOPACC_SOLVER_MOPAC);
  const char *why = "does not allow spin 2";
  double v[36];
  double u[36];
  refused("gradient",
          mopacc_energy_gradient(2, H2, Z_H2, &p, sizeof(p), v), why);
  refused("forces", mopacc_energy_forces(2, H2, Z_H2, &p, sizeof(p), v), why);
  refused("relax", mopacc_relax(2, H2, Z_H2, &p, sizeof(p), v, u), why);
  refused("vibe", mopacc_vibe(2, H2, Z_H2, &p, sizeof(p), v, u), why);
  if (mopacc_set_params(&p, sizeof(p)) != 0) {
    fprintf(stderr, "set_params: %s\n", mopacc_last_error());
    ++failures;
  }
  refused("stored params", mopacc_energy(2, H2, Z_H2, NULL, 0), why);
}

static void check_session(void) {
  MopacCParams bad = method(0, 2, MOPACC_SOLVER_MOPAC);
  MopacCParams good = method(0, 0, MOPACC_SOLVER_MOPAC);
  const char *why = "does not allow spin 2";
  double v[36];
  double u[36];
  MopacCSession *s = mopacc_session_create(&bad, sizeof(bad));
  if (s == NULL) {
    fprintf(stderr, "session_create: %s\n", mopacc_last_error());
    ++failures;
    return;
  }
  refused("session gradient",
          mopacc_session_energy_gradient(s, 2, H2, Z_H2, v), why);
  refused("session relax", mopacc_session_relax(s, 2, H2, Z_H2, v, u), why);
  refused("session vibe", mopacc_session_vibe(s, 2, H2, Z_H2, v, u), why);
  refused("session O quintet",
          mopacc_session_energy_gradient(s, 1, ATOM, &Z_ATOM[1], v),
          "put 5 electrons of one spin into the 4 orbitals");
  if (mopacc_session_set_params(s, &good, sizeof(good)) != 0) {
    fprintf(stderr, "session_set_params: %s\n", mopacc_last_error());
    ++failures;
  }
  accepted("session after the refusals",
           mopacc_session_energy_gradient(s, 2, H2, Z_H2, v), -0.005878);
  mopacc_session_destroy(s);
}

int main(void) {
  if (!mopacc_available()) {
    return 0;
  }
  check_oneshot();
  check_entry_points();
  check_session();
  mopacc_finalize();
  return failures != 0;
}
