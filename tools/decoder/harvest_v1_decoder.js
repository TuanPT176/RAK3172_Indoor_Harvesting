// Uplink formatter for the old harvest firmware and raingauge(-2..-4), copied from TTN app raingaugetest
function decodeUplink(input) {
  var bytes = input.bytes;

  // Temperature (2 bytes)
  var temp_raw = (bytes[0] << 8) | bytes[1];
  var temperature = temp_raw ;

  // Humidity (1 byte)
  var humidity = bytes[2];

  // Supercap voltage (2 bytes)
  var v_raw = (bytes[3] << 8) | bytes[4];
  var voltage = v_raw / 1000.0;

  var current_uA = ((bytes[5] << 8) | bytes[6]) / 10.0

  var lux = ((bytes[8] << 8) | bytes[9]);

  var state = bytes[7];
  return {
    data: {
      temperature: temperature,
      humidity: humidity,
      voltage: voltage,
      current_uA: current_uA,
      lux: lux,
      state: state
    }
  };
}
