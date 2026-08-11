// Config.h
#ifndef CONFIG_H
#define CONFIG_H

// #define DEVICE_ID 1101002609120099

// Define feature flags as constants
#define USE_TLM     0    // or 0 to disable
#define USE_iBeacon 0    // or 0 to disable
#define USE_KBeacon 1    // or 0 to disable

#define MAX_READINGS 10

int MQTT_PUBLISH_INTERVAL = 5 * 60 * 1000;

#define MAX_SENSORS 20
int DEACTIVATE_TIMEOUT = 5 * 60 * 1000;  // 5 minutes in milliseconds (5 * 60 * 1000)

int PRINT_INTERVAL = 6 * 60 * 1000;


#endif
