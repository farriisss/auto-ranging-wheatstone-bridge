# Firmware

`wheatstone_bridge/wheatstone_bridge.ino` is the sketch that was flashed to the board. It
is copied unchanged from Appendix A of the course report (`../docs/report.pdf`); nothing
was rewritten or tidied, so what runs here is what produced the measurements in the
README.

## Arduino setup

| Setting | Value |
|---------|-------|
| Board | ESP32 Dev Module (ESP32 DevKit V1, 30-pin, CP2102) |
| Upload speed | default |
| Serial Monitor | 115200 baud, newline line ending |
| Arduino-ESP32 core | 2.x (the sketch uses the classic `analogReadMilliVolts` / `analogSetPinAttenuation` API) |

Libraries, both from the Library Manager:

- **Adafruit GFX Library**
- **Adafruit SSD1306** (pulls in Adafruit BusIO)

The sketch also uses `Wire`, `Preferences` and `math.h`, which ship with the core.

Keep the sketch inside its `wheatstone_bridge/` folder. The Arduino IDE requires the
folder name to match the `.ino` name, otherwise it offers to create a new folder when you
open it.

## What the sketch does on boot

1. Starts serial at 115200 and sets the LED pin low.
2. Configures ADC1 at 12-bit with 11 dB attenuation on GPIO 34 (Node A) and GPIO 35
   (Node B).
3. Starts I2C on GPIO 21/22 and the SSD1306 at 0x3C. If the display does not answer, the
   sketch keeps running and only the serial output is used.
4. Loads calibration from NVS under the namespace `bridge`. If the stored `ver` is not
   `CAL_VERSION` (3), the namespace is cleared and the DMM defaults are written back.
5. Selects Range 2 (10 kohm) as a safe starting point.

## Serial commands

| Command | Action |
|---------|--------|
| `CAL <ohms>` | Measures VB on the active range and stores `Rref,eff = Rx,known * (VCC - VB) / VB` |
| `REF <R1> <R3>` | Updates the divider values used for the VCC calculation |
| `SHOW` | Prints `CAL_VERSION`, live VA/VCC and all six stored resistor values |
| `CLR` | Clears the namespace and restores the hard-coded DMM values plus the 30 ohm pin estimate |

Commands are matched in upper case and end with a newline.

## Defaults in the code

| Constant | Value | Where it comes from |
|----------|-------|---------------------|
| `DEFAULT_R1`, `DEFAULT_R3` | 9970.0 | DMM measurement, 9.97 kohm each |
| `DEFAULT_RREF[0]` | 317.2 + 30.0 | R6 100.8 + R7 216.4 in series, plus pin resistance |
| `DEFAULT_RREF[1]` | 992.0 + 30.0 | R5, plus pin resistance |
| `DEFAULT_RREF[2]` | 9970.0 + 30.0 | R4, plus pin resistance |
| `DEFAULT_RREF[3]` | 97900.0 + 30.0 | R2, plus pin resistance |
| `BAL_THRESH_MV` | 20.0 | Balance window, about +/-2.4% mismatch |
| `N_SAMPLES` | 64 | Readings averaged per node, 50 us apart |

If you rebuild the board with different resistors, measure them and either change these
constants or send `REF` / `CAL` at the bench.
