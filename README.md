Neo-Pool SMS (TSS Studios)
==========================

Neo-Pool for the Sega Master System, ported from Neo-Pool MD v1.1.0, with online play through the Neo-Pool-MD
Wi-Fi adapter (Pico 2 W) in controller port 2.

Version 0.2.1. Runs on a Master System, or on a Mega Drive in Master System mode.

What's in it
------------
- Game modes: **English 8-ball, 9-ball, 3-ball, cut-throat and killer**, using the Mega Drive game's own rules and
  physics code
- CPU players at four levels (BEGINNER, EASY, NORMAL, PRO), from 0 to 4 people (0 = CPU demo)
- **PLAY ONLINE**: two Master Systems, each with an adapter, play through the link page's room
- Ten new PSG songs (one on the title, nine rotating in game), plus sound effects
- Not in this version (as agreed): saves, mini games, tournaments

Controls (2-button pad + PAUSE on the console), as the Mega Drive game's
---------------------------------------------------------------------------
| When | Control | Action |
|---|---|---|
| Aiming | LEFT / RIGHT | Turn (faster when held) |
| | UP / DOWN | Power, 64 steps (faster when held); every shot starts at 25% |
| | 1 | FINE AIM: LEFT / RIGHT now turn in 1/16384-turn steps |
| | 1 again | Play the shot |
| | Tap 2 | Leave fine aim, or aim at the next ball |
| | Hold 2 | The shot menu (below); let go of 2 to close it |
| Shot menu (2 held) | LEFT | English: the pad moves the cue's tip on the ball (the dot on the cue ball, bottom right) |
| | RIGHT | Cue height: UP / DOWN, level to ^4 (shown beside POWER). With side on, the cue ball curls towards the side struck and the guide bends to show it |
| | UP / DOWN | Spare, for later menus |
| Ball in hand | Pad | Move the cue ball (hold 2 = faster) |
| | 1 | Place it |
| Any time | PAUSE | Resume / music on-off / quit |
| End of a game | 1 / 2 | Play again / menu |

Balls at rest are drawn into the background rather than as sprites, so the rack and a busy table no longer
flicker (the Master System shows at most 8 sprites on a line). Only moving balls, the cue ball and the guide
are sprites.

Playing online
--------------
1. Each player needs an [MD-Link](https://github.com/theSEGAshop/MD-Link) adapter in **port 2**. Make its file
   on the [Neo-Pool MS Link page](https://thesegashop.github.io/Neo-Pool-MS/) (it serves MD-Link's newest firmware,
   the same one every game uses), then pair it there.
2. Both open **PLAY ONLINE**. One chooses **HOST A GAME**, the other **JOIN A GAME**.
3. The bottom line shows the adapter: *NO ADAPTER ANSWERING*, *NO WI-FI YET*,
   *WI-FI OK: PAIR ON THE MS PAGE*, *WAITING FOR THE OTHER ADAPTER*,
   *OTHER ADAPTER FOUND: HOST+JOIN?* and finally *LINKED TO THE OTHER CONSOLE*.
4. The host picks the game (LEFT/RIGHT); both press **1** when ready. The game starts on both.

Online games are always Master System against Master System. Both consoles must run the same ROM, since the
game checks a build id. Cut-throat online gives the host a CPU in the third seat.

The online page
---------------
`site/` holds **Neo-Pool MS Link**, the Master System's own link page. It has the lobby, pairing,
adapter settings and an emulator window, so browser players can join too. See `site/README.md`.

How the online link works
-------------------------
A Master System can't drive the controller port's data lines. It can only set TR and TH, so the Mega Drive game's
cable protocol can't run on it. Neo-Pool SMS instead uses the transaction scheme the Master System Media Centre
proved on hardware (`npsm_proto.h` in [MD-Link](https://github.com/theSEGAshop/MD-Link)):
- the console clocks 64 bits out on TH with TR
- the adapter answers in nibbles on D0-D3

On top of that sit two byte streams, kept in step with U/D bits as MDMC v3 does. They carry the Mega Drive game's
own link packets. The lobby and lockstep (`core/net.c`) are the Mega Drive game's, unchanged.

On the adapter, the same sniff that spots MSMC's hello spots `NPSM` and starts `npsm_core1`. That routine passes
the packets to the other adapter through the room, as `D` frames, like the Mega Drive bridge does.

Technical notes
---------------
- **Physics**: the Mega Drive game's fixed-point physics, rules and CPU code, compiled with SDCC.
  - Every `int` is made `int32_t`, so it behaves as on the 68000.
  - The hot loops (moving, sorting, pair sweep, edge sweep) and the 16x16 multiply / 32/16 divide are Z80
    assembly (`core/z80phys.s`, `core/z80math.s`). They give exactly the C's results.
  - The number of substeps follows the fastest ball (1, 2 or 4 a frame, so a ball never moves more than about 3
    units in one). Without that, a break was 13x too slow. As a result, the Master System physics is its own and
    doesn't match the Mega Drive's bit for bit, which is why online is Master System only.
- **Checks**: `test/run_bench.sh` checks the Z80 physics against a PC build of the same code. `test/run_cg.sh`
  plays CPU v CPU games in all five modes on the Z80 and on the PC and compares every shot. All match.
- **SDCC 4.2 bug**: its signed 16x16->32 multiply gives wrong results for large products, so `muls16` works on
  magnitudes instead.
- **Memory map**: code bank 0 holds the maths, the sound driver and the adapter link. Code banks 1-13 hold the
  physics, rules + aim, the CPU (split in 4), the modes (split in 3), the menus, the game screen, the online screen
  and `net.c`. Data banks 16-17 (slot 2) hold the graphics and music. `tools/split_c.py` splits the big C files
  into 16 KB banks.
- **CPU timing**: a shot plays at roughly 1/2-1/3 of the Mega Drive's speed. The CPU's test shot is skipped at
  BEGINNER and cut to 120 frames elsewhere.

Building
--------
You need SDCC 4.2+, devkitSMS (SMSlib.lib, SMSlib.h, crt0_sms.rel, PSGlib.h and makesms in `build/`), and Python 3
with Pillow. The link protocol (`adapter/npsm_proto.h`) comes from MD-Link, the adapter's only home; copy it in once:
`git clone --depth 1 https://github.com/theSEGAshop/MD-Link ../md-link && sh ../md-link/tools/install.sh adapter`
(`adapter/` is in `.gitignore`). Then run `tools/build.sh` to get `out/neopool_sms.sms`. `.github/workflows/sms.yml` builds the ROM on
GitHub.

Testing: `tools/smsrun.c` is a headless Genesis Plus GX runner with scripted pads, screenshots, a profiler and WAV
capture. `tools/smsnet.c` is a virtual adapter: two runners joined by a socket play an online game.

Music: `tools/gen_music.py` writes the songs. `--previews DIR` renders them to WAV through a PSG model.
