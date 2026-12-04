# Pro Pilot Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![La cabina del Cessna 172, ingrandita 2x](docs/screenshot.png)

**Pro Pilot** (Sierra, 1998), il simulatore di volo civile, nell'edizione italiana "ProPilot Europa", su Windows 10 e
11 da una cartella: niente installazione, niente CD. Il gioco disegna a 640x480 in 256 colori, in una finestra
640x480 o portando lo schermo a quella risoluzione. Questo progetto gli dà una `dinput.dll` che ingrandisce
l'immagine alla grandezza del monitor con la scheda video, in finestra o a schermo intero, senza cambiare la
risoluzione dello schermo.

Il gioco resta com'è sul disco. La correzione è una DLL accanto a `Flight.exe` e un file di impostazioni; Windows
carica la DLL insieme al gioco, che si avvia come sempre.

## Giocare

1. Scarica `ProPilot-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo.
2. Avvia `Pro Pilot\Flight\Flight.exe`.

Il gioco si apre in una finestra grande quanto lo schermo permette (1280x960 su un monitor 1440p, a multipli interi
di 640x480 perché i pixel restino uguali). **Alt+Invio** (o Visuali > A tutto schermo) passa a schermo intero:
l'immagine occupa l'altezza del monitor, in 4:3, con la barra dei menu in alto. La scelta resta per l'avvio
successivo. La finestra si può anche ridimensionare con il mouse.

La prima volta il gioco chiede il nome del pilota. `Per partire.txt`, `ATC.txt` e `Liste di controllo.txt` nella
cartella `Pro Pilot` sono le guide del CD.

Le **lezioni di volo** (Modalità > Lezioni di volo) sono 31 filmati del secondo CD, in `Flight\train\`. Il CD 2
italiano non si è trovato, quindi vengono da quello americano: elenco e descrizioni delle lezioni sono in italiano, i
filmati parlano inglese. Non disponibile: il menu **Guida** usa WinHelp, che Windows 10 e 11 non hanno più.

## Cosa corregge

- **Niente CD.** L'installazione copiava una parte del gioco e lasciava il resto sul CD, che il gioco cercava
  tramite `Sierra.Inf`. La release contiene tutto il gioco, e il suo `Sierra.Inf` punta alla cartella stessa.
- **Alta risoluzione.** L'immagine 640x480 è ingrandita dalla scheda video (Direct3D 11), con un filtro "sharp" che
  tiene i pixel uguali a qualsiasi grandezza; i clic del mouse sui pannelli tornano alle coordinate del gioco.
- **Schermo intero.** Lo schermo intero del gioco portava il monitor a 640x480 in 256 colori con DirectDraw e
  nascondeva la barra delle applicazioni. Ora il gioco resta nella sua modalità finestra e il port riempie il
  monitor con una finestra senza bordi.
- **Finestre di dialogo** centrate sull'immagine ingrandita.

## Impostazioni

`ProPilotRevived.ini`, accanto a `Flight.exe`:

| Chiave | Valori (predefinito per primo) | Effetto |
| --- | --- | --- |
| `fullscreen` | `0`, `1` | avvio a schermo intero; Alt+Invio lo cambia e lo salva |
| `window_scale` | `auto`, `2`, `2.5`, ... | grandezza della finestra in multipli di 640x480; auto = il multiplo intero più grande che ci sta |
| `filter` | `sharp`, `smooth`, `nearest` | ingrandimento: pixel netti e uguali, bilineare, ingrandimento semplice |
| `renderer` | `gpu`, `gdi` | Direct3D 11, o GDI se la scheda video dà problemi |
| `log` (`[debug]`) | `1`, `0`, `2`, `3` | `ProPilotRevived.log`: 0 niente, 1 problemi, 2 anche i file non trovati, 3 tutto |

Le impostazioni del gioco (dettaglio grafico, sonoro, comandi) si cambiano dal suo menu Opzioni e stanno in
`Flight.ini`, `joystick.ini` e `keyboard.ini`; i piloti sono in `PILOT\`.

## Compilare

Servono Python 3 (con Pillow e `capstone` solo per gli strumenti di test), 7-Zip e Visual Studio 2022 con il C++. Il
gioco non è in questo repository: `tools\build.py` prende l'immagine del CD 1 italiano (`.nrg` o `.iso`, il suo
`Flight.exe` ha MD5 `f545b57c633484b71c81ff056c7da3c8`) o una cartella con i file del CD, e copia `Flight\` e le
guide con 7-Zip. I filmati delle lezioni vengono dal CD 2 di qualsiasi edizione (`Train\`, per esempio quello
americano, 253 MB); senza, il gioco chiede il CD 2 quando si aprono le lezioni. Le immagini lasciate nella cartella
del progetto sono riconosciute dal contenuto; altrimenti si indicano con `-Src` / `-Cd2` (`--src` / `--cd2` per
`build.py`).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 -Src "percorso\di\Sierra Pro Pilot.nrg" -Cd2 "percorso\di\CD2.iso"
```

Esegue `build.bat` (la DLL) e `tools\build.py` (la cartella del gioco), poi scrive `dist\Pro Pilot\` e
`dist\ProPilot-Revived.zip`. Per lo sviluppo, `python tools\build.py --src ...` crea `game\` e `build.bat` mette la
DLL in `game\Flight\`.

| Percorso | Contenuto |
| --- | --- |
| `wrapper\src\` | i sorgenti della `dinput.dll` (C): `present.c` ingrandimento e finestra, `game.c` la patch, `input.c` input di test, `files.c` registro dei file |
| `wrapper\ProPilotRevived.ini` | le impostazioni predefinite |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` (prove automatiche), `run_raw.ps1` (il gioco senza il port), `disasm.py`, `fn.py`, `xref.py`, script di esportazione `ghidra\` |
| `NOTES.md` | come funzionano il gioco e il port, e le scoperte dietro ogni correzione (in inglese) |

## Prove

`tools\run_test.ps1` avvia il gioco in `game\Flight\`, esegue uno script di comandi di menu, pulsanti dei dialoghi e
clic (secondi dalla creazione della finestra, clic in coordinate 640x480), lo chiude e stampa il log:

```
powershell -File tools/run_test.ps1 -Seconds 24 -Shots 3 -Windows 3 -Test "6:CMD=677 12:CLICK=86,457 18:CMD=677"
```

| Variabile | Effetto |
| --- | --- |
| `PP_LOG_LEVEL=n` | livello del log, al posto di `[debug] log` |
| `PP_LOG=percorso` | file di log al posto di `ProPilotRevived.log` |
| `PP_TEST=...` | lo script di prova (vedi `wrapper\src\input.c`) |
| `PP_SHOTS=n` | salva l'immagine del gioco ogni n secondi in `shots\` |

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE). Pro Pilot e i suoi dati appartengono ai rispettivi
titolari dei diritti.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
