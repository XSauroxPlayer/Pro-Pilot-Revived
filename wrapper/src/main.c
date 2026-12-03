/* Entry point of our dinput.dll: DirectInput goes on to the system's dinput.dll; the game's window and drawing are
   hooked (present.c) and the known Flight.exe build is patched (game.c).
   Flight.exe imports DirectInputCreateA, so Windows loads this dinput.dll from the game folder before the game
   starts. In its window mode the game never loads ddraw.dll, so this is the only DLL of ours. */
#include "port.h"
#include <psapi.h>
#include <stdlib.h>
#include <timeapi.h>

char g_game_dir[MAX_PATH];
char g_ini[MAX_PATH];

/* ---- the system dinput.dll ---- */

static HMODULE g_real;

static FARPROC real_proc(const char *name)
{
    if (!g_real) {
        char path[MAX_PATH];
        GetSystemDirectoryA(path, MAX_PATH);
        lstrcatA(path, "\\dinput.dll");
        g_real = LoadLibraryA(path);
        if (!g_real) {
            log_line("cannot load %s", path);
            return NULL;
        }
    }
    return GetProcAddress(g_real, name);
}

static const char *const fwd_names[] = {
    "DirectInputCreateA", "DirectInputCreateW", "DirectInputCreateEx", "DllCanUnloadNow", "DllGetClassObject",
    "DllRegisterServer", "DllUnregisterServer",
};
static FARPROC fwd_procs[ARRAYSIZE(fwd_names)];

static HRESULT WINAPI fwd_missing(void) { return E_NOTIMPL; }

FARPROC __cdecl fwd_resolve(int i)
{
    if (!fwd_procs[i]) {
        fwd_procs[i] = real_proc(fwd_names[i]);
        log_line("%s goes to the system dinput.dll%s", fwd_names[i], fwd_procs[i] ? "" : ": NOT FOUND");
        if (!fwd_procs[i]) fwd_procs[i] = (FARPROC)fwd_missing;
    }
    return fwd_procs[i];
}

#define FWD(i, name) __declspec(naked) void fwd_##name(void) \
    { __asm push i __asm call fwd_resolve __asm add esp, 4 __asm jmp eax }
FWD(0, DirectInputCreateA)
FWD(1, DirectInputCreateW)
FWD(2, DirectInputCreateEx)
FWD(3, DllCanUnloadNow)
FWD(4, DllGetClassObject)
FWD(5, DllRegisterServer)
FWD(6, DllUnregisterServer)

/* ---- helpers ---- */

const char *caller_of(void *ret)
{
    HMODULE m;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, ret, &m)) {
        GetModuleBaseNameA(GetCurrentProcess(), m, name, sizeof name);
        return fmt("%s+0x%lx", name, (unsigned long)((BYTE *)ret - (BYTE *)m));
    }
    return fmt("%p", ret);
}

void hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, dll)) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, addrs++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (lstrcmpA((char *)ibn->Name, fn)) continue;
            DWORD old;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
            if (!*orig) *orig = (void *)addrs->u1.Function;
            addrs->u1.Function = (ULONG_PTR)repl;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
            return;
        }
    }
    log_line("hook: %s!%s is not imported", dll, fn);
}

/* ---- crash report ---- */

static LONG g_crashes;

static LONG CALLBACK on_exception(EXCEPTION_POINTERS *ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_crashes) > 3) return EXCEPTION_CONTINUE_SEARCH;
    const CONTEXT *c = ep->ContextRecord;
    const ULONG_PTR *info = ep->ExceptionRecord->ExceptionInformation;
    log_line("EXCEPTION 0x%08lx at %s (%s address %p)", code, caller_of(ep->ExceptionRecord->ExceptionAddress),
             info[0] == 1 ? "writing" : info[0] == 8 ? "executing" : "reading", (void *)info[1]);
    log_line("  eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx esp %08lx",
             c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    const ULONG_PTR *sp = (const ULONG_PTR *)c->Esp;
    for (int i = 0; i < 64; i++) {
        HMODULE m;
        if (!IsBadReadPtr(sp + i, 4) &&
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (void *)sp[i], &m))
            log_line("  stack[%d] %s", i, caller_of((void *)sp[i]));
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        char level[8];
        GetModuleFileNameA(NULL, g_game_dir, MAX_PATH);
        char *slash = strrchr(g_game_dir, '\\');
        if (slash) *slash = 0;
        wsprintfA(g_ini, "%s\\ProPilotRevived.ini", g_game_dir);
        g_log_level = GetEnvironmentVariableA("PP_LOG_LEVEL", level, sizeof level) ? atoi(level)
                                                                                    : GetPrivateProfileIntA("debug", "log", 1, g_ini);
        if (g_log_level > 0) log_open();
        log_line("Pro Pilot Revived dinput.dll attached, game folder %s", g_game_dir);
        /* we scale the picture ourselves: Windows must not stretch the window again on high-DPI screens */
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        AddVectoredExceptionHandler(1, on_exception);
        present_config();
        HMODULE game = GetModuleHandleA(NULL);
        present_install_hooks(game);
        files_install_hooks(game);
        if (game_known()) game_patch();
        else log_line("unknown Flight.exe build: no game patches (the window is still scaled)");
        timeBeginPeriod(1);
        input_start_script();
    } else if (reason == DLL_PROCESS_DETACH) {
        log_line("detached");
        log_close();
    }
    return TRUE;
}
