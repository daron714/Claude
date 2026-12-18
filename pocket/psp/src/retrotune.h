#ifndef POCKET_RETROTUNE_H
#define POCKET_RETROTUNE_H

/* Keeps RetroArch's settings for the cores Pocket launches tuned for the PSP:
   automatic frameskip for the SNES cores (full-speed audio instead of slow,
   crackly play) and gpSP's colour options at their plain defaults (no
   colour correction or frame blending). Only the keys listed in retrotune.c
   are touched; everything else in RetroArch's files is left alone.

   ra_user is RetroArch's data folder ("ms0:/PSP/RETROARCH/"); core is the
   core's path or file name ("…/CORES/gpsp_libretro.PBP").
   Returns how many settings were changed, 0 when there was nothing to do,
   or -1 when a file could not be written. */
int retro_tune(const char *ra_user, const char *core);

/* RetroArch's library_name for a core file ("Snes9x 2002"), or NULL if
   Pocket has no settings for that core. */
const char *retro_core_name(const char *core);

#endif
