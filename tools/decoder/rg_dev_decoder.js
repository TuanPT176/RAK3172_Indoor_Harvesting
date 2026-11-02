// Uplink formatter for rg-dev-XX, copied from TTN app raingaugetest20
function decodeUplink(input) {
    var bytes = input.bytes;

    if (bytes.length !== 8) {
        return {
            errors: [
                "Expected 8 bytes, received " + bytes.length
            ]
        };
    }

    var buffer = new Uint8Array(bytes).buffer;
    var view = new DataView(buffer);

    // Decode float32 Little-endian
    var temperature = view.getFloat32(0, true);
    var humidity = view.getFloat32(4, true);

    return {
        data: {
            temperature: Number(temperature.toFixed(2)),
            humidity: Number(humidity.toFixed(2))
        }
    };
}
