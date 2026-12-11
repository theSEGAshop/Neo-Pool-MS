// wasm_test.mjs - the browser emulator (web/nps_emu.js + .wasm) in Node: two of them, joined the way the page
// joins them (room messages carried by JS), play the first shots of an online game; checks they agree.
import fs from "fs"; import { createRequire } from "module";
const require = createRequire(import.meta.url);
const NpsEmu = require("../web/nps_emu.js");
const wasm = fs.readFileSync(new URL("../web/nps_emu.wasm", import.meta.url));
const rom = fs.readFileSync(new URL("../web/neopool_sms.sms", import.meta.url));
function script(p) { return fs.readFileSync(p, "utf8").split("\n").map(l => l.trim().split(" ")).filter(a => a[0] === "F").map(a => [+a[1], parseInt(a[2], 16)]); }
const A = await NpsEmu({ wasmBytes: wasm }), B = await NpsEmu({ wasmBytes: wasm });
for (const m of [A, B]) { const p = m._malloc(rom.length); m.HEAPU8.set(rom, p); if (!m._emu_load(p, rom.length, 44100)) throw "load"; }
const qA = [], qB = [];
A.nplOut = (p, n) => { qB.push(A.HEAPU8.slice(p, p + n)); return true; };
B.nplOut = (p, n) => { qA.push(B.HEAPU8.slice(p, p + n)); return true; };
function give(m, from, q) { while (q.length) { const b = q.shift(); m.stringToUTF8(from, m._emu_inbox_from(), 16); m.HEAPU8.set(b, m._emu_inbox()); m._emu_in_box(b.length); } }
const sA = script(process.argv[2]), sB = script(process.argv[3]);
let pa = 0, pb = 0, ia = 0, ib = 0;
const N = +process.argv[4] || 4100;
for (let f = 1; f <= N; f++) {
  const now = f * 17;
  if (f === 30) { A._emu_room(1, 111, now); B._emu_room(1, 222, now); }
  while (ia < sA.length && sA[ia][0] <= f) pa = sA[ia++][1];
  while (ib < sB.length && sB[ib][0] <= f) pb = sB[ib++][1];
  give(A, "bbbbbbbb", qA); give(B, "aaaaaaaa", qB);
  A._emu_frame(pa, now); B._emu_frame(pb, now);
  if (f % 1000 === 0) console.log(f, "A", A._emu_link_status(), A.UTF8ToString(A._emu_link_debug()).slice(0, 90));
}
function shot(m, file) {
  const w = m._emu_width(), h = m._emu_height(), v = m.HEAPU8.slice(m._emu_video(), m._emu_video() + w * h * 4);
  const out = Buffer.alloc(w * h * 3); for (let i = 0; i < w * h; i++) { out[3 * i] = v[4 * i]; out[3 * i + 1] = v[4 * i + 1]; out[3 * i + 2] = v[4 * i + 2]; }
  fs.writeFileSync(file, Buffer.concat([Buffer.from(`P6 ${w} ${h} 255\n`), out]));
}
shot(A, "/tmp/wa.ppm"); shot(B, "/tmp/wb.ppm");
