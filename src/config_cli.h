#ifndef config_cli_h
#define config_cli_h

#include <Arduino.h>
#include "app_config.h"

#define CFG_WINDOW_MS  60000  // stay awake this long after reset / after any ATC+ command

extern uint32_t g_awake_until_ms;

void cfgLoad();                 // flash -> g_cfg, defaults if version/CRC/range is wrong
bool cfgSave();                 // g_cfg -> flash
void cliRegister();             // register all ATC+ commands
const char *cfgApplyText(char *txt);  // downlink "MODE=1;DR=5;SAVE": NULL if all OK, else first failing item
bool cfgAwake();                // true while the config window is open
void histLoad();                // flash -> g_sched H[], k_cal, slot phase (if N matches)
bool histSave(uint32_t uptime_s);
uint32_t uptimeS();              // seconds since boot, wrap-free

#endif
