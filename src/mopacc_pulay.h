#pragma once

/* 1 when every Fock matrix of an SCF since the last call had its level shift
 * read, and pulay therefore starts again when that shift changes. */
int mopacc_pulay_guarded(void);
