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

`web/npl_adapter.uf2` (Pico 2 W) and `web/npl_adapter_picow.uf2` (Pico W) are the combined firmware. It
runs all of these, chosen by what's in the port when the console starts:
- the Mega Drive game's link
- MDMC and MSMC radio
- Neo-Pool SMS online

That combined firmware's source is the Neo-Pool-MD adapter with `adapter/firmware/adapter_npsm.patch`
(at the top of this repository) applied.

## What's in here

| | |
|---|---|
| `web/index.html` | the page (made by `tools/make_page.py`; don't edit it by hand) |
| `web/nps_emu.js`, `web/nps_emu.wasm` | the browser emulator and its loader |
| `web/neopool_sms.sms` | the game, a copy of `out/neopool_sms.sms` |
| `tools/make_page.py`, `make_page_ui.py` | make the page from Neo-Pool MD's `adapter/web/neopool_link.html` |
| `emu/` | the emulator: [Genesis Plus GX](https://github.com/ekeeke/Genesis-Plus-GX) in Master System mode, with a virtual adapter in port 2 (`smsadapter.c`) |
| `adapter/`, `src/` | the adapter code that the virtual adapter runs (the same files as the Pico's: `npsm.c`, `bridge.c`, `chan.c`, `link.c`) |
| `tests/` | `emu_sms_test.c`: two native emulators play online. `wasm_test.mjs`: the same with the WebAssembly build in Node |

## Building

To build the page:

    python3 site/tools/make_page.py path/to/Neo-Pool-MD/adapter/web/neopool_link.html site/web/index.html

Run it again after the MD page changes and the lobby, pairing and adapter fixes come over. If an edit
no longer fits, it stops and names the edit.

To build the emulator:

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
