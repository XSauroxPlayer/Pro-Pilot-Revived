# Pro Pilot Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![The Cessna 172's cockpit, scaled 2x](docs/screenshot.png)

**Pro Pilot** (Sierra, 1998), the civil flight simulator, in its Italian edition "ProPilot Europa", running on
Windows 10 and 11 from a folder: no installation, no CD. The game draws at 640x480 in 256 colours, in a 640x480
window or by switching the screen to that display mode. This project gives it a `dinput.dll` that scales the
picture to the size of your monitor with the graphics card, in a window or in full screen, without changing the
display mode.

The game itself is unchanged on disk. The fix is a DLL next to `Flight.exe` and a settings file; Windows loads the DLL
with the game, so you start the game as always.

## Play

1. Download `ProPilot-Revived.zip` from the [Releases](../../releases) page and unzip it.
2. Run `Pro Pilot\Flight\Flight.exe`.

The game opens in a window as large as your screen allows (1280x960 on a 1440p monitor, at whole multiples of
640x480 so the pixels stay even). **Alt+Enter** (or Visuali > A tutto schermo) switches to full screen: the picture
fills the monitor's height, in 4:3, with the menu bar on top. The choice is kept for the next start. The window can
also be resized with the mouse.

The first time, the game asks for a pilot name. The game is in Italian; `Per partire.txt`, `ATC.txt` and
`Liste di controllo.txt` in the `Pro Pilot` folder are the CD's guides.

The **flight lessons** (Modalità > Lezioni di volo) are 31 videos from the second CD, in `Flight\train\`. The Italian
CD 2 could not be found, so they come from the US one: lesson list and descriptions are in Italian, the videos speak
English. Not available: the **Help** menu uses WinHelp, which Windows 10 and 11 no longer have.

## What it fixes

- **No CD.** The installer copied part of the game and left the rest on the CD, which the game looked for through
  `Sierra.Inf`. The release holds the whole game, and its `Sierra.Inf` points to the release folder itself.
- **High resolution.** The 640x480 picture is scaled by the graphics card (Direct3D 11), with a "sharp" filter that
  keeps the pixels even at any size; mouse clicks on the panels are mapped back to the game's coordinates.
- **Full screen.** The game's own full screen switched the monitor to 640x480 in 256 colours with DirectDraw, and
  hid the taskbar. It now stays in its window mode and the port fills the monitor with a borderless window.
- **Dialogs** are centred on the enlarged picture.

## Settings

`ProPilotRevived.ini`, next to `Flight.exe`:

| Key | Values (default first) | Effect |
| --- | --- | --- |
| `fullscreen` | `0`, `1` | start in full screen; Alt+Enter changes it and saves it |
| `window_scale` | `auto`, `2`, `2.5`, ... | window size in multiples of 640x480; auto = the largest whole multiple that fits |
| `filter` | `sharp`, `smooth`, `nearest` | scaling: even crisp pixels, bilinear, plain enlargement |
| `renderer` | `gpu`, `gdi` | Direct3D 11, or GDI if the graphics card gives trouble |
| `log` (`[debug]`) | `1`, `0`, `2`, `3` | `ProPilotRevived.log`: 0 none, 1 problems, 2 also files not found, 3 everything |

The game's own settings (graphics detail, sound, controls) are changed from its Opzioni menu and kept in
`Flight.ini`, `joystick.ini` and `keyboard.ini`; the pilots are in `PILOT\`.

## Building

Needs Python 3 (with Pillow and `capstone` for the test tools only), 7-Zip and Visual Studio 2022 with C++. The game
is not in this repository: `tools\build.py` takes the Italian CD 1 image (`.nrg` or `.iso`, its `Flight.exe` has MD5
`f545b57c633484b71c81ff056c7da3c8`) or a folder with the CD's files, and copies `Flight\` and the guides with 7-Zip.
The lesson videos come from CD 2 of any edition (`Train\`, e.g. the US disc, 253 MB); without it the game asks for
CD 2 when the lessons are opened. Images left in the project folder are recognised by their content; otherwise give
them with `-Src` / `-Cd2` (`--src` / `--cd2` for `build.py`).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 -Src "path\to\Sierra Pro Pilot.nrg" -Cd2 "path\to\CD2.iso"
```

It runs `build.bat` (the DLL) and `tools\build.py` (the game folder), then writes `dist\Pro Pilot\` and
`dist\ProPilot-Revived.zip`. For development, `python tools\build.py --src ...` makes `game\` and `build.bat` puts
the DLL in `game\Flight\`.

| Path | Contents |
| --- | --- |
| `wrapper\src\` | the `dinput.dll` sources (C): `present.c` scaling and window, `game.c` the patch, `input.c` test input, `files.c` file log |
| `wrapper\ProPilotRevived.ini` | the default settings |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` (automated test runs), `run_raw.ps1` (the game without the port), `disasm.py`, `fn.py`, `xref.py`, `ghidra\` export script |
| `NOTES.md` | how the game and the port work, and the findings behind each fix |

## Testing

`tools\run_test.ps1` starts the game in `game\Flight\`, runs a script of menu commands, dialog buttons and clicks
(seconds from the window's creation, clicks in 640x480 coordinates), closes it and prints the log:

```
powershell -File tools/run_test.ps1 -Seconds 24 -Shots 3 -Windows 3 -Test "6:CMD=677 12:CLICK=86,457 18:CMD=677"
```

| Variable | Effect |
| --- | --- |
| `PP_LOG_LEVEL=n` | log level, overrides `[debug] log` |
| `PP_LOG=path` | log file instead of `ProPilotRevived.log` |
| `PP_TEST=...` | the test script (see `wrapper\src\input.c`) |
| `PP_SHOTS=n` | save the game's frame every n seconds in `shots\` |

## License

The code in this repository is under the [MIT License](LICENSE). Pro Pilot and its data belong to their rights
holders.

## Support

This project is free. If it is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).
