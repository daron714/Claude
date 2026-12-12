#ifndef POCKET_LAUNCH_H
#define POCKET_LAUNCH_H
#include "library.h"

/* Hands the game to ARK-4. On success this never returns: the PSP reboots
   into the game, and quitting the game brings you back to Pocket when
   Pocket is installed as ARK's launcher. Returns < 0 on failure. */
int launch_game(const Game *g);

/* Opens ARK-4's Recovery menu (where launcher mode can be switched off). */
int launch_recovery(const char *ark_dir);
#endif
