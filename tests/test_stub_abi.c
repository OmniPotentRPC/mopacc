#include "mopacc.h"

#include <stdio.h>
#include <string.h>

/* The reason a build without OpenMOPAC gives for every failure. */
static const char UNAVAILABLE[] =
    "OpenMOPAC embed not available in mopacc stub";

static int g_failures;

static void check(int ok, const char *what) {
  if (!ok) {
    fprintf(stderr, "%s\n", what);
    ++g_failures;
  }
}

static int starts_with(const char *text, const char *prefix) {
  return text != NULL && strncmp(text, prefix, strlen(prefix)) == 0;
}

static void check_unavailable(const char *entry, MopacCResult r) {
  int i;
  int zero = r.energy_h == 0.0;
  for (i = 0; i < 3; ++i) {
    zero = zero && r.dipole_debye[i] == 0.0;
  }
  for (i = 0; i < 6; ++i) {
    zero = zero && r.stress_gpa[i] == 0.0;
  }
  if (r.ok != 0 || !zero || strcmp(r.message, UNAVAILABLE) != 0) {
    fprintf(stderr, "%s: ok=%d energy_h=%g message=%s\n", entry, r.ok,
            r.energy_h, r.message);
    ++g_failures;
  }
}

static void check_versions(void) {
  check(mopacc_c_abi_version() == RGPOT_MOPACC_C_ABI_VERSION,
        "C ABI version mismatch");
  check(mopacc_abi_version() == MOPACC_ABI_VERSION, "ABI version mismatch");
  check(RGPOT_MOPACC_C_ABI_VERSION >= 2 && MOPACC_ABI_VERSION >= 2,
        "struct layout change requires ABI >= 2");
  check(mopacc_result_size() == sizeof(MopacCResult), "result size mismatch");
  check(mopacc_params_size() == sizeof(MopacCParams), "params size mismatch");
}

/* Every entry point of the fallback build, with arguments the real build
   accepts, so a failure is the missing engine and not the input. */
static void check_fallback(void) {
  const MopacCParams params = {
      .charge = 0,
      .spin = 0,
      .model = MOPACC_MODEL_AM1,
      .tolerance = 1.0,
      .max_time = 120,
      .epsilon = 1.0,
      .solver = MOPACC_SOLVER_MOPAC,
  };
  const double pos[9] = {0.0, 0.0, 0.0, 0.0, 0.0, 1.2, 0.0, 0.0, -1.1};
  const int z[3] = {6, 7, 1};
  const double lattice[9] = {8.0, 0.0, 0.0, 0.0, 8.0, 0.0, 0.0, 0.0, 8.0};
  double out[81];
  double second[81];
  int i;

  for (i = 0; i < 81; ++i) {
    out[i] = 7.25;
    second[i] = -7.25;
  }

  check(mopacc_available() == 0, "fallback build must not report available");
  check(starts_with(mopacc_version(), "mopacc-stub/"),
        "fallback version must start with mopacc-stub/");
  check(mopacc_last_error() != NULL &&
            strcmp(mopacc_last_error(), UNAVAILABLE) == 0,
        "last_error must name the missing engine");

  check_unavailable("mopacc_energy_gradient",
                    mopacc_energy_gradient(3, pos, z, &params, sizeof(params),
                                           out));
  check_unavailable("mopacc_energy",
                    mopacc_energy(3, pos, z, &params, sizeof(params)));
  check_unavailable("mopacc_energy_forces",
                    mopacc_energy_forces(3, pos, z, &params, sizeof(params),
                                         out));
  check_unavailable("mopacc_relax",
                    mopacc_relax(3, pos, z, &params, sizeof(params), out,
                                 second));
  check_unavailable("mopacc_vibe",
                    mopacc_vibe(3, pos, z, &params, sizeof(params), out,
                                second));

  check(mopacc_set_params(&params, sizeof(params)) == -1, "set_params");
  check(mopacc_set_cell(lattice, 3, 0, 0.0) == -1, "set_cell");
  check(mopacc_last_charges(3, out) == -1, "last_charges");

  check(mopacc_session_create(&params, sizeof(params)) == NULL,
        "session_create");
  check(mopacc_session_set_params(NULL, &params, sizeof(params)) == -1,
        "session_set_params");
  check(mopacc_session_set_cell(NULL, lattice, 3, 0, 0.0) == -1,
        "session_set_cell");
  check(mopacc_session_charges(NULL, 3, out) == -1, "session_charges");
  check_unavailable("mopacc_session_energy_gradient",
                    mopacc_session_energy_gradient(NULL, 3, pos, z, out));
  check_unavailable("mopacc_session_relax",
                    mopacc_session_relax(NULL, 3, pos, z, out, second));
  check_unavailable("mopacc_session_vibe",
                    mopacc_session_vibe(NULL, 3, pos, z, out, second));
  mopacc_session_destroy(NULL);
  mopacc_finalize();

  for (i = 0; i < 81; ++i) {
    if (out[i] != 7.25 || second[i] != -7.25) {
      check(0, "fallback build must leave output buffers alone");
      break;
    }
  }
  check(strcmp(mopacc_last_error(), UNAVAILABLE) == 0,
        "last_error must keep naming the missing engine");
}

int main(void) {
  check_versions();
  if (mopacc_available()) {
    /* The HCN runs live in energy_gradient, session and host_hcn_am1. */
    check(starts_with(mopacc_version(), "mopacc/"),
          "version must start with mopacc/");
  } else {
    check_fallback();
  }
  return g_failures == 0 ? 0 : 1;
}
