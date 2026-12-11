/* nps_emu.js - loads nps_emu.wasm (Neo-Pool SMS's browser emulator: Genesis Plus GX in Master System mode with
 * the Neo-Pool adapter in port 2; emu/build_wasm.sh) and gives the page the same shape of module Emscripten's
 * would: NpsEmu() -> Promise of { _emu_*, _malloc, _free, HEAPU8, HEAP16, stringToUTF8, nplOut }.
 * The emulator needs nothing from the system but memory, so its few WASI imports are stubs. */
(function (root) {
  "use strict";
  function NpsEmu(opts) {
    opts = opts || {};
    var url = opts.wasmUrl || "nps_emu.wasm", Module = {}, inst = null, mem = null;
    function heap8() { return new Uint8Array(mem.buffer); }
    var wasi = {
      fd_close: function () { return 8; }, fd_fdstat_get: function () { return 8; }, fd_fdstat_set_flags: function () { return 8; },
      fd_prestat_get: function () { return 8; }, fd_prestat_dir_name: function () { return 8; }, fd_read: function () { return 8; },
      fd_seek: function () { return 8; }, path_open: function () { return 44; },
      fd_write: function (fd, iovs, n, nw) {            /* stdout / stderr: to the console, a line at a time */
        var dv = new DataView(mem.buffer), t = 0, s = "";
        for (var i = 0; i < n; i++) { var p = dv.getUint32(iovs + 8 * i, true), l = dv.getUint32(iovs + 8 * i + 4, true); s += new TextDecoder().decode(heap8().subarray(p, p + l)); t += l; }
        if (s.trim() && typeof console !== "undefined") console.log("[emu] " + s.trim());
        dv.setUint32(nw, t, true); return 0;
      },
      proc_exit: function (c) { throw new Error("emulator exit " + c); }
    };
    var env = { npl_out: function (p, n) { return Module.nplOut ? (Module.nplOut(p, n) ? 1 : 0) : 0; } };
    var bytes = opts.wasmBytes ? Promise.resolve(opts.wasmBytes)
      : fetch(url, { cache: "no-cache" }).then(function (r) { if (!r.ok) throw new Error("Couldn't load " + url); return r.arrayBuffer(); });
    return bytes.then(function (b) { return WebAssembly.instantiate(b, { env: env, wasi_snapshot_preview1: wasi }); }).then(function (r) {
      inst = r.instance; mem = inst.exports.memory;
      if (inst.exports.__wasm_call_ctors) inst.exports.__wasm_call_ctors();
      Object.keys(inst.exports).forEach(function (k) { if (typeof inst.exports[k] === "function") Module["_" + k] = inst.exports[k]; });
      Object.defineProperty(Module, "HEAPU8", { get: function () { return new Uint8Array(mem.buffer); } });
      Object.defineProperty(Module, "HEAP16", { get: function () { return new Int16Array(mem.buffer); } });
      Module.stringToUTF8 = function (str, p, max) {
        var u = new TextEncoder().encode(String(str)), n = Math.min(u.length, max - 1), h = new Uint8Array(mem.buffer);
        h.set(u.subarray(0, n), p); h[p + n] = 0; return n;
      };
      Module.UTF8ToString = function (p) { var h = new Uint8Array(mem.buffer), e = p; while (h[e]) e++; return new TextDecoder().decode(h.subarray(p, e)); };
      return Module;
    });
  }
  root.NpsEmu = NpsEmu;
  if (typeof module !== "undefined") module.exports = NpsEmu;
})(typeof window !== "undefined" ? window : globalThis);
