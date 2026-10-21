#include "LoRaWAN.h"
#include "config_cli.h"

extern bool tx_done;

volatile bool LoRaWAN::join_cb_done = false;
static char dl_buf[256];
static volatile bool dl_pending = false;

void LoRaWAN::recvCallback(SERVICE_LORA_RECEIVE_T * data)
{
  if (data->BufferSize > 0) {
    Serial.printf("Something received on port %u: ", data->Port);
    for (int i = 0; i < data->BufferSize; i++) {
      Serial.printf("%02x", data->Buffer[i]);
    }
    Serial.print("\r\n");
    if (data->Port == g_cfg.fport_dl && !dl_pending) {
      uint8_t n = min((int)data->BufferSize, (int)sizeof dl_buf - 1);
      memcpy(dl_buf, data->Buffer, n);
      dl_buf[n] = 0;
      dl_pending = true;
    }
  }
}

void LoRaWAN::processDownlink() {
  if (!dl_pending) return;
  Serial.printf("[DL] config: %s\r\n", dl_buf);
  cfgApplyText(dl_buf);
  dl_pending = false;
}

void LoRaWAN::sendCallback(int32_t status)
{
  if (status == RAK_LORAMAC_STATUS_OK) {
    Serial.println("Successfully sent");
  } else {
    Serial.println("Sending failed");
  }
  tx_done = true;
}

void LoRaWAN::joinCallback(int32_t status)
{
  Serial.printf("Join callback, status %ld\r\n", (long)status);
  join_cb_done = true;
}

void LoRaWAN::begin() {
  bool otaa = api.lorawan.njm.get();
  Serial.printf("NJM=%s band=%u DR=%u ADR=%u TXP=%u class=%u\r\n", otaa ? "OTAA" : "ABP",
                (unsigned)api.lorawan.band.get(), api.lorawan.dr.get(), api.lorawan.adr.get(),
                api.lorawan.txp.get(), api.lorawan.deviceClass.get());
  Serial.printf("Duty cycle is %s\r\n", api.lorawan.dcs.get()? "ON" : "OFF");	// Check Duty Cycle status
  Serial.printf("Packet is %s\r\n", api.lorawan.cfm.get()? "CONFIRMED" : "UNCONFIRMED");	// Check Confirm status
  uint8_t id[8] = { 0 };
  if (otaa) {
    api.lorawan.deui.get(id, 8);
    Serial.printf("DevEUI is %02X%02X%02X%02X%02X%02X%02X%02X\r\n", id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7]);
  } else {
    api.lorawan.daddr.get(id, 4);
    Serial.printf("Device Address is %02X%02X%02X%02X\r\n", id[0], id[1], id[2], id[3]);	// Check Device Address
  }
  Serial.println("");
  api.lorawan.registerRecvCallback(recvCallback);
  api.lorawan.registerSendCallback(sendCallback);
  api.lorawan.registerJoinCallback(joinCallback);
}

bool LoRaWAN::needsJoin() {
  return api.lorawan.njm.get() && !api.lorawan.njs.get();
}

bool LoRaWAN::startJoin() {
  join_cb_done = false;
  // No-arg join keeps the AT+JOIN parameters stored by the user
  return api.lorawan.join();
}

uint32_t LoRaWAN::joinFinished() {
  if (api.lorawan.njs.get()) {
    join_backoff_s = JOIN_BACKOFF_MIN_S;
    return 0;
  }
  uint32_t wait = join_backoff_s;
  join_backoff_s = min(join_backoff_s * 2, (uint32_t)JOIN_BACKOFF_MAX_S);
  return wait;
}

bool  LoRaWAN::uplink_routine(){
  /** Payload of Uplink */
  uint8_t data_len = 0;
  collected_data[data_len++] = (uint8_t)g_sensor.temp >> 8;
  collected_data[data_len++] = (uint8_t)(g_sensor.temp / 10) & 0xFF;
  
  collected_data[data_len++] = (uint8_t)g_sensor.humi & 0xFF;

  uint16_t v_encoded = (uint16_t)(g_sensor.vbat * 1000.0 + 0.5);
  collected_data[data_len++] = (v_encoded >> 8) & 0xFF;
  collected_data[data_len++] = v_encoded & 0xFF;

  collected_data[data_len++] = (current_x10 >> 8) & 0xFF;
  collected_data[data_len++] = current_x10 & 0xFF;

  collected_data[data_len++] = (uint8_t)d.state & 0xFF;

  uint16_t lux_encoded = (uint16_t)(g_sensor.lux + 0.5);
  collected_data[data_len++] = (lux_encoded >> 8) & 0xFF;
  collected_data[data_len++] = lux_encoded & 0xFF;


  Serial.println("Data Packet:");
  for (int i = 0; i < data_len; i++)
  {
    Serial.printf("0x%02X ", collected_data[i]);
  }
  Serial.println("");

  /** Send the data package; confirm/retry come from AT+CFM / AT+RETY */
  if (api.lorawan.send(data_len, (uint8_t *)&collected_data, g_cfg.fport_up))
  {
    Serial.println("Sending is requested");
    return true;
  }
  else
  {
    Serial.println("Sending failed");
    return false;
  }
}
