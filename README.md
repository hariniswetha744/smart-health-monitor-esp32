# Smart Health Monitoring System (ESP32)

Measures **heart rate, blood oxygen (SpO₂) and body temperature**. Readings appear on a 16×2 LCD and, as an advanced feature, on a **live web page that any phone on the same Wi-Fi can open**, with no app or cloud account. A buzzer sounds when the vitals are abnormal.

> Prototype for education and research. It is **not a medical device** and is not calibrated for clinical use.

## How it works

```mermaid
flowchart LR
    A[MAX30102<br/>red + IR light, 100 samples/s] --> P[Pulse processing<br/>heart rate + SpO2]
    B[DS18B20<br/>body temperature] --> C
    P --> C{Alarm grading<br/>NORMAL / WARNING / CRITICAL}
    C --> L[16x2 LCD]
    C --> W[Phone web page<br/>http://ESP32-IP]
    C --> Z[Buzzer + LED]
```

### Signal processing (in `vitals.h`)
The MAX30102 shines red and infrared light into the fingertip and measures how much returns. Each heartbeat briefly increases the blood volume, and with it the light absorbed, which produces a small pulse (AC) on top of a large steady level (DC).

1. **DC removal:** a slow moving average tracks the steady level; subtracting it leaves the pulse.
2. **Smoothing:** a 4-sample moving average removes high-frequency noise.
3. **Beat detection:** a peak above an adaptive threshold (half the recent pulse height) counts as a beat. A refractory period of 300 ms, or 60% of the current beat interval if longer, stops the **dicrotic notch** (a second, smaller bump in each pulse) being counted as an extra beat.
4. **Heart rate:** the average of the last 4 beat-to-beat intervals; intervals outside 30–220 bpm are rejected.
5. **SpO₂ by ratio of ratios:** oxygenated blood absorbs less red light than deoxygenated blood.
   - R = (AC_red / DC_red) / (AC_IR / DC_IR), then SpO₂ ≈ 110 − 25·R.
   - This is a common empirical approximation; medical devices use a calibrated curve.

### Alarm levels (in `vitals.h`, editable)
| Vital | WARNING | CRITICAL |
|---|---|---|
| Heart rate | < 50 or > 120 bpm | < 40 or > 150 bpm |
| SpO₂ | < 94% | < 90% |
| Temperature | ≥ 37.5 °C | ≥ 39.0 °C or < 35.0 °C |

A level must hold for **3 consecutive readings** before it is shown, so one bad reading doesn't sound the alarm. WARNING gives a short beep every second; CRITICAL gives a continuous tone.

## Testing
`test/test_vitals.cpp` feeds the processor **synthetic pulse signals with a known heart rate and SpO₂**: a realistic pulse shape with a dicrotic notch, baseline wander from breathing, and noise.

| Test | Result |
|---|---|
| Heart rate 40–180 bpm, clean and noisy | all within ±3 bpm |
| SpO₂ 85–100% | all within ±2% |
| Stress test: 20 noise seeds × 8 heart rates × 2 SpO₂ levels | 320/320 within tolerance (worst errors 2.2 bpm, 1.4%) |
| No finger, finger removed, start-up settling, alarm persistence | pass |

The tests found a real bug during development: at 45 bpm the first version counted the dicrotic notch as a beat and read 60 bpm. The adaptive refractory period above fixed it.

Run the tests on a PC (no hardware needed):
```
cd test
g++ -std=c++17 -Wall -Wextra -I../firmware/health_monitor_esp32 test_vitals.cpp -o test_vitals
./test_vitals
```

## Hardware
| Part | Notes |
|---|---|
| ESP32 DevKit V1 | controller and Wi-Fi |
| MAX30102 module | heart rate and SpO₂ (I2C) |
| DS18B20 (waterproof probe) | body temperature (1-Wire, 4.7 kΩ pull-up) |
| 16×2 LCD with I2C backpack | display |
| Buzzer, LED | alarm |

Wiring is in [docs/wiring.md](docs/wiring.md).

## Build and upload
1. Install the Arduino IDE and the **ESP32 board package** (Boards Manager → "esp32" by Espressif).
2. Install the libraries: **SparkFun MAX3010x Pulse and Proximity Sensor Library**, **LiquidCrystal I2C**, **OneWire**, **DallasTemperature**.
3. Copy `config.example.h` to `config.h` and enter your Wi-Fi name and password (leave them empty for LCD only).
4. Open `firmware/health_monitor_esp32/health_monitor_esp32.ino`, select **ESP32 Dev Module**, and upload.
5. The LCD shows the ESP32's IP address at start-up. Open `http://<that address>` on a phone connected to the same Wi-Fi.

## Tips for good readings
- Rest the finger lightly on the sensor; pressing hard squeezes the blood out and flattens the pulse.
- Keep still. Movement creates false peaks.
- Cover the sensor from bright light.

## Results
<!-- Add your own: photos of the prototype, the LCD and the phone page, and a comparison with a
     commercial pulse oximeter and thermometer (for example 10 readings each, with the difference). -->

## Author
G. Harini Swetha, B.E. Electronics and Communication Engineering, Sathyabama Institute of Science and Technology, Chennai.
