/* Pro Pilot Revived: shared declarations of our dinput.dll. */
#pragma once
#include <windows.h>
#include "log.h"

/* main.c */
extern char g_game_dir[MAX_PATH];   /* folder of Flight.exe */
extern char g_ini[MAX_PATH];        /* our settings: ProPilotRevived.ini next to Flight.exe */
/* Replaces the address of an imported function in mod's import table; *orig gets the old one (if still NULL). */
void hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
const char *caller_of(void *ret);

/* game.c: patches for the known Flight.exe build */
BOOL game_known(void);              /* the Italian Flight.exe 1.5.3.2 (PE time stamp 0x35aa9a91) */
void game_patch(void);

/* present.c: the game's 640x480 picture scaled into its window */
#define CMD_FULLSCREEN 677                  /* the game's menu command Visuali > A tutto schermo (Alt+Enter) */
void present_config(void);
void present_install_hooks(HMODULE mod);
HWND present_window(void);          /* the game's main window (NULL before it exists) */
/* converts a point of the game window between real client coordinates and the game's 640x480 ones */
POINT present_to_virtual(POINT real_client);
POINT present_to_real(POINT virtual_client);

/* files.c: log of the files the game opens (log level 2 and 3) */
void files_install_hooks(HMODULE mod);

/* input.c: scripted input for tests (PP_TEST in the environment) */
void input_start_script(void);
