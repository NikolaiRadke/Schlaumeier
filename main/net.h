#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"

bool net_wifi_start(const char *ssid, const char *pass, int timeout_ms);
bool net_wifi_connected(void);
bool net_info(char *ip, int cap, int *rssi);   // false: nicht verbunden
void net_time_start(const char *tz);   // SNTP + Zeitzone
bool net_time_valid(void);

// RTC (PCF85063) - haelt die Uhrzeit, solange kein WLAN da ist
void rtc_clock_init(i2c_master_bus_handle_t bus);
void rtc_clock_load(void);
void rtc_clock_save(void);
