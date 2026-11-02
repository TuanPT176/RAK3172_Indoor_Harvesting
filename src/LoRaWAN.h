#ifndef LoRaWAN_h
#define LoRaWAN_h

#include <Arduino.h>
#include "config.h"
#include "sensor_manager.h"
#include "scheduler.h"

#define JOIN_BACKOFF_MIN_S  30
#define JOIN_BACKOFF_MAX_S  1800
#define JOIN_TIMEOUT_MS     30000
// Smallest AS923 DR that carries the 16-byte payload with dwell time on (DR2 carries 11 B)
#define LW_MIN_DR           3

extern SensorData g_sensor;
extern uint8_t collected_data[64];
extern uint16_t current_x10;
extern Decision d;

class LoRaWAN {
public:
  void begin();             // only reads/prints the AT-configured LoRaWAN settings
  bool needsJoin();         // OTAA and not joined yet
  bool startJoin();
  uint32_t joinFinished();  // 0 if joined, else seconds to wait before retrying (doubles each failure)
  bool uplink_routine();
  void processDownlink();   // apply a pending config downlink (call outside callbacks)
  bool sendAck();           // send "OK" / "ERR <item>" for the last config downlink on fport_dl
  bool ack_pending = false;
  static void recvCallback(SERVICE_LORA_RECEIVE_T * data);
  static void sendCallback(int32_t status);
  static void joinCallback(int32_t status);

  uint32_t join_backoff_s = JOIN_BACKOFF_MIN_S;
  static volatile bool join_cb_done;
};

#endif
