#include "LoRaWAN.h"
#include "config_cli.h"

extern bool tx_done;
extern SchedCtx g_sched;

volatile bool LoRaWAN::join_cb_done = false;
static char dl_buf[256];
static volatile bool dl_pending = false;
static char ack_buf[24];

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
  const char *bad = cfgApplyText(dl_buf);
  if (bad) snprintf(ack_buf, sizeof ack_buf, "ERR %s", bad);
  else strcpy(ack_buf, "OK");
  ack_pending = true;
  dl_pending = false;
}

bool LoRaWAN::sendAck() {
  ack_pending = false;
  Serial.printf("[DL] ack: %s\r\n", ack_buf);
  return api.lorawan.send(strlen(ack_buf), (uint8_t *)ack_buf, g_cfg.fport_dl);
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

static void put16(uint8_t *p, uint16_t v) {
  p[0] = v >> 8;
  p[1] = v & 0xFF;
}

bool  LoRaWAN::uplink_routine(){
  /** Payload v2, 16 bytes big-endian (decoder: tools/decoder/ttn_decoder_v2.js) */
  const uint8_t data_len = 16;
  uint8_t *p = collected_data;
  uint16_t v_mV = (uint16_t)(g_sensor.vbat * 1000.0f + 0.5f);
  float e_pct = 100.0f * g_sched.e_store_uJ / g_sched.e_usable_uJ;

  p[0] = 2;
  p[1] = (uint8_t)((g_cfg.mode << 4) | (d.state & 0x0F));
  put16(p + 2, (uint16_t)g_sensor.temp);                         // int16, 0.01 °C
  p[4] = g_sensor.humi;                                          // %
  put16(p + 5, v_mV);                                            // mV
  put16(p + 7, current_x10);                                     // 0.1 uA
  put16(p + 9, (uint16_t)min(g_sensor.lux + 0.5f, 65535.0f));    // lux
  put16(p + 11, (uint16_t)min(d.sleep_s, (uint32_t)65535));      // T_next, s
  put16(p + 13, (uint16_t)min(g_sched.p_hat_uW * 10.0f + 0.5f, 65535.0f));  // P_hat_in, 0.1 uW
  p[15] = (uint8_t)min(e_pct, 255.0f);                           // E_store/E_usable, % (>100 above V_full)

  Serial.println("Data Packet:");
  for (int i = 0; i < data_len; i++)
  {
    Serial.printf("0x%02X ", collected_data[i]);
  }
  Serial.println("");

  // RUI3 sends an empty frame when the payload does not fit the DR, so ADR backoff to DR2 would stop data silently
  uint8_t dr = api.lorawan.dr.get();
  if (dr < LW_MIN_DR && api.lorawan.dr.set(LW_MIN_DR))
    Serial.printf("[LW] DR%u cannot carry %u B, DR%u set\r\n", dr, data_len, LW_MIN_DR);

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
