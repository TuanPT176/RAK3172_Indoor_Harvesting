// node tools/decoder/test_decoder.js
const assert = require("assert");
const { decodeUplink } = require("./ttn_decoder_v2.js");
// mode 1 state 9, -5.25 C, 55 %, 3.215 V, 40.0 uA, 512 lx, 900 s, 12.3 uW, 47 %
const bytes = [2, 0x19, 0xFD, 0xF3, 55, 0x0C, 0x8F, 0x01, 0x90, 0x02, 0x00, 0x03, 0x84, 0x00, 0x7B, 47];
const d = decodeUplink({ bytes, fPort: 2 }).data;
assert.deepStrictEqual(d, { version: 2, mode: 1, state: 9, temperature_c: -5.25, humidity_pct: 55,
  vcap_v: 3.215, ih_ua: 40, lux: 512, t_next_s: 900, p_in_uw: 12.3, e_store_pct: 47 });
assert.ok(decodeUplink({ bytes: [1, 2, 3], fPort: 2 }).errors);
console.log("test_decoder: OK");
