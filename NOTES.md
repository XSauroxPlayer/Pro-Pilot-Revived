# Pro Pilot: notes

Findings behind the port. Addresses are virtual addresses in `Flight.exe` (image base 0x400000).

## The disc

`Sierra Pro Pilot.nrg`: the Italian CD 1 of *Pro Pilot* (Sierra, 1998), "ProPilot Euro", patch level 1.5.3.2
(`sierra.inf` [Ident]). 7-Zip reads the NRG as an ISO (it warns about the Nero trailer).

- `Flight\` holds the whole game unpacked: `Flight.exe` (1 640 448 bytes, PE time stamp 0x35aa9a91, MD5
  `f545b57c633484b71c81ff056c7da3c8`), `FlightResources.dll` / `FlightRes2.dll` (resources), `IForce.dll`
  (force feedback), `Art\*.Vol`, `Data\*.Vol`, `Snd\*.Vol`, `Flights\`, `FlightPlans\`, `Help\Popups.hlp`.
- `data1.cab` (InstallShield 5) holds only headers: `setup.ins` copies part of `Flight\` to the hard disk and leaves
  the rest on the CD.
- Not on this disc: the videos of Lezioni di volo, on CD 2. The Italian CD 2 was not found; the US CD 2
  (archive.org item `pro-pilot-d-1`, `ProPilotD2.iso`, 253 585 408 bytes, MD5 `dc347da6294bd0a024c321e7161ecfc0`)
  holds only `Train\F01.avi`...`F28.avi`, `f97.avi`...`f99.avi` (Cinepak, English speech; Windows 11 still has
  `iccvid.dll`) and `pp_cap.avi` (not referenced by the exe). Copied to `Flight\train\`, the lesson dialog
  (`GROUNDINSTRUCTION`, list 1799, 31 entries with Italian names and descriptions from the exe) plays them, F01 and
  f99 checked.
- `Lessons\Lessons.Vol` (scripts `ppMan%d.txt`, `Lesson.Flt`, `FUN_00474120` / `FUN_004747a0`) is on no disc,
  Italian or US: it belongs to interactive in-flight lessons that never shipped. The video lessons do not need it.
  `Data\Altitude.Vol` is looked for at start and is on neither CD's install list; its absence changes nothing visible.

## Files and the CD check

- `FUN_00453e8e` reads `Sierra.Inf` from the **parent of the current folder**, `[Misc] SourceDir`, into
  `DAT_0057b6b8`.
- `FUN_00453800` checks that `SourceDir + "Flight\Art\Terrain\Eur\gridtext.bin"` exists; if not, string 67 "Per
  piacere, inserisci il CD giusto e fai ripartire ProPilot." and exit.
- Data files are opened from the game folder first, then from `SourceDir + "Flight\"`.
- So no patch is needed: the game folder is `<dir>\Sierra.Inf` (`SourceDir=..\`) plus `<dir>\Flight\` with all of
  the CD's `Flight\`. `Flight.exe` must be started with `Flight\` as the current folder (a double click does that).
- Settings: `Flight.ini` next to the exe (`[Settings] MainX/MainY/MainW/MainH`, `MainDD` bit 0 = full screen),
  pilots in `PILOT\`, `joystick.ini`, `keyboard.ini`. Nothing in the registry or AppData.
- `FUN_00481350` checks a file of a CD; missing, it shows `INSERT_CD1` / `INSERT_CD2` (`FUN_00482010` /
  `FUN_004821d0`). Lessons ask for CD 2 with `train\f01.avi` (looked for in `Flight\train\` and `SourceDir\train\`).
- Help is WinHelp (`WinHelpA`, `Help\Popups.hlp`), which Windows 10/11 no longer have.

## Graphics

Surface manager `FUN_00478cd0` (ECX = mode): 0 = DirectDraw full screen, 1 = window (GDI DIB section,
`GFXCDSSurface`, g_cds.cpp), 3 = Direct3D (never used), 4 = none. The resolution is fixed:
`FUN_00479880(0x280, 0x1e0, 8)`, 640x480 in 256 colours.

- Window mode: `FUN_0043dc50` (CDS update) calls the pointer `DAT_0053d598`, a GDI `BitBlt` of the 640x480 8-bit DIB
  section (top-down) from a memory DC to the window DC. Window class "Flight", style 0x1028 (CS_OWNDC). About 1000
  blits a second, many of them partial.
- Main window: `FUN_004a8cc0`, `CreateWindowExA(0, "Flight", "Sierra ProPilot", 0xb0000, 0, 0, 640, 480)` with the
  menu `MAINPULLDOWN`; window procedure `LAB_004503b0`. Placement `FUN_0049f600` (forces 640x480), min/max
  `FUN_0049e640` (WM_GETMINMAXINFO), `FUN_0049e700` (WM_WINDOWPOSCHANGING), `FUN_0049fa10` (MoveWindow).
- Full screen ("A tutto schermo", command 677, Alt+Enter; also run at start when `MainDD=1` and on maximize):
  `FUN_0049ee60` hides `Shell_TrayWnd`, switches to mode 0 (DirectDraw, 640x480x8 display mode), maximizes, makes the
  window topmost, sets `DAT_005962dc = 1`. Back: `FUN_0049eff0`. With full screen on, `FUN_0049f110` calls
  `GFXDDSurface::makeGDIFrontPage` (`FUN_00429a90`) on the front surface, which crashes on a DIB section, and the
  paint code blits `DAT_00596314`. In full screen the menu shows when the mouse rests at the top (`DAT_00596310`).
- Dialogs are centred by `FUN_0046ff90` on the main window's client rect (`GetClientRect` + `ClientToScreen`).

## The port: dinput.dll

`Flight.exe` imports `DINPUT.dll` (only `DirectInputCreateA`), so our `dinput.dll` next to it is loaded before the
game starts; it forwards DirectInput to `System32\dinput.dll`. In window mode the game never loads `ddraw.dll`.

- `present.c`: IAT hooks catch the game's `BitBlt`s to its window and copy the DIB into a 640x480 BGRA frame
  (8-bit palette from `GetDIBColorTable`; `CreateDIBSection` is hooked to know which DIBs are top-down, since
  `GetObject` reports them with a positive height). A present thread shows the frame with Direct3D 11 (flip model,
  "sharp" shader: even pixels at any scale) or GDI `StretchDIBits`.
- The game sees a 640x480 client: `GetClientRect`, `ScreenToClient` / `ClientToScreen` and the mouse messages'
  coordinates (`PeekMessageA` / `GetMessageA`) are mapped. `FUN_0046ff90` gets the picture's real size instead, so
  dialogs sit in its middle.
- We place the window: the game's `MoveWindow`, `SetWindowPos`, `SetWindowLongA` (styles), `SetWindowPlacement`
  on it are ignored; `FindWindowA("Shell_TrayWnd")` returns NULL. Window mode: the largest whole multiple of
  640x480 that fits the work area (or `window_scale`), resizable. Full screen: borderless `WS_POPUP` over the
  monitor, menu bar kept, picture 4:3 in the middle.
- `game.c`: `FUN_0049ee60` starts with `jmp 0x49eff0` (bytes checked first): the game never leaves its window mode.
  Command 677 and `SC_MAXIMIZE` are taken in our subclass and switch our full screen; the state is written to
  `ProPilotRevived.ini` `[display] fullscreen`.
- `files.c` (log level 2 and 3): files the game opens or cannot find.

## Testing

`tools\run_test.ps1` (see its header): `-Test "8:OK 10:CMD=677 12:CLICK=86,457"` (seconds from the window's
creation; clicks in 640x480 coordinates; actions in `wrapper\src\input.c`). A lesson video:
`-Test "8:OK 14:CMD=104 17:LBSEL=1799,0 19:OK"`. `-Shots n` (game frames to `game\Flight\shots\`), `-Windows n`
(PrintWindow captures to `scratch\windows\`), `-Level n`. `tools\run_raw.ps1` runs the game without the port.
Verified on Windows 11 (RTX 5070 Ti, 3440x1440): start, pilot dialog, cockpit, external view, GPS map, ATC dialog,
panel clicks (battery switch), full screen on and off, dialogs centred in both modes, lesson videos (F01, f99).
