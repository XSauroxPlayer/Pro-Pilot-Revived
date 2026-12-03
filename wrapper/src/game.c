/* Patches for the known Flight.exe: Pro Pilot (Sierra, 1998), Italian "ProPilot Europa", version 1.5.3.2, PE time
   stamp 0x35aa9a91. Addresses are virtual addresses in the exe (image base 0x400000). */
#include "port.h"

#define BUILD_STAMP 0x35aa9a91

BOOL game_known(void)
{
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp == BUILD_STAMP;
}

/* Writes `repl` over `orig` at va, only if the bytes there are still `orig`. */
static BOOL patch(DWORD va, const void *orig, const void *repl, SIZE_T n, const char *what)
{
    BYTE *p = (BYTE *)(ULONG_PTR)va;
    if (memcmp(p, orig, n)) {
        log_line("patch %s at 0x%08lx: unexpected bytes, skipped", what, va);
        return FALSE;
    }
    DWORD old;
    VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p, repl, n);
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    log_line("patch %s at 0x%08lx", what, va);
    return TRUE;
}

void game_patch(void)
{
    /* "A tutto schermo" (FUN_0049ee60, also run at start when Flight.ini says MainDD=1 and when the window is
       maximized) switched to DirectDraw full screen at 640x480 in 256 colours, a real display mode change, and
       its helpers then expect DirectDraw surfaces (makeGDIFrontPage crashed on the window mode's DIB section).
       It now jumps to the window function FUN_0049eff0: the game stays in its window mode, and our own full
       screen (present.c: borderless over the whole monitor) takes the menu command, Alt+Enter and maximize.
       mov dword ptr [0x5962d8], 1  ->  jmp 0x49eff0 (the rest of the instruction is never reached) */
    static const BYTE fs_orig[] = { 0xC7, 0x05, 0xD8, 0x62, 0x59, 0x00, 0x01, 0x00, 0x00, 0x00 };
    static const BYTE fs_new[] = { 0xE9, 0x8B, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00 };
    patch(0x49ee60, fs_orig, fs_new, sizeof fs_orig, "full screen stays in the window mode");
}
