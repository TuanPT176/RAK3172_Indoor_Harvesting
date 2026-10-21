#ifndef config_h
#define config_h
#define DEBUG_MODE 0  // Set to 1 to enable debug mode (sleepTime = 30s)


// Pins
#define VBAT_PIN PA15

// NEH7100
#define NEH7100_ADDR 0x3C
#define REG_COUNT 11

// LoRa
#define ABP_PERIOD   (15000)
// #define ABP_PERIOD   (300000)
// #define ABP_PERIOD   (900000)
// #define ABP_PERIOD   (1800000)
// #define RAIN_STOP_TIME   (6000)
/*************************************

   LoRaWAN band setting:
     RAK_REGION_EU433
     RAK_REGION_CN470
     RAK_REGION_RU864
     RAK_REGION_IN865
     RAK_REGION_EU868
     RAK_REGION_US915
     RAK_REGION_AU915
     RAK_REGION_KR920
     RAK_REGION_AS923-1
     RAK_REGION_AS923-2

 *************************************/

#define ABP_BAND     (9)
// //Rain Gauge 2

// //Rain Gauge 3

// //Rain Gauge 4

// //RAK3172 Harvesting 1

// RAK Harvest 2

// // RAK Harvest 3

#endif
