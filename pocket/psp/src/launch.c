#include "launch.h"
#include <string.h>
#include <stdio.h>
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <pspumd.h>

/* ARK-4 SystemCtrl, see ark_stubs.S */
int  sctrlKernelLoadExecVSHWithApitype(int apitype, const char *file, struct SceKernelLoadExecVSHParam *param);
void sctrlSESetUmdFile(char *file);
void sctrlSESetBootConfFileIndex(int index);
void sctrlSESetDiscType(int type);

/* Values from ARK-4's arkMenu (include/entry.h) */
#define PSN_DRIVER          0
#define ISO_DRIVER          3
#define HOMEBREW_RUNLEVEL   0x141
#define ISO_RUNLEVEL        0x123
#define ISO_PBOOT_RUNLEVEL  0x124
#define POPS_RUNLEVEL       0x144

static char argbuf[256];

int launch_game(const Game *g) {
    struct SceKernelLoadExecVSHParam p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    snprintf(argbuf, sizeof argbuf, "%s", g->path);

    switch (g->kind) {
    case K_PSP: {
        static char eboot[] = "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN";
        p.key = "umdemu";
        p.argp = eboot; p.args = sizeof eboot;
        sctrlSESetDiscType(PSP_UMD_TYPE_GAME);
        sctrlSESetBootConfFileIndex(ISO_DRIVER);
        sctrlSESetUmdFile(argbuf);
        return sctrlKernelLoadExecVSHWithApitype(ISO_RUNLEVEL, argbuf, &p);
    }
    case K_PSN: {
        static char eboot[] = "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN";
        p.key = "umdemu";
        p.argp = eboot; p.args = sizeof eboot;
        sctrlSESetBootConfFileIndex(PSN_DRIVER);
        sctrlSESetUmdFile("");
        return sctrlKernelLoadExecVSHWithApitype(ISO_RUNLEVEL, argbuf, &p);
    }
    case K_PS1:
        p.key = "pops";
        p.argp = argbuf; p.args = strlen(argbuf) + 1;
        return sctrlKernelLoadExecVSHWithApitype(POPS_RUNLEVEL, argbuf, &p);
    default:
        p.key = "game";
        p.argp = argbuf; p.args = strlen(argbuf) + 1;
        return sctrlKernelLoadExecVSHWithApitype(HOMEBREW_RUNLEVEL, argbuf, &p);
    }
}

/* Same hand-off RetroArch uses between its own cores (frontend_psp_exec):
   run the core EBOOT with argv = { RetroArch's EBOOT.PBP, rom }. */
int launch_rom(const char *core, const char *argv0, const char *rom) {
    static char file[256], args[512];
    struct SceKernelLoadExecVSHParam p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    snprintf(file, sizeof file, "%s", core);
    int a = snprintf(args, sizeof args, "%s", argv0) + 1;
    if (a >= (int)sizeof args) return -1;
    int b = snprintf(args + a, sizeof args - a, "%s", rom) + 1;
    if (a + b > (int)sizeof args) return -1;
    p.key = "game";
    p.argp = args; p.args = a + b;
    return sctrlKernelLoadExecVSHWithApitype(HOMEBREW_RUNLEVEL, file, &p);
}

int launch_recovery(const char *ark_dir) {
    struct SceKernelLoadExecVSHParam p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    snprintf(argbuf, sizeof argbuf, "%sRECOVERY.PBP", ark_dir);
    p.key = "game";
    p.argp = argbuf; p.args = strlen(argbuf) + 1;
    return sctrlKernelLoadExecVSHWithApitype(HOMEBREW_RUNLEVEL, argbuf, &p);
}
