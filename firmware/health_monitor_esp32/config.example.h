// Copy to config.h and edit. config.h is git-ignored so your Wi-Fi password stays private.
#pragma once

// Wi-Fi for the phone dashboard (leave WIFI_SSID "" to run without Wi-Fi, LCD only)
#define WIFI_SSID     ""
#define WIFI_PASSWORD ""

// Pins (ESP32 DevKit V1)
#define PIN_SDA      21   // I2C: MAX30102 and LCD share the bus
#define PIN_SCL      22
#define PIN_DS18B20  4    // 4.7 kOhm pull-up to 3.3 V
#define PIN_BUZZER   25
#define PIN_LED      2

#define LCD_I2C_ADDR 0x27 // try 0x3F if the display stays blank
#define TEMP_OFFSET_C 0.0f // calibrate against a clinical thermometer
