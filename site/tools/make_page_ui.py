# make_page_ui.py - the UI script's edits for Neo-Pool MS Link (run by make_page.py, which defines s, rep, cut).

# the lobby's own topics: reading them
rep('if (parts[2] === "lobby" && parts.length === 4) {', 'if (parts[2] === LOBBY && parts.length === 4) {')
rep('} else if (parts[2] === "inbox" && parts[3] === this.uid) {', '} else if (parts[2] === INBOX && parts[3] === this.uid) {')

# storage: the adapter's identity, key, Wi-Fi settings and pairing are shared with Neo-Pool MD Link (the same
# adapter); "how you play", the sound and the game file are this page's own
rep('''  var store = { get: function (k, d) { try { var v = localStorage.getItem("npl." + k); return v === null ? d : v; } catch (e) { return d; } },
                set: function (k, v) { try { localStorage.setItem("npl." + k, v); } catch (e) {} } };''',
'''  var OWN = { playon: 1, mute: 1 };          /* this page's own settings; the rest (the adapter, its key, Wi-Fi) are Neo-Pool MD Link's too */
  function skey(k) { return (OWN[k] ? "npms." : "npl.") + k; }
  var store = { get: function (k, d) { try { var v = localStorage.getItem(skey(k)); return v === null ? d : v; } catch (e) { return d; } },
                set: function (k, v) { try { localStorage.setItem(skey(k), v); } catch (e) {} } };''')

# words in the UI
rep('    busy: "Your adapter is paired or its Mega Drive is on LINK PLAY. End the pairing (step 2) and leave the LINK PLAY screen, then try again.",',
    '    busy: "Your adapter is paired or its console is on PLAY ONLINE. End the pairing (step 2) and leave the PLAY ONLINE screen, then try again.",')
rep('''(mode === "web" ? "In the game below: Options > LINK PLAY. " : "On your Mega Drive: Options > LINK PLAY. ") +
        "One of you picks HOST, the other JOIN. " +''',
'''(mode === "web" ? "In the game below: PLAY ONLINE. " : "On your Master System: PLAY ONLINE. ") +
        "One of you picks HOST A GAME, the other JOIN A GAME. " +''')
rep('(pl.kind === "web" ? "browser" : "Mega Drive")', '(pl.kind === "web" ? "browser" : "Master System")')

# no rewards (no saves on the Master System)
cut('  /* ---- step 3: rewards ---- */', '  window.addEventListener("pagehide"')
rep('window.addEventListener("pagehide", function () { if (lobby) lobby.stop(); if (gift) gift.stop(); Emu.adapterOff(); Emu.saveSram(); });',
    'window.addEventListener("pagehide", function () { if (lobby) lobby.stop(); Emu.adapterOff(); });')

# ---------------------------------------------------------------- the game in the browser: the Master System
rep('''  /* ---- the game in the browser: Genesis Plus GX (npl_emu.js / .wasm, adapter/emu) with the link adapter in''',
    '''  /* ---- the game in the browser: Genesis Plus GX in Master System mode (nps_emu.js / .wasm, emu/) with the Neo-Pool adapter in''')
rep('var KEYS = { ArrowUp: 0x01, ArrowDown: 0x02, ArrowLeft: 0x04, ArrowRight: 0x08, KeyX: 0x10, KeyC: 0x20, KeyZ: 0x40, Enter: 0x80 };',
    'var KEYS = { ArrowUp: 0x01, ArrowDown: 0x02, ArrowLeft: 0x04, ArrowRight: 0x08, KeyZ: 0x10, KeyX: 0x20, Enter: 0x80, Space: 0x80 };   /* emu_sms.c: 1, 2, PAUSE */')
rep('st === 3 ? "Linked" : st === 2 ? "Both adapters there: Options > LINK PLAY" : st === 1 ? "Paired: waiting for the other player" : "Paired";',
    'st === 3 ? "Linked" : st === 2 ? "Both adapters there: PLAY ONLINE, one HOST and one JOIN" : st === 1 ? "Paired: waiting for the other player" : "Paired";')
rep('var rq = indexedDB.open("neopool-link", 1);', 'var rq = indexedDB.open("neopool-ms-link", 1);')
rep('''       public; until then GitHub says no and the page moves on), the neopool.bin next to this page, then the''',
    '''       public; until then GitHub says no and the page moves on), the neopool_sms.sms next to this page, then the''')
rep('''      { url: "https://raw.githubusercontent.com/theSEGAshop/Neo-Pool-MD/main/adapter/web/neopool.bin", name: "the newest build on GitHub" },
      { url: "neopool.bin", name: "neopool.bin next to this page" }''',
'''      { url: "https://raw.githubusercontent.com/theSEGAshop/Neo-Pool-MS/main/site/web/neopool_sms.sms", name: "the newest build on GitHub" },
      { url: "neopool_sms.sms", name: "neopool_sms.sms next to this page" }''')
rep('''      if (!loading) loading = script("npl_emu.js").then(function () { return window.NplEmu(); }, function () {
        loading = null; throw new Error("Couldn't load the emulator (npl_emu.js next to this page).");''',
'''      if (!loading) loading = script("nps_emu.js").then(function () { return window.NpsEmu(); }, function () {
        loading = null; throw new Error("Couldn't load the emulator (nps_emu.js next to this page).");''')
rep('if (!data) { note("Choose the game file (neopool.bin) with \\u201cGame file\\u201d below."); return; }',
    'if (!data) { note("Choose the game file (neopool_sms.sms) with \\u201cGame file\\u201d below."); return; }')
rep('''if (!ok) { note("That file isn't a Mega Drive game."); return; }''', '''if (!ok) { note("That file isn't a Master System game."); return; }''')
# no save memory to keep
a = s.index('        var size = m._emu_sram_size(), saved = store.get("sram", "");')
b = s.index('        mod = m;', a)
s = s[:a] + s[b:]
rep('"Neither GitHub nor this page had neopool.bin, so this is', '"Neither GitHub nor this page had neopool_sms.sms, so this is')
a = s.index('    function saveSram() {')
b = s.index('    function readPads() {', a)
s = s[:a] + s[b:]
rep('        if (frames % 300 === 0) saveSram();\n', '')
rep('document.addEventListener("visibilitychange", function () { if (document.hidden) saveSram(); else last = performance.now(); });',
    'document.addEventListener("visibilitychange", function () { if (!document.hidden) last = performance.now(); });')
rep('return { adapterOn: adapterOn, adapterOff: adapterOff, saveSram: saveSram };', 'return { adapterOn: adapterOn, adapterOff: adapterOff };')
# a pad: d-pad, button 1 (A / Cross), button 2 (B / Circle), PAUSE (Start)
rep('if (bt(2)) b |= 0x40; if (bt(0)) b |= 0x10; if (bt(1)) b |= 0x20; if (bt(9)) b |= 0x80;',
    'if (bt(0) || bt(2)) b |= 0x10; if (bt(1) || bt(3)) b |= 0x20; if (bt(9) || bt(8)) b |= 0x80;')
