# Wiring (ESP32 DevKit V1)

| Module | Module pin | ESP32 |
|---|---|---|
| MAX30102 | VIN | 3.3 V |
| | SDA / SCL | GPIO 21 / GPIO 22 |
| | GND | GND |
| LCD 16×2 (I2C backpack) | VCC | 5 V (VIN) |
| | SDA / SCL | GPIO 21 / GPIO 22 (shared I2C bus) |
| | GND | GND |
| DS18B20 | VDD (red) | 3.3 V |
| | DATA (yellow) | GPIO 4, with a 4.7 kΩ resistor to 3.3 V |
| | GND (black) | GND |
| Buzzer | + / − | GPIO 25 / GND |

Notes:
- The MAX30102 and the LCD share the I2C bus at different addresses (0x57 and usually 0x27).
- If the LCD shows only blocks, adjust the contrast potentiometer on its backpack. If it stays blank, try address 0x3F in `config.h`.
- Many LCD backpacks pull SDA/SCL up to 5 V. If yours does, use a level shifter or remove its pull-up resistors to protect the ESP32.
