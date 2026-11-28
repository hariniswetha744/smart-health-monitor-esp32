// Smart Health Monitoring System (ESP32)
// Heart rate and SpO2 (MAX30102) + body temperature (DS18B20), shown on a 16x2 I2C LCD and on
// a live web page that any phone on the same Wi-Fi can open. Buzzer alarm for abnormal vitals.
//
// Libraries (Arduino Library Manager):
//   "SparkFun MAX3010x Pulse and Proximity Sensor Library", "LiquidCrystal I2C" (Frank de Brabander),
//   "OneWire", "DallasTemperature". WiFi and WebServer come with the ESP32 core.
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <LiquidCrystal_I2C.h>
#include "MAX30105.h"
#include "config.h"
#include "vitals.h"

MAX30105 ppg;
LiquidCrystal_I2C lcd(LCD_I2C_ADDR, 16, 2);
OneWire oneWire(PIN_DS18B20);
DallasTemperature tempSensor(&oneWire);
WebServer server(80);

vitals::PpgProcessor proc;
vitals::VitalsClassifier classifier;
float hr = NAN, spo2 = NAN, tempC = NAN;
vitals::Level level = vitals::Level::NORMAL;
bool finger = false;

static String fmt(float v, int d) { return isnan(v) ? String("--") : String(v, d); }

// ---------- phone dashboard ----------
static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Health Monitor</title>
<style>body{font-family:sans-serif;margin:16px;background:#f5f7fa}h1{font-size:20px}
.c{background:#fff;border-radius:10px;padding:14px;margin:10px 0;box-shadow:0 1px 3px #0002}
.v{font-size:34px;font-weight:600}.u{color:#666}#lvl{padding:8px;border-radius:8px;font-weight:600}</style>
</head><body><h1>Smart Health Monitor</h1><div id="lvl">--</div>
<div class="c">Heart rate<div class="v"><span id="hr">--</span> <span class="u">bpm</span></div></div>
<div class="c">SpO&#8322;<div class="v"><span id="sp">--</span> <span class="u">%</span></div></div>
<div class="c">Temperature<div class="v"><span id="t">--</span> <span class="u">&deg;C</span></div></div>
<p class="u">Prototype for learning, not a medical device.</p>
<script>
const col={NORMAL:'#d4edda',WARNING:'#fff3cd',CRITICAL:'#f8d7da'};
async function tick(){try{const d=await (await fetch('/api')).json();
hr.textContent=d.hr;sp.textContent=d.spo2;t.textContent=d.temp;
lvl.textContent=d.finger?d.level:'Place finger on sensor';lvl.style.background=col[d.level]||'#eee';}catch(e){}}
setInterval(tick,1000);tick();</script></body></html>)HTML";

static void handleApi() {
  String j = String("{\"hr\":\"") + fmt(hr, 0) + "\",\"spo2\":\"" + fmt(spo2, 0) +
             "\",\"temp\":\"" + fmt(tempC, 1) + "\",\"finger\":" + (finger ? "true" : "false") +
             ",\"level\":\"" + vitals::levelName(level) + "\"}";
  server.send(200, "application/json", j);
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  Wire.begin(PIN_SDA, PIN_SCL);
  lcd.init();
  lcd.backlight();
  lcd.print("Health Monitor");

  if (!ppg.begin(Wire, I2C_SPEED_FAST)) {
    lcd.setCursor(0, 1);
    lcd.print("MAX30102 missing");
    Serial.println("MAX30102 not found - check wiring");
    while (true) delay(1000);
  }
  // LED power 0x1F, 4-sample average, red+IR mode, 400 Hz -> 100 Hz after averaging, 411 us, 4096 nA range
  ppg.setup(0x1F, 4, 2, 400, 411, 4096);

  tempSensor.begin();
  tempSensor.setWaitForConversion(false);  // non-blocking: conversion takes ~750 ms
  tempSensor.requestTemperatures();

  if (strlen(WIFI_SSID) > 0) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) delay(250);
    if (WiFi.status() == WL_CONNECTED) {
      server.on("/", [] { server.send_P(200, "text/html", PAGE); });
      server.on("/api", handleApi);
      server.begin();
      Serial.print("Phone dashboard: http://");
      Serial.println(WiFi.localIP());
      lcd.setCursor(0, 1);
      lcd.print(WiFi.localIP());
      delay(3000);
    } else {
      Serial.println("Wi-Fi not connected - LCD only");
    }
  }
}

void loop() {
  // 1. read every new MAX30102 sample. Samples arrive in bursts from the sensor's FIFO, so they
  //    are timestamped by count (exactly 100 samples/s = 10 ms each), not with millis().
  static uint32_t sampleIdx = 0;
  ppg.check();
  while (ppg.available()) {
    proc.feed(ppg.getFIFORed(), ppg.getFIFOIR(), 10 * ++sampleIdx);
    ppg.nextSample();
  }

  // 2. once per second: temperature, grading, LCD, alarm
  static uint32_t last = 0;
  if (millis() - last >= 1000) {
    last = millis();
    float t = tempSensor.getTempCByIndex(0);
    tempC = (t == DEVICE_DISCONNECTED_C) ? NAN : t + TEMP_OFFSET_C;
    tempSensor.requestTemperatures();  // start the next conversion

    finger = proc.fingerPresent();
    hr = proc.heartRate();
    spo2 = proc.spo2();
    level = classifier.update(hr, spo2, tempC);

    lcd.clear();
    lcd.setCursor(0, 0);
    if (!finger) lcd.print("Place finger...");
    else lcd.print("HR:" + fmt(hr, 0) + " SpO2:" + fmt(spo2, 0) + "%");
    lcd.setCursor(0, 1);
    lcd.print("T:" + fmt(tempC, 1) + "C " + vitals::levelName(level));

    digitalWrite(PIN_LED, level != vitals::Level::NORMAL);
    // buzzer: short beep each second on WARNING, continuous on CRITICAL
    if (level == vitals::Level::CRITICAL) digitalWrite(PIN_BUZZER, HIGH);
    else if (level == vitals::Level::WARNING) { digitalWrite(PIN_BUZZER, HIGH); delay(80); digitalWrite(PIN_BUZZER, LOW); }
    else digitalWrite(PIN_BUZZER, LOW);

    Serial.printf("finger %d | HR %s | SpO2 %s | T %s | %s\n", finger, fmt(hr, 0).c_str(),
                  fmt(spo2, 0).c_str(), fmt(tempC, 1).c_str(), vitals::levelName(level));
  }
  server.handleClient();
}
