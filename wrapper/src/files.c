/* Logs the files the game opens (log level 3) and the ones it cannot find (level 2): the game looks for many of
   its files first in its folder, then on the CD (Sierra.Inf's SourceDir + "Flight\"). */
#include "port.h"
#include <mmsystem.h>

static HANDLE (WINAPI *real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static HFILE (WINAPI *real_OpenFile)(LPCSTR, LPOFSTRUCT, UINT);
static HFILE (WINAPI *real__lopen)(LPCSTR, int);
static HMMIO (WINAPI *real_mmioOpenA)(LPSTR, LPMMIOINFO, DWORD);
static HANDLE (WINAPI *real_FindFirstFileA)(LPCSTR, LPWIN32_FIND_DATAA);

static void note(const char *fn, const char *path, BOOL ok, void *ret)
{
    if (!ok) log_debug("%s %s: not found (from %s)", fn, path ? path : "NULL", caller_of(ret));
    else log_trace("%s %s", fn, path);
}

static HANDLE WINAPI my_CreateFileA(LPCSTR p, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD fl, HANDLE t)
{
    HANDLE h = real_CreateFileA(p, acc, share, sa, disp, fl, t);
    note("CreateFileA", p, h != INVALID_HANDLE_VALUE, _ReturnAddress());
    return h;
}

static HFILE WINAPI my_OpenFile(LPCSTR p, LPOFSTRUCT of, UINT style)
{
    HFILE h = real_OpenFile(p, of, style);
    note("OpenFile", p, h != HFILE_ERROR, _ReturnAddress());
    return h;
}

static HFILE WINAPI my__lopen(LPCSTR p, int mode)
{
    HFILE h = real__lopen(p, mode);
    note("_lopen", p, h != HFILE_ERROR, _ReturnAddress());
    return h;
}

static HMMIO WINAPI my_mmioOpenA(LPSTR p, LPMMIOINFO info, DWORD flags)
{
    HMMIO h = real_mmioOpenA(p, info, flags);
    note("mmioOpenA", p, h != NULL, _ReturnAddress());
    return h;
}

static HANDLE WINAPI my_FindFirstFileA(LPCSTR p, LPWIN32_FIND_DATAA fd)
{
    HANDLE h = real_FindFirstFileA(p, fd);
    /* the volume files' lookups of loose overrides (bare names) are not worth a line each */
    if (h != INVALID_HANDLE_VALUE || (p && strchr(p, '\\'))) note("FindFirstFileA", p, h != INVALID_HANDLE_VALUE, _ReturnAddress());
    return h;
}

void files_install_hooks(HMODULE mod)
{
    if (g_log_level < 2) return;
    hook_iat(mod, "kernel32.dll", "CreateFileA", my_CreateFileA, (void **)&real_CreateFileA);
    hook_iat(mod, "kernel32.dll", "OpenFile", my_OpenFile, (void **)&real_OpenFile);
    hook_iat(mod, "kernel32.dll", "_lopen", my__lopen, (void **)&real__lopen);
    hook_iat(mod, "kernel32.dll", "FindFirstFileA", my_FindFirstFileA, (void **)&real_FindFirstFileA);
    hook_iat(mod, "winmm.dll", "mmioOpenA", my_mmioOpenA, (void **)&real_mmioOpenA);
}
