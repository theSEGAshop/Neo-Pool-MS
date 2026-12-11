#!/usr/bin/env python3
"""make_page.py - makes Neo-Pool MS Link (web/index.html) from Neo-Pool MD's link page.

    python3 tools/make_page.py path/to/Neo-Pool-MD/adapter/web/neopool_link.html web/index.html

The Master System page is the Mega Drive page with its theme, words and game changed. The lobby, the
pairing and its security, the adapter file, Wi-Fi updates and the message server code are the same, so
running this again after the MD page changes brings those changes over. Every edit is checked: if the MD page
has changed where an edit goes, this stops and names it."""
import sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src, encoding='utf-8').read()

def rep(a, b, count=1):
    global s
    if a not in s:
        raise SystemExit('make_page: the MD page has changed here, update this edit:\n' + a[:200])
    s = s.replace(a, b, count)

def cut(start, end):
    global s
    a = s.index(start); b = s.index(end, a)
    s = s[:a] + s[b:]

# ---------------------------------------------------------------- theme: the Master System (black, red, grid)
rep('<title>Neo-Pool Link</title>', '<title>Neo-Pool MS Link</title>')
rep('''  --felt: #0D3A2B; --felt-lit: #145A41; --rail: #4A2616; --rail-lit: #6B3A22;
  --chalk: #5BA6E0; --ivory: #F2ECDD; --ivory-dim: #BFB8A6; --one: #F4B400; --three: #C8102E;''',
'''  --felt: #0D3A2B; --felt-lit: #145A41; --rail: #0B0B0D; --rail-lit: #1C1C21;
  --chalk: #FF4D6A; --ivory: #F4F4F2; --ivory-dim: #B9B9BE; --one: #E4002B; --three: #FF5A36;
  --sms-red: #E4002B; --sms-grid: rgba(255,255,255,.045);''')
rep('''  background:
    repeating-linear-gradient(92deg, rgba(0,0,0,.10) 0 2px, transparent 2px 9px),
    linear-gradient(180deg, var(--rail-lit), var(--rail));''',
'''  background:
    repeating-linear-gradient(0deg, var(--sms-grid) 0 1px, transparent 1px 14px),
    repeating-linear-gradient(90deg, var(--sms-grid) 0 1px, transparent 1px 14px),
    linear-gradient(180deg, var(--rail-lit), var(--rail));''')
rep('''.frame {
  max-width: 1180px; margin: 0 auto; border-radius: 22px; overflow: hidden;
  background: radial-gradient(ellipse at 60% 40%, var(--felt-lit), var(--felt) 70%);''',
'''.frame {
  max-width: 1180px; margin: 0 auto; border-radius: 10px; overflow: hidden; border-top: 10px solid var(--sms-red);
  background: repeating-linear-gradient(0deg, rgba(255,255,255,.03) 0 1px, transparent 1px 6px), linear-gradient(180deg, #19191E, #0E0E11 60%);''')
rep('h1 span.md { color: var(--chalk); }',
'''h1 span.md { color: var(--sms-red); font-style: italic; }
h1 .stripe { display: block; height: 4px; margin-top: 10px; background: linear-gradient(90deg, var(--sms-red) 0 60%, transparent 60%); }''')
rep('''button { font: 600 16px var(--head); letter-spacing: .02em; padding: 10px 16px; border-radius: 999px; border: 0; cursor: pointer;
  color: #1b1405; background: var(--one); box-shadow: 0 2px 0 rgba(0,0,0,.35); }''',
'''button { font: 600 16px var(--head); letter-spacing: .02em; padding: 10px 16px; border-radius: 6px; border: 0; cursor: pointer;
  color: #fff; background: var(--one); box-shadow: 0 2px 0 rgba(0,0,0,.5); }''')
rep('.setup { background: rgba(0,0,0,.22); border-radius: 14px; padding: 20px; }',
    '.setup { background: rgba(255,255,255,.04); border-radius: 8px; padding: 20px; box-shadow: inset 0 0 0 1px rgba(255,255,255,.08); }')
rep('h2 .num.two { background: #1F4FA5; color: var(--ivory); }', 'h2 .num.two { background: var(--sms-red); color: #fff; }')
rep('.playon input:checked + span { background: var(--one); color: #1b1405; box-shadow: none; }',
    '.playon input:checked + span { background: var(--one); color: #fff; box-shadow: none; }')
rep('.playon input:checked + span small { color: #4a3a10; }', '.playon input:checked + span small { color: #ffd6dc; }')
rep('''.tv { position: relative; background: #050806; border-radius: 18px; padding: 14px; box-shadow: inset 0 0 0 3px #222, 0 8px 22px rgba(0,0,0,.45);''',
'''.tv { position: relative; background: #050505; border-radius: 10px; padding: 14px; box-shadow: inset 0 0 0 3px #222, 0 8px 22px rgba(0,0,0,.45); border-top: 6px solid var(--sms-red);''')
rep('.tv canvas { width: min(100%, 800px); aspect-ratio: 4 / 3;', '.tv canvas { width: min(100%, 768px); aspect-ratio: 4 / 3;')

# ---------------------------------------------------------------- words: Master System
rep('''      <h1>Neo-Pool <span class="md">MD</span> Link</h1>
      <div class="byline">Play Neo-Pool on two Mega Drives over the internet, by TSS Studios</div>''',
'''      <h1>Neo-Pool <span class="md">MS</span> Link<span class="stripe"></span></h1>
      <div class="byline">Play Neo-Pool on two Master Systems over the internet, by TSS Studios</div>''')
rep('<label><input type="radio" name="playon" value="md" id="pMd" checked><span>Mega Drive<small>with a Pico adapter</small></span></label>',
    '<label><input type="radio" name="playon" value="md" id="pMd" checked><span>Master System<small>with a Pico adapter in port 2</small></span></label>')
rep('''        <p class="quiet">Neo-Pool runs in this page, with a link adapter built in. Players on a Mega Drive and players in a browser can play each other.</p>
        <table class="keys" aria-label="Controls">
          <tr><th>D-pad</th><td>arrow keys</td></tr>
          <tr><th>A B C</th><td>Z X C</td></tr>
          <tr><th>Start</th><td>Enter</td></tr>
        </table>''',
'''        <p class="quiet">Neo-Pool SMS runs in this page, with a Neo-Pool adapter built into port 2. Players on a Master System and players in a browser can play each other.</p>
        <table class="keys" aria-label="Controls">
          <tr><th>D-pad</th><td>arrow keys</td></tr>
          <tr><th>Button 1</th><td>Z</td></tr>
          <tr><th>Button 2</th><td>X</td></tr>
          <tr><th>Pause</th><td>Enter</td></tr>
        </table>''')
rep('''      <p class="quiet">Set up your Pico once. Your Wi-Fi password goes into the adapter's file only: it is not stored here or sent anywhere.</p>''',
'''      <p class="quiet">Set up your Pico once. Your Wi-Fi password goes into the adapter's file only: it is not stored here or sent anywhere.</p>
      <p class="quiet">One adapter does it all: the same firmware plays Neo-Pool on the Master System and the Mega Drive and the Media Centres' radio. If yours is already set up on Neo-Pool MD Link, it's ready here too once it has this firmware (make the file again, or update it over Wi-Fi).</p>''')
rep("<p>Its light then shows how it's doing: a blink every 2 seconds means it's ready, and you can pair it here.</p>",
    "<p>Its light then shows how it's doing: a blink every 2 seconds means it's ready, and you can pair it here. It goes in the Master System's <b>control port 2</b> (a Mega Drive in Master System mode works too).</p>")
rep("so it can stay plugged into the Mega Drive.", "so it can stay plugged into the console.")
# no rewards on the Master System (no saves)
cut('    <section class="rewards" aria-labelledby="h-rewards">', '    <section class="screen" id="screenSec"')
rep('<label class="plain small rom">Game file<input id="fRom" type="file" accept=".bin,.md,.gen"></label>',
    '<label class="plain small rom">Game file<input id="fRom" type="file" accept=".sms"></label>')
rep('<canvas id="emuCanvas" width="320" height="224"></canvas>', '<canvas id="emuCanvas" width="256" height="192"></canvas>')
rep('<footer>Players and moves pass through', '<footer>On a Mega Drive? <a href="https://thesegashop.github.io/Neo-Pool-MD/">Neo-Pool MD Link</a>.<br>\n    Players and moves pass through')
rep('<script src="npl_items.js"></script>\n', '')

# ---------------------------------------------------------------- the lobby: its own topics (adapters' topics stay shared)
rep('  var PREFIX = "neopoolmd/v1/";',
'''  var PREFIX = "neopoolmd/v1/";              /* the adapters' topics: the same server, firmware and adapters as Neo-Pool MD */
  var LOBBY = "lobbyms", INBOX = "inboxms";   /* the Master System's own lobby (Neo-Pool MD's: lobby/, inbox/) */''')
rep('m.subscribe(self.t("lobby/+"));', 'm.subscribe(self.t(LOBBY + "/+"));')
rep('m.subscribe(self.t("inbox/" + self.uid));', 'm.subscribe(self.t(INBOX + "/" + self.uid));')
s = s.replace('this.t("lobby/" + this.uid)', 'this.t(LOBBY + "/" + this.uid)')
rep('this.m.publish(this.t("inbox/" + uid), JSON.stringify(msg), false);', 'this.m.publish(this.t(INBOX + "/" + uid), JSON.stringify(msg), false);')

# ---------------------------------------------------------------- the rest is applied by make_page_ui (the UI script)
exec(open(__file__.replace('make_page.py', 'make_page_ui.py')).read())
open(dst, 'w', encoding='utf-8').write(s)
print('made', dst, len(s), 'bytes')
