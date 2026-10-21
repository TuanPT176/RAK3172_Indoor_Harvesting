// TTN v3 uplink formatter for RAK3172_Indoor_Harvesting payload v2 (16 bytes, big-endian)
function decodeUplink(input) {
  var b = input.bytes;
  if (b.length !== 16 || b[0] !== 2) {
    return { errors: ["not payload v2 (len " + b.length + ", ver " + b[0] + ")"] };
  }
  function u16(i) { return (b[i] << 8) | b[i + 1]; }
  var t = u16(2);
  if (t & 0x8000) t -= 0x10000;
  return {
    data: {
      version: 2,
      mode: b[1] >> 4,           // 0 fixed, 1 threshold, 2 ENO-AP
      state: b[1] & 0x0F,        // MODE 2: 0-4, MODE 1: 8-13, MODE 0: 15
      temperature_c: t / 100,
      humidity_pct: b[4],
      vcap_v: u16(5) / 1000,
      ih_ua: u16(7) / 10,
      lux: u16(9),
      t_next_s: u16(11),
      p_in_uw: u16(13) / 10,
      e_store_pct: b[15]
    }
  };
}

if (typeof module !== "undefined") module.exports = { decodeUplink: decodeUplink };
