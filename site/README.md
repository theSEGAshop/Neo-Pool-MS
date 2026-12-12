Neo-Pool MS Link (TSS Studios)
==============================

The web page for playing Neo-Pool SMS online. It is a copy of Neo-Pool MD's link page, re-themed for the
Master System, and works the same way:

- **Your name, the lobby and pairing.** Two players find each other and pair. The pairing is signed, so
  nobody else can join in or change a move.
- **Adapter settings.** Set up the Pico adapter: Wi-Fi, firmware file and Wi-Fi updates. The adapter
  identity is shared with the MD page, so one adapter works on both.
- **An emulator window.** Pick "This browser" and the game runs in the page. Browser players and Master
  System players play each other the same way.

The page has its own lobby, separate from the Mega Drive one. Online games are always Master System
against Master System, because the SMS physics run variable substeps.

## One adapter firmware for everything

The adapter lives in [MD-Link](https://github.com/theSEGAshop/MD-Link), shared by every game that uses it. The
workflow puts MD-Link's newest firmware next to the page (`npl_adapter.uf2` for the Pico 2 W,
`npl_adapter_picow.uf2` for the Pico W), and runs daily to pick up new builds. The one firmware runs Neo-Pool MD's
LINK PLAY, MDMC and MSMC radio, and Neo-Pool SMS online, chosen by whatever is in the port when the console starts.

## What's in here

| | |
|---|---|
| `web/index.html` | the page (made by `tools/make_page.py`; don't edit it by hand) |
| `web/nps_emu.js`, `web/nps_emu.wasm` | the browser emulator and its loader |
| `web/neopool_sms.sms` | the game, a copy of `out/neopool_sms.sms` |
| `tools/make_page.py`, `make_page_ui.py` | make the page from Neo-Pool MD's `adapter/web/neopool_link.html` |
| `emu/` | the emulator: [Genesis Plus GX](https://github.com/ekeeke/Genesis-Plus-GX) in Master System mode, with a virtual adapter in port 2 (`smsadapter.c`) |
| `adapter/` | not in the repository: MD-Link's code, copied in for the emulator (`npsm.c`, `bridge.c`, `chan.c`, `link/link.c`, the same files as the Pico's) |
| `tests/` | `emu_sms_test.c`: two native emulators play online. `wasm_test.mjs`: the same with the WebAssembly build in Node |

## Building

To build the page:

    python3 site/tools/make_page.py path/to/Neo-Pool-MD/adapter/web/neopool_link.html site/web/index.html

Run it again after the MD page changes and the lobby, pairing and adapter fixes come over. If an edit
no longer fits, it stops and names the edit.

To build the emulator, copy MD-Link in first (`adapter/` is in `.gitignore`):

    git clone --depth 1 https://github.com/theSEGAshop/MD-Link ../md-link && sh ../md-link/tools/install.sh site/adapter

then:

    sh site/emu/build_wasm.sh          # plain clang: apt install clang lld wasi-libc libclang-rt-18-dev-wasm32
    sh site/emu/build.sh native        # a shared library for tests/emu_sms_test.c

The emulator scripts clone Genesis Plus GX at a fixed commit and apply `gpgx_link.patch`.

The workflow (`.github/workflows/sms.yml`) builds the ROM and the emulator. On `main` it publishes the
page to GitHub Pages, with that ROM next to it.

## Things to know

- Keep the game's tab in front while playing. Browsers pause pages in the background.
- Sound starts with "Switch on", because browsers only allow sound after a click.
- Keys: arrows = D-pad, Z = button 1, X = button 2, Enter = PAUSE. A game controller works too.

## Genesis Plus GX's licence

Genesis Plus GX is (c) Charles MacDonald and Eke-Eke. Its licence allows non-commercial use only. The
browser version may not be sold. A changed version must come with its complete source. This folder,
plus the Genesis Plus GX commit named in `emu/build_wasm.sh`, is that source.
