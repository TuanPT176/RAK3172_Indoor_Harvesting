const assert = require('assert');
// Run: node test_nodered_link_rx.js
const src = require('./nodered_link_rx.json').find(n => n.id === 'link_rx_fn').func;
const store = {};
const context = { get: k => store[k], set: (k, v) => { store[k] = v; } };
const run = payload => new Function('msg', 'context', src)({ payload }, context);

const cs = { deduplicationId: 'd1', time: '2026-11-06T06:39:36.227Z', deviceInfo: { devEui: 'ac1f09fffe1e4505', deviceName: 'rak3172-harves-5' },
  devAddr: '012ddc8c', fCnt: 15, txInfo: { modulation: { lora: { spreadingFactor: 7 } } },
  rxInfo: [{ gatewayId: '7276ff000b031afe', rssi: -90, snr: 7.5 }, { gatewayId: 'aa', rssi: -110 }] };
let out = run(cs).payload;
assert.strictEqual(out.length, 2);
assert.deepStrictEqual(out[0], [{ fcnt: 15, dr: 5, rssi: -90, snr: 7.5, time: Date.parse(cs.time) }, { device_eui: 'rak3172-harves-5', gateway: '7276ff000b031afe' }]);
assert.strictEqual(out[1][0].snr, 0);
assert.strictEqual(run(cs), null, 'duplicate dropped');
assert.strictEqual(run({ ...cs, deduplicationId: 'd2', fCnt: undefined, dr: 2 }).payload[0][0].fcnt, 0);

const ttn = { end_device_ids: { device_id: 'rg-dev-01' }, received_at: '2026-11-06T06:00:00Z',
  uplink_message: { f_cnt: 7, settings: { data_rate: { lora: { spreading_factor: 10 } } },
    rx_metadata: [{ gateway_ids: { gateway_id: 'kerlink-wirnet-uit-02', eui: '7276FF000B031AFE' }, rssi: -100, snr: -3 }, { gateway_ids: { gateway_id: 'packetbroker' }, channel_rssi: -105 }] } };
out = run(ttn).payload;
assert.deepStrictEqual(out[0], [{ fcnt: 7, dr: 2, rssi: -100, snr: -3, time: Date.parse(ttn.received_at) }, { device_eui: 'rg-dev-01', gateway: '7276ff000b031afe' }]);
assert.strictEqual(out[1][1].gateway, 'packetbroker');
assert.strictEqual(out[1][0].rssi, -105);
assert.strictEqual(run({ foo: 1 }), null);
assert.strictEqual(run({ ...ttn, uplink_message: { rx_metadata: [] } }), null);
console.log('ok');
