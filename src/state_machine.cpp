#include "state_machine.h"

extern uint8_t collected_data[64];
extern SensorData g_sensor;
extern Decision d;
extern uint16_t current_x10;
extern bool tx_done;
extern bool g_neh_ok;
extern SchedCtx g_sched;

#define HIST_SAVE_PERIOD_S  21600  // H[] flash writes at most every 6 h


StateMachine::StateMachine() : currentState(STATE_INIT), tx_start_time(0) {
  pmic_ptr = nullptr;
  sensor_ptr = nullptr;
  lora_ptr = nullptr;
  
  // Initialize last_decision to safe defaults
  last_decision.send = true;
  last_decision.sleep_s = 1200;  // 20 phút
  last_decision.state = 0;
  last_current_x10 = 0;
  last_hist_save_s = 0;
  join_wait = false;
  sleeping = false;
  sleep_deadline_ms = 0;
  cycle_count = 0;
}

void StateMachine::init(NEH7100 *pmic, SensorManager *sensor, LoRaWAN *lora) {
  pmic_ptr = pmic;
  sensor_ptr = sensor;
  lora_ptr = lora;
  currentState = STATE_INIT;
  Serial.println("[SM] State Machine initialized");
}

void StateMachine::update() {
  switch (currentState) {
    case STATE_INIT:
      handleStateInit();
      break;
    case STATE_COLLECT_DECIDE:
      handleStateCollectDecide();
      break;
    case STATE_TRANSMIT:
      handleStateTransmit();
      break;
    case STATE_SLEEP:
      handleStateSleep();
      break;
    default:
      transitionTo(STATE_INIT);
      break;
  }
}

void StateMachine::handleStateInit() {
  // Config window after reset: stay awake so ATC+ commands are answered
  if (cfgAwake()) {
    delay(10);
    return;
  }
  // Init → collect & decide
  Serial.println("[SM] Initialization complete, starting data collection");
  Serial.flush();
  transitionTo(STATE_COLLECT_DECIDE);
}

void StateMachine::handleStateCollectDecide() {
  // ============ THU THẬP DỮ LIỆU ============
  sensor_ptr->SensorWake();
  // I_h: mean of 3 NEH7100 reads
  uint32_t ih_sum = 0;
  uint8_t ih_n = 0;
  bool last_ok = false;
  for (int i = 0; i < 3; i++) {
    if (i) delay(20);
    last_ok = pmic_ptr->readAll();
    if (last_ok) { ih_sum += pmic_ptr->getCurrent_uA_x10(); ih_n++; }
  }
  g_neh_ok = ih_n > 0;
  last_current_x10 = ih_n ? ih_sum / ih_n : 0;
  if (last_ok) {  // reg[] is only complete after a successful read
    pmic_ptr->ensureConfig();
    pmic_ptr->updateFrequency(last_current_x10);
  } else {
    Serial.println("[SM] NEH7100 read failed");
  }
  
  last_sensor = sensor_ptr->read();
  
  Serial.print("[SM] Sensor - Vbat: ");
  Serial.print(last_sensor.vbat, 3);
  Serial.print("V, Current: ");
  Serial.print(last_current_x10);
  // Raw NEH7100 regs from the last read: 0x08 flags (b4 OVP, b3 LVD, b2 SDF, b1 OCF, b0 Chip_OK), 0x09 I_RANGE, 0x0A I_MEASURE
  Serial.printf(", NEH 08/09/0A: %02X/%02X/%02X\r\n", pmic_ptr->reg[0x08], pmic_ptr->reg[0x09], pmic_ptr->reg[0x0A]);
  Serial.flush();
  
  // ============ ĐƯA RA QUYẾT ĐỊNH ============
  SchedMeas meas = { uptimeS(), (uint16_t)(last_sensor.vbat * 1000 + 0.5f), last_current_x10, g_neh_ok };
  last_decision = scheduler_decide(&g_cfg, &meas, &g_sched);
  if (meas.uptime_s - last_hist_save_s >= HIST_SAVE_PERIOD_S) {
    last_hist_save_s = meas.uptime_s;
    Serial.printf("[HIST] save %s\r\n", histSave(meas.uptime_s) ? "OK" : "FAIL");
  }
  if (g_cfg.debug) last_decision.sleep_s = 30;
  
  Serial.print("[SM] Decision - State: ");
  Serial.print(last_decision.state);
  Serial.print(", Send: ");
  Serial.print(last_decision.send ? "YES" : "NO");
  Serial.print(", Sleep: ");
  Serial.print(last_decision.sleep_s);
  Serial.print(", P_in: ");
  Serial.print(g_sched.p_in_uW, 1);
  Serial.print(" uW, P_hat: ");
  Serial.print(g_sched.p_hat_uW, 1);
  Serial.print(" uW, k_cal: ");
  Serial.println(g_sched.k_cal, 3);
  if (g_cfg.lograte && ++cycle_count % g_cfg.lograte == 0) {
    // LOG,uptime_s,mode,state,send,V_mV,Ih_x10,lux,T_next_s
    Serial.printf("LOG,%lu,%u,%u,%u,%u,%u,%u,%lu\r\n", (unsigned long)meas.uptime_s, g_cfg.mode,
                  last_decision.state, last_decision.send, meas.v_mV, meas.ih_x10,
                  (unsigned)last_sensor.lux, (unsigned long)last_decision.sleep_s);
  }
  Serial.flush();
  
  // Update global vars for LoRa
  g_sensor = last_sensor;
  d = last_decision;
  current_x10 = last_current_x10;
  
  // Collect→Decide → Transmit or Sleep
  if (!last_decision.send) {
    Serial.println("[SM] No transmission needed");
    transitionTo(STATE_SLEEP);
  } else {
    transitionTo(STATE_TRANSMIT);
  }
}

void StateMachine::handleStateTransmit() {
  // ============ TRạNG THÁI TRUYỀN ĐẦU TIÊN ============
  if (tx_start_time == 0) {
    if (lora_ptr->needsJoin()) {
      Serial.println("[SM] OTAA not joined, joining...");
      Serial.flush();
      join_wait = lora_ptr->startJoin();
      tx_start_time = millis();
      return;
    }
    // Lần đầu vào state này - khởi tạo transmit
    Serial.println("[SM] Starting transmission...");
    Serial.flush();
    
    tx_done = false;
    bool uplink_result = lora_ptr->uplink_routine();
    
    Serial.print("[SM] uplink_routine() = ");
    Serial.println(uplink_result ? "TRUE" : "FALSE");
    Serial.flush();
    
    if (!uplink_result) {
      // Transmit failed
      Serial.println("[SM] TX failed, going to sleep");
      Serial.flush();
      tx_start_time = 0;
      lora_ptr->processDownlink();  // a config downlink must not wait for a working uplink
      transitionTo(STATE_SLEEP);
      return;
    }
    
    // Transmit started - set timer
    Serial.println("[SM] TX requested, waiting for callback");
    Serial.flush();
    tx_start_time = millis();
  }
  
  // ============ CHỜ TX CALLBACK ============
  uint32_t elapsed = millis() - tx_start_time;

  // ============ CHỜ JOIN (OTAA) ============
  if (join_wait || lora_ptr->needsJoin()) {
    if (join_wait && !LoRaWAN::join_cb_done && elapsed < JOIN_TIMEOUT_MS) {
      delay(20);
      return;
    }
    join_wait = false;
    tx_start_time = 0;
    uint32_t retry_s = lora_ptr->joinFinished();
    if (retry_s) {
      Serial.printf("[SM] Join failed, retry in %lus\r\n", (unsigned long)retry_s);
      last_decision.sleep_s = retry_s;
      transitionTo(STATE_SLEEP);
    }
    return;  // joined: next update() sends the uplink
  }

  if (elapsed > 30000) {
    Serial.println("\r\n[SM ERROR] TX timeout > 30s\r\n");
    Serial.flush();
    tx_done = false;
    tx_start_time = 0;
    lora_ptr->processDownlink();
    transitionTo(STATE_SLEEP);
    return;
  }
  
  if (tx_done) {
    Serial.println("\r\n[SM SUCCESS] TX done, preparing to sleep\r\n");
    Serial.flush();
    tx_done = false;
    tx_start_time = 0;
    lora_ptr->processDownlink();
    // Answer a config downlink at once on the config port, then wait here for that TX as well
    if (lora_ptr->ack_pending && lora_ptr->sendAck()) {
      tx_start_time = millis();
      return;
    }
    transitionTo(STATE_SLEEP);
    return;
  }
  
  // Still waiting - poll often so we sleep soon after the callback
  delay(20);
}

void StateMachine::handleStateSleep() {
  if (!sleeping) {
    // Prepare for sleep
    Serial.println("[SM] Entering sleep mode");
    sensor_ptr->SensorSleep();
    Serial.printf("Try sleep %lus..\r\n", (unsigned long)last_decision.sleep_s);
    Serial.flush();  // Đợi serial ghi xong
    sleep_deadline_ms = millis() + last_decision.sleep_s * 1000;
    sleeping = true;
  }
  // A downlink can also arrive after an uplink RUI3 sends by itself (MAC answers, FPending):
  // apply it now; its answer goes out after the next data uplink
  lora_ptr->processDownlink();

  int32_t left_ms = (int32_t)(sleep_deadline_ms - millis());
  if (left_ms <= 0) {
    sleeping = false;
    transitionTo(STATE_COLLECT_DECIDE);
    return;
  }
  if (cfgAwake()) {  // an ATC+ command arrived: stay responsive until the window closes
    delay(10);
    return;
  }
  // UART RX and LoRa events wake sleep.all() early; the next update() sleeps the rest
  api.system.sleep.all((uint32_t)left_ms);
}

void StateMachine::transitionTo(SystemState newState) {
  if (newState != currentState) {
    printStateChange(currentState, newState);
    currentState = newState;
  }
}

void StateMachine::printStateChange(SystemState oldState, SystemState newState) {
  Serial.print("[SM] ");
  
  const char* oldName = "";
  const char* newName = "";
  
  switch (oldState) {
    case STATE_INIT: oldName = "INIT"; break;
    case STATE_COLLECT_DECIDE: oldName = "COLLECT_DECIDE"; break;
    case STATE_TRANSMIT: oldName = "TRANSMIT"; break;
    case STATE_SLEEP: oldName = "SLEEP"; break;
  }
  
  switch (newState) {
    case STATE_INIT: newName = "INIT"; break;
    case STATE_COLLECT_DECIDE: newName = "COLLECT_DECIDE"; break;
    case STATE_TRANSMIT: newName = "TRANSMIT"; break;
    case STATE_SLEEP: newName = "SLEEP"; break;
  }
  
  Serial.print(oldName);
  Serial.print(" → ");
  Serial.println(newName);
  Serial.flush();
}
