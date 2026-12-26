#include "mopacc.h"

#include "mopac.h"
#include "mopacc_labels.h"
#include "mopacc_pulay.h"

#include <float.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MOPACC_VERSION_STRING
#define MOPACC_VERSION_STRING "0.2.3"
#endif

/* CODATA 2018. OpenMOPAC heat is kcal/mol; coord_deriv is kcal/mol/A. */
static const double KCAL_PER_HARTREE = 627.5094740631;
static const double ANG_PER_BOHR = 0.529177210903;

_Static_assert(sizeof(MopacCParams) == 48, "MopacCParams ABI size");
_Static_assert(offsetof(MopacCParams, epsilon) == 32,
               "ABI1 prefix ends at epsilon");
_Static_assert(sizeof(MopacCResult) == 600, "MopacCResult ABI size");

struct MopacCCell {
  int nlattice;
  int nlattice_move;
  double pressure;
  double lattice[9];
};

struct MopacCSession {
  MopacCParams params;
  struct MopacCCell cell;
  struct mopac_state state;
  struct mozyme_state zstate;
  int n_last;
  int state_natom;
  double *charges;
};

enum MopacOp { MOPACC_OP_SCF = 0, MOPACC_OP_RELAX = 1, MOPACC_OP_VIBE = 2 };

static _Thread_local char g_last_error[512] = "";
/* The next message reports a MOZYME run whose atom labels were not blanked. */
static _Thread_local int g_labels_unset;
/* The next message reports a conventional SCF that can be in a higher state. */
static _Thread_local int g_state_unguarded;
static MopacCParams g_params;
static int g_params_set;
static struct MopacCCell g_cell;
static int g_n_last;
static double *g_charges;

static void set_error(const char *msg) {
  snprintf(g_last_error, sizeof(g_last_error), "%s", msg ? msg : "");
}

static int real_ok(double x) { return x <= DBL_MAX && x >= -DBL_MAX; }

static int reals_ok(const double *v, int n) {
  int i;
  if (v == NULL) {
    return 0;
  }
  for (i = 0; i < n; ++i) {
    if (!real_ok(v[i])) {
      return 0;
    }
  }
  return 1;
}

/* 1: field fully inside the blob. 0: field starts at or past n.
   -1: n ends inside the field. */
static int field_coverage(size_t n, size_t off, size_t sz) {
  if (sz > (size_t)-1 - off) {
    return -1;
  }
  if (n >= sizeof(MopacCParams) || n >= off + sz) {
    return 1;
  }
  if (n > off) {
    return -1;
  }
  return 0;
}

static int params_prefix_ok(size_t n) {
  if (field_coverage(n, offsetof(MopacCParams, charge), sizeof(int)) < 0 ||
      field_coverage(n, offsetof(MopacCParams, spin), sizeof(int)) < 0 ||
      field_coverage(n, offsetof(MopacCParams, model), sizeof(int)) < 0 ||
      field_coverage(n, offsetof(MopacCParams, tolerance), sizeof(double)) < 0 ||
      field_coverage(n, offsetof(MopacCParams, max_time), sizeof(int)) < 0 ||
      field_coverage(n, offsetof(MopacCParams, epsilon), sizeof(double)) < 0 ||
      field_coverage(n, offsetof(MopacCParams, solver), sizeof(int)) < 0) {
    return 0;
  }
  return 1;
}

static MopacCParams default_params(void) {
  MopacCParams p;
  memset(&p, 0, sizeof(p));
  p.model = MOPACC_MODEL_AM1;
  p.tolerance = 1.0;
  p.max_time = 3600;
  p.epsilon = 1.0;
  p.solver = MOPACC_SOLVER_MOPAC;
  return p;
}

static int parse_params(const void *params, size_t n, MopacCParams *out) {
  MopacCParams tmp = default_params();
  int cov;
  size_t ncopy;
  if (params == NULL || n == 0) {
    *out = tmp;
    return 0;
  }
  /* Original MopacCParams ended at tolerance (24 bytes). ABI 1 is 32. */
  if (n < 24) {
    set_error("mopacc params blob smaller than the original MopacCParams");
    return -1;
  }
  if (!params_prefix_ok(n)) {
    set_error("mopacc params blob splits a field");
    return -1;
  }
  ncopy = n < sizeof(tmp) ? n : sizeof(tmp);
  memcpy(&tmp, params, ncopy);

  cov = field_coverage(n, offsetof(MopacCParams, tolerance), sizeof(double));
  if (cov == 0) {
    tmp.tolerance = 1.0;
  } else if (!real_ok(tmp.tolerance)) {
    set_error("mopacc tolerance is not finite");
    return -1;
  } else if (tmp.tolerance <= 0.0) {
    tmp.tolerance = 1.0;
  }

  cov = field_coverage(n, offsetof(MopacCParams, max_time), sizeof(int));
  if (cov == 0 || tmp.max_time <= 0) {
    tmp.max_time = 3600;
  }

  cov = field_coverage(n, offsetof(MopacCParams, epsilon), sizeof(double));
  if (cov == 0) {
    tmp.epsilon = 1.0;
  } else if (!real_ok(tmp.epsilon)) {
    set_error("mopacc epsilon is not finite");
    return -1;
  } else if (tmp.epsilon <= 0.0) {
    tmp.epsilon = 1.0;
  }

  cov = field_coverage(n, offsetof(MopacCParams, solver), sizeof(int));
  if (cov == 0) {
    tmp.solver = MOPACC_SOLVER_MOPAC;
  }

  if (tmp.model < 0 || tmp.model > MOPACC_MODEL_RM1) {
    set_error("mopacc model out of range (0 PM7 .. 5 RM1)");
    return -1;
  }
  if (tmp.solver != MOPACC_SOLVER_MOPAC &&
      tmp.solver != MOPACC_SOLVER_MOZYME) {
    set_error("mopacc solver must be 0 (mopac) or 1 (mozyme)");
    return -1;
  }
  *out = tmp;
  return 0;
}

static int parse_cell(const double *lattice_ang, int nlattice,
                      int nlattice_move, double pressure,
                      struct MopacCCell *out) {
  struct MopacCCell tmp;
  int i;
  int k;
  memset(&tmp, 0, sizeof(tmp));
  if (nlattice < 0 || nlattice > 3) {
    set_error("mopacc nlattice must be 0..3");
    return -1;
  }
  if (nlattice > 0 && lattice_ang == NULL) {
    set_error("mopacc lattice pointer is NULL");
    return -1;
  }
  if (nlattice_move < 0 || nlattice_move > nlattice) {
    set_error("mopacc nlattice_move out of range");
    return -1;
  }
  if (!real_ok(pressure)) {
    set_error("mopacc pressure is not finite");
    return -1;
  }
  if (nlattice > 0) {
    for (i = 0; i < nlattice; ++i) {
      int nonzero = 0;
      for (k = 0; k < 3; ++k) {
        double c = lattice_ang[(size_t)i * 3u + (size_t)k];
        if (!real_ok(c)) {
          set_error("mopacc lattice is not finite");
          return -1;
        }
        if (c != 0.0) {
          nonzero = 1;
        }
      }
      if (!nonzero) {
        set_error("mopacc lattice vector has zero length");
        return -1;
      }
    }
    memcpy(tmp.lattice, lattice_ang, (size_t)nlattice * 3u * sizeof(double));
  }
  tmp.nlattice = nlattice;
  tmp.nlattice_move = nlattice_move;
  tmp.pressure = pressure;
  *out = tmp;
  return 0;
}

static MopacCParams active_params(const void *params, size_t n, int *ok) {
  MopacCParams p = default_params();
  if (params != NULL && n > 0) {
    *ok = parse_params(params, n, &p) == 0;
    return p;
  }
  if (g_params_set) {
    *ok = 1;
    return g_params;
  }
  *ok = 1;
  return p;
}

static void copy_errors(const struct mopac_properties *prop, char *dst,
                        size_t dst_n) {
  if (prop->nerror > 0) {
    const char *msg = "mopac error";
    if (prop->error_msg != NULL && prop->error_msg[0] != NULL &&
        prop->error_msg[0][0] != '\0') {
      msg = prop->error_msg[0];
    }
    snprintf(dst, dst_n, "%s", msg);
    return;
  }
  snprintf(dst, dst_n, "ok");
}

static void drop_charges(double **dst, int *n_last) {
  if (dst == NULL || n_last == NULL) {
    return;
  }
  free(*dst);
  *dst = NULL;
  *n_last = 0;
}

static int store_charges(int n_atoms, const double *src, double **dst,
                         int *n_last) {
  drop_charges(dst, n_last);
  if (src == NULL || n_atoms <= 0) {
    return 0;
  }
  if ((size_t)n_atoms > ((size_t)-1) / sizeof(double)) {
    return -1;
  }
  *dst = (double *)malloc((size_t)n_atoms * sizeof(double));
  if (*dst == NULL) {
    return -1;
  }
  memcpy(*dst, src, (size_t)n_atoms * sizeof(double));
  *n_last = n_atoms;
  return 0;
}

static void fill_result_props(MopacCResult *r,
                              const struct mopac_properties *prop, int n_atoms,
                              double *grad_h_bohr, int want_grad,
                              double *coord_update_ang, double *freq_cm,
                              double *disp) {
  int i;
  int n3;
  size_t nd;
  r->energy_h = prop->heat / KCAL_PER_HARTREE;
  memcpy(r->dipole_debye, prop->dipole, sizeof(r->dipole_debye));
  memcpy(r->stress_gpa, prop->stress, sizeof(r->stress_gpa));
  if (n_atoms <= 0 || n_atoms > INT_MAX / 3) {
    return;
  }
  n3 = n_atoms * 3;
  nd = (size_t)n3;
  if (want_grad && grad_h_bohr != NULL && prop->coord_deriv != NULL) {
    for (i = 0; i < n3; ++i) {
      grad_h_bohr[i] =
          (prop->coord_deriv[i] / KCAL_PER_HARTREE) * ANG_PER_BOHR;
    }
  }
  if (coord_update_ang != NULL && prop->coord_update != NULL) {
    memcpy(coord_update_ang, prop->coord_update, nd * sizeof(double));
  }
  if (freq_cm != NULL && prop->freq != NULL) {
    memcpy(freq_cm, prop->freq, nd * sizeof(double));
  }
  if (disp != NULL && prop->disp != NULL &&
      nd <= (((size_t)-1) / sizeof(double)) / nd) {
    memcpy(disp, prop->disp, nd * nd * sizeof(double));
  }
}

static void put_message(MopacCResult *r, const char *msg) {
  const char *note = "";
  int room;
  if (g_labels_unset) {
    note = " (mopacc could not blank OpenMOPAC's atom labels: MOZYME can fail "
           "for a valid molecule or return a wrong energy)";
  } else if (g_state_unguarded) {
    note = " (mopacc could not guard OpenMOPAC's SCF: the result can belong to "
           "a higher state than the ground state)";
  }
  room = (int)(sizeof(r->message) - 1 - strlen(note));
  snprintf(r->message, sizeof(r->message), "%.*s%s", room, msg ? msg : "", note);
  g_labels_unset = 0;
  g_state_unguarded = 0;
}

static MopacCResult bail(const char *msg) {
  MopacCResult r;
  memset(&r, 0, sizeof(r));
  put_message(&r, msg);
  set_error(r.message);
  return r;
}

static MopacCResult fail_props(struct mopac_properties *prop, const char *msg,
                               double **charge_store, int *n_last) {
  MopacCResult r = bail(msg);
  drop_charges(charge_store, n_last);
  destroy_mopac_properties(prop);
  return r;
}

static void clear_restart(struct mopac_state *st, struct mozyme_state *zst) {
  destroy_mopac_state(st);
  destroy_mozyme_state(zst);
  memset(st, 0, sizeof(*st));
  memset(zst, 0, sizeof(*zst));
  st->mpack = 0;
  zst->numat = 0;
}

static void clear_session_state(MopacCSession *session) {
  clear_restart(&session->state, &session->zstate);
  drop_charges(&session->charges, &session->n_last);
  session->state_natom = 0;
}

static MopacCResult fail_ran(struct mopac_properties *prop, const char *msg,
                             struct mopac_state *st, struct mozyme_state *zst,
                             int *state_natom, int fresh_restart,
                             double **charge_store, int *n_last) {
  if (fresh_restart && state_natom != NULL) {
    clear_restart(st, zst);
    *state_natom = 0;
  }
  return fail_props(prop, msg, charge_store, n_last);
}

/* Valence electrons that each neutral atom brings: ios + iop + iod of
   OpenMOPAC's parameters_C, and 3 for every lanthanide. The numbers from 99
   on are OpenMOPAC's sparkles and labels. At and Fr hold -0.5 and +0.5 there,
   and OpenMOPAC refuses both. */
static const signed char VALENCE[107] = {
    1, 2,                                                       /* H */
    1, 2, 3, 4, 5, 6, 7, 6,                                     /* Li */
    1, 2, 3, 4, 5, 6, 7, 6,                                     /* Na */
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 2, 3, 4, 5, 6, 7, 6,     /* K */
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 2, 3, 4, 5, 6, 7, 6,     /* Rb */
    1, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,          /* Cs */
    4, 5, 6, 7, 8, 9, 10, 11, 2, 3, 4, 5, 6, 0, 6,              /* Hf */
    0, 1, 3, 4, 2, 2, 2, 2, 2, 2, 2, 1,                         /* Fr */
    0, 3, -3, 1, 2, 1, -2, -1, 0,                               /* 99 */
};

/* Orbitals per atom in each model, natorb of OpenMOPAC 23.2 after its setup.
   0 is a sparkle, or an element without parameters. */
static const char ORBITALS[MOPACC_MODEL_RM1 + 1][sizeof(VALENCE) + 1] = {
    /* PM7 */
    "144444444444999994"
    "449999999994449494"
    "449999999994449494"
    "44900000000000009999999994949000"
    "000400000001000100000",
    /* PM6-D3H4 */
    "144444444444999994"
    "449999999994449494"
    "449999999994449494"
    "44900000000000009999999994444000"
    "000400000001000100000",
    /* PM6-ORG */
    "100004444044009990"
    "440000099004000490"
    "000000000000000090"
    "00000000000000000000000000000000"
    "000000000000000100000",
    /* PM6 */
    "144444444444999994"
    "449999999994449494"
    "449999999994449494"
    "44900000000000009999999994444000"
    "000400000001000100000",
    /* AM1 */
    "144444444444444444"
    "440000000004444444"
    "440009000000444444"
    "44000000000000000000000004444000"
    "000000000000000900000",
    /* RM1 */
    "100004444000004440"
    "000000000000000040"
    "000000000000000040"
    "00999999999999999000000000000000"
    "000000000000000400000",
};

static int orbitals_of(int model, int z) {
  int n = ORBITALS[model][z - 1] - '0';
  int sparkle = (z >= 57 && z <= 71) || z >= 99;
  /* An element that a later OpenMOPAC adds must not be refused here. */
  return n == 0 && !sparkle ? 9 : n;
}

struct spin_state {
  long long electrons;
  long long unpaired;
  long long majority; /* electrons of the more frequent spin */
  long long orbitals;
};

static struct spin_state spin_state_of(const MopacCParams *p, int n_atoms,
                                       const int *atomic_numbers) {
  struct spin_state s;
  int i;
  s.electrons = -(long long)p->charge;
  s.orbitals = 0;
  for (i = 0; i < n_atoms; ++i) {
    s.electrons += VALENCE[atomic_numbers[i] - 1];
    s.orbitals += orbitals_of(p->model, atomic_numbers[i]);
  }
  s.unpaired = 2LL * p->spin + (s.electrons % 2 != 0);
  if (s.unpaired < 0) {
    s.unpaired = -s.unpaired;
  }
  s.majority = (s.electrons + s.unpaired) / 2;
  return s;
}

/* OpenMOPAC derives the beta count from the spin without a lower bound, reads
   past its orbitals when one spin has too many electrons, and runs an open
   shell in MOZYME as a closed one. It can report success for all three. */
static int spin_refused(const MopacCParams *p, const struct spin_state *s,
                        char *msg, size_t msg_n) {
  if (s->electrons < 0) {
    snprintf(msg, msg_n,
             "mopacc: the atoms have %lld valence electrons too few for "
             "charge %d",
             -s->electrons, p->charge);
    return 1;
  }
  if (s->unpaired > s->electrons) {
    snprintf(msg, msg_n,
             "mopacc: the electron count does not allow spin %d: it needs "
             "%lld unpaired electrons, and charge %d leaves %lld valence "
             "electrons",
             p->spin, s->unpaired, p->charge, s->electrons);
    return 1;
  }
  if (p->solver == MOPACC_SOLVER_MOZYME && s->unpaired != 0) {
    snprintf(msg, msg_n,
             "mopacc: the MOZYME solver handles closed shells only: charge %d "
             "and spin %d leave %lld of %lld valence electrons unpaired. Use "
             "the conventional solver",
             p->charge, p->spin, s->unpaired, s->electrons);
    return 1;
  }
  if (s->majority > s->orbitals) {
    snprintf(msg, msg_n,
             "mopacc: charge %d and spin %d put %lld electrons of one spin "
             "into the %lld orbitals that the model gives these atoms",
             p->charge, p->spin, s->majority, s->orbitals);
    return 1;
  }
  return 0;
}

static MopacCResult run_job(const MopacCParams *p, const struct MopacCCell *cell,
                            int n_atoms, const double *positions_ang,
                            const int *atomic_numbers, struct mopac_state *st,
                            struct mozyme_state *zst, enum MopacOp op,
                            double *grad_h_bohr, int want_grad,
                            double *coord_update_ang, double *freq_cm,
                            double *disp, double **charge_store, int *n_last,
                            int *state_natom) {
  MopacCResult r;
  struct mopac_system sys;
  struct mopac_properties prop;
  int n3;
  int i;
  int fresh_restart = 0;
  struct spin_state spin;
  char msg[512];

  memset(&r, 0, sizeof(r));
  memset(&sys, 0, sizeof(sys));
  memset(&prop, 0, sizeof(prop));

  if (n_atoms <= 0 || positions_ang == NULL || atomic_numbers == NULL) {
    return bail("mopacc: empty geometry");
  }
  if (n_atoms > INT_MAX / 3 ||
      (size_t)n_atoms > ((size_t)-1) / (3u * sizeof(double))) {
    return bail("mopacc: n_atoms is too large");
  }
  n3 = n_atoms * 3;
  if (want_grad && grad_h_bohr == NULL) {
    return bail("mopacc: gradient buffer is NULL");
  }
  if (disp != NULL &&
      (size_t)n3 > (((size_t)-1) / sizeof(double)) / (size_t)n3) {
    return bail("mopacc: displacement matrix size overflows");
  }
  if (!reals_ok(positions_ang, n3)) {
    return bail("mopacc: non-finite coordinates");
  }
  for (i = 0; i < n_atoms; ++i) {
    if (atomic_numbers[i] < 1 ||
        atomic_numbers[i] > (int)(sizeof(VALENCE) / sizeof(VALENCE[0]))) {
      return bail("mopacc: atomic number out of range");
    }
  }
  if (cell && cell->nlattice > 0 && p->epsilon != 1.0) {
    return bail("mopacc: COSMO epsilon must be 1 when a cell is set");
  }
  spin = spin_state_of(p, n_atoms, atomic_numbers);
  if (spin_refused(p, &spin, msg, sizeof(msg))) {
    return bail(msg);
  }

  sys.natom = n_atoms;
  sys.natom_move = n_atoms;
  sys.charge = p->charge;
  sys.spin = p->spin;
  sys.model = p->model;
  sys.epsilon = p->epsilon;
  sys.atom = (int *)atomic_numbers;
  sys.coord = (double *)positions_ang;
  sys.nlattice = cell ? cell->nlattice : 0;
  sys.nlattice_move = cell ? cell->nlattice_move : 0;
  sys.pressure = cell ? cell->pressure : 0.0;
  sys.lattice = (sys.nlattice > 0) ? (double *)cell->lattice : NULL;
  /* OpenMOPAC writes this with six decimals. Below 5e-7 it reads 0, and the SCF
   * then runs to its limit of 2000 iterations. */
  sys.tolerance = p->tolerance < 1.0e-6 ? 1.0e-6 : p->tolerance;
  sys.max_time = p->max_time;

  if (state_natom != NULL && *state_natom != n_atoms) {
    if (*state_natom != 0) {
      clear_restart(st, zst);
      drop_charges(charge_store, n_last);
    }
    *state_natom = n_atoms;
    fresh_restart = 1;
  }

  (void)mopacc_pulay_guarded();
  if (p->solver == MOPACC_SOLVER_MOZYME) {
    (void)mopacc_labels_blanked();
    if (op == MOPACC_OP_RELAX) {
      mozyme_relax(&sys, zst, &prop);
    } else if (op == MOPACC_OP_VIBE) {
      mozyme_vibe(&sys, zst, &prop);
    } else {
      mozyme_scf(&sys, zst, &prop);
    }
    /* OpenMOPAC refuses frequencies of a moving cell before its setup. */
    g_labels_unset = !mopacc_labels_blanked() &&
                     !(op == MOPACC_OP_VIBE && sys.nlattice_move > 0);
  } else if (op == MOPACC_OP_RELAX) {
    mopac_relax(&sys, st, &prop);
  } else if (op == MOPACC_OP_VIBE) {
    mopac_vibe(&sys, st, &prop);
  } else {
    mopac_scf(&sys, st, &prop);
  }

  if (prop.nerror > 0) {
    copy_errors(&prop, msg, sizeof(msg));
    return fail_ran(&prop, msg, st, zst, state_natom, fresh_restart,
                    charge_store, n_last);
  }
  if (want_grad && prop.coord_deriv == NULL) {
    return fail_ran(&prop, "mopacc: OpenMOPAC returned no coord_deriv", st, zst,
                    state_natom, fresh_restart, charge_store, n_last);
  }
  if (coord_update_ang != NULL && prop.coord_update == NULL) {
    return fail_ran(&prop, "mopacc: OpenMOPAC returned no coord_update", st, zst,
                    state_natom, fresh_restart, charge_store, n_last);
  }
  if (freq_cm != NULL && prop.freq == NULL) {
    return fail_ran(&prop, "mopacc: OpenMOPAC returned no frequencies", st, zst,
                    state_natom, fresh_restart, charge_store, n_last);
  }
  if (disp != NULL && prop.disp == NULL) {
    return fail_ran(&prop, "mopacc: OpenMOPAC returned no displacements", st,
                    zst, state_natom, fresh_restart, charge_store, n_last);
  }
  if (!real_ok(prop.heat) ||
      (want_grad && !reals_ok(prop.coord_deriv, n3)) ||
      (coord_update_ang != NULL && !reals_ok(prop.coord_update, n3)) ||
      (freq_cm != NULL && !reals_ok(prop.freq, n3))) {
    return fail_ran(&prop, "mopacc: non-finite MOPAC result", st, zst,
                    state_natom, fresh_restart, charge_store, n_last);
  }
  if (store_charges(n_atoms, prop.charge, charge_store, n_last) != 0) {
    return fail_ran(&prop, "mopacc: out of memory storing charges", st, zst,
                    state_natom, fresh_restart, charge_store, n_last);
  }

  r.ok = 1;
  /* OpenMOPAC runs no SCF without valence electrons. */
  g_state_unguarded = p->solver == MOPACC_SOLVER_MOPAC && spin.electrons > 0 &&
                      !mopacc_pulay_guarded();
  copy_errors(&prop, msg, sizeof(msg));
  put_message(&r, msg);
  set_error("");
  fill_result_props(&r, &prop, n_atoms, grad_h_bohr, want_grad,
                    coord_update_ang, freq_cm, disp);
  destroy_mopac_properties(&prop);
  return r;
}

int mopacc_set_params(const void *params, size_t params_size_bytes) {
  MopacCParams next;
  if (parse_params(params, params_size_bytes, &next) != 0) {
    return -1;
  }
  if (!g_params_set || memcmp(&g_params, &next, sizeof(next)) != 0) {
    drop_charges(&g_charges, &g_n_last);
  }
  g_params = next;
  g_params_set = 1;
  set_error("");
  return 0;
}

MopacCResult mopacc_energy_gradient(int n_atoms, const double *positions_ang,
                                    const int *atomic_numbers,
                                    const void *params,
                                    size_t params_size_bytes,
                                    double *grad_h_bohr) {
  int ok = 0;
  MopacCParams p = active_params(params, params_size_bytes, &ok);
  struct mopac_state st;
  struct mozyme_state zst;
  MopacCResult r;
  memset(&st, 0, sizeof(st));
  memset(&zst, 0, sizeof(zst));
  if (!ok) {
    memset(&r, 0, sizeof(r));
    snprintf(r.message, sizeof(r.message), "%s", g_last_error);
    return r;
  }
  r = run_job(&p, &g_cell, n_atoms, positions_ang, atomic_numbers, &st, &zst,
              MOPACC_OP_SCF, grad_h_bohr, 1, NULL, NULL, NULL, &g_charges,
              &g_n_last, NULL);
  destroy_mopac_state(&st);
  destroy_mozyme_state(&zst);
  return r;
}

MopacCResult mopacc_energy(int n_atoms, const double *positions_ang,
                           const int *atomic_numbers, const void *params,
                           size_t params_size_bytes) {
  int ok = 0;
  MopacCParams p = active_params(params, params_size_bytes, &ok);
  struct mopac_state st;
  struct mozyme_state zst;
  MopacCResult r;
  memset(&st, 0, sizeof(st));
  memset(&zst, 0, sizeof(zst));
  if (!ok) {
    memset(&r, 0, sizeof(r));
    snprintf(r.message, sizeof(r.message), "%s", g_last_error);
    return r;
  }
  r = run_job(&p, &g_cell, n_atoms, positions_ang, atomic_numbers, &st, &zst,
              MOPACC_OP_SCF, NULL, 0, NULL, NULL, NULL, &g_charges, &g_n_last,
              NULL);
  destroy_mopac_state(&st);
  destroy_mozyme_state(&zst);
  return r;
}

MopacCResult mopacc_energy_forces(int n_atoms, const double *positions_ang,
                                  const int *atomic_numbers, const void *params,
                                  size_t params_size_bytes,
                                  double *forces_h_bohr) {
  int i;
  int n3;
  MopacCResult r = mopacc_energy_gradient(n_atoms, positions_ang, atomic_numbers,
                                          params, params_size_bytes,
                                          forces_h_bohr);
  if (!(r.ok && forces_h_bohr != NULL)) {
    return r;
  }
  if (n_atoms > INT_MAX / 3) {
    r.ok = 0;
    set_error("mopacc: n_atoms is too large");
    snprintf(r.message, sizeof(r.message), "%s", g_last_error);
    return r;
  }
  n3 = n_atoms * 3;
  for (i = 0; i < n3; ++i) {
    forces_h_bohr[i] = -forces_h_bohr[i];
  }
  return r;
}

MopacCSession *mopacc_session_create(const void *params,
                                     size_t params_size_bytes) {
  MopacCSession *s = calloc(1, sizeof(*s));
  if (s == NULL) {
    set_error("mopacc_session_create: out of memory");
    return NULL;
  }
  if (parse_params(params, params_size_bytes, &s->params) != 0) {
    free(s);
    return NULL;
  }
  s->state.mpack = 0;
  s->zstate.numat = 0;
  s->state_natom = 0;
  set_error("");
  return s;
}

void mopacc_session_destroy(MopacCSession *session) {
  if (session == NULL) {
    return;
  }
  clear_session_state(session);
  free(session);
}

int mopacc_session_set_params(MopacCSession *session, const void *params,
                              size_t params_size_bytes) {
  MopacCParams next;
  if (session == NULL) {
    set_error("mopacc_session_set_params: null session");
    return -1;
  }
  if (parse_params(params, params_size_bytes, &next) != 0) {
    return -1;
  }
  if (memcmp(&session->params, &next, sizeof(next)) != 0) {
    clear_session_state(session);
  }
  session->params = next;
  set_error("");
  return 0;
}

static MopacCResult session_run(MopacCSession *session, enum MopacOp op,
                                int n_atoms, const double *positions_ang,
                                const int *atomic_numbers, double *grad_h_bohr,
                                int want_grad, double *coord_update_ang,
                                double *freq_cm, double *disp) {
  if (session == NULL) {
    return bail("mopacc: null session");
  }
  return run_job(&session->params, &session->cell, n_atoms, positions_ang,
                 atomic_numbers, &session->state, &session->zstate, op,
                 grad_h_bohr, want_grad, coord_update_ang, freq_cm, disp,
                 &session->charges, &session->n_last, &session->state_natom);
}

MopacCResult mopacc_session_energy_gradient(MopacCSession *session, int n_atoms,
                                            const double *positions_ang,
                                            const int *atomic_numbers,
                                            double *grad_h_bohr) {
  return session_run(session, MOPACC_OP_SCF, n_atoms, positions_ang,
                     atomic_numbers, grad_h_bohr, 1, NULL, NULL, NULL);
}

int mopacc_set_cell(const double *lattice_ang, int nlattice, int nlattice_move,
                    double pressure_gpa) {
  struct MopacCCell next;
  if (parse_cell(lattice_ang, nlattice, nlattice_move, pressure_gpa, &next) !=
      0) {
    return -1;
  }
  if (memcmp(&g_cell, &next, sizeof(next)) != 0) {
    drop_charges(&g_charges, &g_n_last);
  }
  g_cell = next;
  set_error("");
  return 0;
}

int mopacc_session_set_cell(MopacCSession *session, const double *lattice_ang,
                            int nlattice, int nlattice_move,
                            double pressure_gpa) {
  struct MopacCCell next;
  if (session == NULL) {
    set_error("mopacc_session_set_cell: null session");
    return -1;
  }
  if (parse_cell(lattice_ang, nlattice, nlattice_move, pressure_gpa, &next) !=
      0) {
    return -1;
  }
  if (memcmp(&session->cell, &next, sizeof(next)) != 0) {
    clear_session_state(session);
  }
  session->cell = next;
  set_error("");
  return 0;
}

static MopacCResult oneshot(enum MopacOp op, int n_atoms,
                            const double *positions_ang,
                            const int *atomic_numbers, const void *params,
                            size_t params_size_bytes, double *grad_h_bohr,
                            int want_grad, double *coord_update_ang,
                            double *freq_cm, double *disp) {
  int ok = 0;
  MopacCParams p = active_params(params, params_size_bytes, &ok);
  struct mopac_state st;
  struct mozyme_state zst;
  MopacCResult r;
  memset(&st, 0, sizeof(st));
  memset(&zst, 0, sizeof(zst));
  if (!ok) {
    memset(&r, 0, sizeof(r));
    snprintf(r.message, sizeof(r.message), "%s", g_last_error);
    return r;
  }
  r = run_job(&p, &g_cell, n_atoms, positions_ang, atomic_numbers, &st, &zst, op,
              grad_h_bohr, want_grad, coord_update_ang, freq_cm, disp,
              &g_charges, &g_n_last, NULL);
  destroy_mopac_state(&st);
  destroy_mozyme_state(&zst);
  return r;
}

MopacCResult mopacc_relax(int n_atoms, const double *positions_ang,
                          const int *atomic_numbers, const void *params,
                          size_t params_size_bytes, double *coord_update_ang,
                          double *grad_h_bohr) {
  return oneshot(MOPACC_OP_RELAX, n_atoms, positions_ang, atomic_numbers, params,
                 params_size_bytes, grad_h_bohr, grad_h_bohr != NULL,
                 coord_update_ang, NULL, NULL);
}

MopacCResult mopacc_vibe(int n_atoms, const double *positions_ang,
                         const int *atomic_numbers, const void *params,
                         size_t params_size_bytes, double *freq_cm,
                         double *disp) {
  return oneshot(MOPACC_OP_VIBE, n_atoms, positions_ang, atomic_numbers, params,
                 params_size_bytes, NULL, 0, NULL, freq_cm, disp);
}

MopacCResult mopacc_session_relax(MopacCSession *session, int n_atoms,
                                  const double *positions_ang,
                                  const int *atomic_numbers,
                                  double *coord_update_ang,
                                  double *grad_h_bohr) {
  return session_run(session, MOPACC_OP_RELAX, n_atoms, positions_ang,
                     atomic_numbers, grad_h_bohr, grad_h_bohr != NULL,
                     coord_update_ang, NULL, NULL);
}

MopacCResult mopacc_session_vibe(MopacCSession *session, int n_atoms,
                                 const double *positions_ang,
                                 const int *atomic_numbers, double *freq_cm,
                                 double *disp) {
  return session_run(session, MOPACC_OP_VIBE, n_atoms, positions_ang,
                     atomic_numbers, NULL, 0, NULL, freq_cm, disp);
}

static int copy_charges(int n_atoms, int n_last, const double *src,
                        double *out) {
  if (out == NULL || n_atoms <= 0 || src == NULL || n_last != n_atoms) {
    set_error("mopacc: no cached charges for this atom count");
    return -1;
  }
  memcpy(out, src, (size_t)n_atoms * sizeof(double));
  return 0;
}

int mopacc_last_charges(int n_atoms, double *charges) {
  return copy_charges(n_atoms, g_n_last, g_charges, charges);
}

int mopacc_session_charges(const MopacCSession *session, int n_atoms,
                           double *charges) {
  if (session == NULL) {
    set_error("mopacc_session_charges: null session");
    return -1;
  }
  return copy_charges(n_atoms, session->n_last, session->charges, charges);
}

const char *mopacc_version(void) { return "mopacc/" MOPACC_VERSION_STRING; }
int mopacc_c_abi_version(void) { return RGPOT_MOPACC_C_ABI_VERSION; }
int mopacc_abi_version(void) { return MOPACC_ABI_VERSION; }
size_t mopacc_result_size(void) { return sizeof(MopacCResult); }
size_t mopacc_params_size(void) { return sizeof(MopacCParams); }
int mopacc_available(void) { return 1; }
const char *mopacc_last_error(void) { return g_last_error; }
void mopacc_finalize(void) {
  g_params_set = 0;
  memset(&g_params, 0, sizeof(g_params));
  memset(&g_cell, 0, sizeof(g_cell));
  drop_charges(&g_charges, &g_n_last);
  set_error("");
}
