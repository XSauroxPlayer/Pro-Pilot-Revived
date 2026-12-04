/* Scripted input for tests: PP_TEST="<seconds>:<action> ..." in the environment, timed from the moment the game
   window exists. Actions (all posted to the game's own windows, nothing goes to other programs):
     OK            WM_COMMAND IDOK to every dialog of the game
     CANCEL        WM_COMMAND IDCANCEL to every dialog of the game
     CMD=<id>      WM_COMMAND <id> to the main window (menu commands, see NOTES.md)
     KEY=<vk>      WM_KEYDOWN + WM_KEYUP; <vk> is a number or a letter/digit; KEY=<vk>+<ms> holds it
     CLICK=<x>,<y> left click at x,y of the game's 640x480 picture
     MOVE=<x>,<y>  mouse move there
     LBSEL=<id>,<n> selects item n of list box <id> in every dialog of the game (with LBN_SELCHANGE);
                   a negative n counts from the end (-1 = last)
     CLOSE         WM_CLOSE to the main window */
#include "port.h"
#include <stdlib.h>

static char g_script[2048];

typedef struct { DWORD pid; UINT cmd; int ctrl, item; } DlgCmd;

static BOOL CALLBACK to_dialogs(HWND h, LPARAM lp)
{
    DlgCmd *c = (DlgCmd *)lp;
    DWORD pid;
    char cls[16];
    GetWindowThreadProcessId(h, &pid);
    if (pid != c->pid || !IsWindowVisible(h) || !GetClassNameA(h, cls, sizeof cls) || lstrcmpA(cls, "#32770"))
        return TRUE;
    if (c->ctrl) {
        HWND lb = GetDlgItem(h, c->ctrl);
        if (!lb) return TRUE;
        int count = (int)SendMessageA(lb, LB_GETCOUNT, 0, 0);
        int item = c->item < 0 ? count + c->item : c->item;
        char text[128] = "";
        if (item >= 0 && item < count && SendMessageA(lb, LB_GETTEXTLEN, item, 0) < (LRESULT)sizeof text)
            SendMessageA(lb, LB_GETTEXT, item, (LPARAM)text);
        SendMessageA(lb, LB_SETCURSEL, item, 0);
        PostMessageA(h, WM_COMMAND, MAKEWPARAM(c->ctrl, LBN_SELCHANGE), (LPARAM)lb);
        log_line("test: item %d of %d in list %d on dialog %p: %s", item, count, c->ctrl, h, text);
    } else {
        PostMessageA(h, WM_COMMAND, c->cmd, 0);
        log_line("test: %s on dialog %p", c->cmd == IDOK ? "OK" : "Cancel", h);
    }
    return TRUE;
}

static LPARAM real_point(const char *s)
{
    POINT v = { atoi(s), 0 };
    const char *comma = strchr(s, ',');
    if (comma) v.y = atoi(comma + 1);
    POINT r = present_to_real(v);
    return MAKELPARAM(r.x, r.y);
}

static void run(const char *a)
{
    HWND w = present_window();
    if (!lstrcmpiA(a, "OK") || !lstrcmpiA(a, "CANCEL")) {
        DlgCmd c = { GetCurrentProcessId(), !lstrcmpiA(a, "OK") ? IDOK : IDCANCEL };
        EnumWindows(to_dialogs, (LPARAM)&c);
    } else if (!_strnicmp(a, "LBSEL=", 6)) {
        const char *comma = strchr(a + 6, ',');
        DlgCmd c = { GetCurrentProcessId(), 0, atoi(a + 6), comma ? atoi(comma + 1) : 0 };
        EnumWindows(to_dialogs, (LPARAM)&c);
    } else if (!_strnicmp(a, "CMD=", 4)) {
        PostMessageA(w, WM_COMMAND, atoi(a + 4), 0);
    } else if (!_strnicmp(a, "KEY=", 4)) {
        const char *k = a + 4, *plus = strchr(k, '+');
        UINT vk = (k[0] >= '0' && k[0] <= '9' && k[1] && k[1] != '+') ? atoi(k) : (UINT)(BYTE)toupper(k[0]);
        UINT sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
        PostMessageA(w, WM_KEYDOWN, vk, 1 | sc << 16);
        Sleep(plus ? atoi(plus + 1) : 100);
        PostMessageA(w, WM_KEYUP, vk, 1 | sc << 16 | 3u << 30);
    } else if (!_strnicmp(a, "CLICK=", 6)) {
        LPARAM p = real_point(a + 6);
        PostMessageA(w, WM_MOUSEMOVE, 0, p);
        Sleep(50);
        PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, p);
        Sleep(100);
        PostMessageA(w, WM_LBUTTONUP, 0, p);
    } else if (!_strnicmp(a, "MOVE=", 5)) {
        PostMessageA(w, WM_MOUSEMOVE, 0, real_point(a + 5));
    } else if (!lstrcmpiA(a, "CLOSE")) {
        PostMessageA(w, WM_CLOSE, 0, 0);
    } else {
        log_line("test: unknown action %s", a);
        return;
    }
    log_line("test: %s", a);
}

static DWORD WINAPI script_thread(void *arg)
{
    while (!present_window()) Sleep(50);
    DWORD t0 = GetTickCount();
    char *ctx, *tok = strtok_s(g_script, " ", &ctx);
    for (; tok; tok = strtok_s(NULL, " ", &ctx)) {
        char *colon = strchr(tok, ':');
        if (!colon) continue;
        DWORD at = (DWORD)(atof(tok) * 1000);
        while (GetTickCount() - t0 < at) Sleep(10);
        run(colon + 1);
    }
    return 0;
}

void input_start_script(void)
{
    if (!GetEnvironmentVariableA("PP_TEST", g_script, sizeof g_script)) return;
    log_line("test script: %s", g_script);
    CloseHandle(CreateThread(NULL, 0, script_thread, NULL, 0, NULL));
}
