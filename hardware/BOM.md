# Bill of materials

Every resistor was measured off-circuit with a digital multimeter before wiring, because
5% carbon-film parts are not close enough to their colour code for a bridge. The measured
values are what the firmware stores as defaults.

| Ref | Nominal | DMM measured | Dev. vs nominal | Function | Connection |
|-----|---------|--------------|-----------------|----------|------------|
| R1 | 10 kohm (5%) | 9.97 kohm | -0.30% | Reference divider, top arm | 3.3 V to Node A (GPIO 34) |
| R3 | 10 kohm (5%) | 9.97 kohm | -0.30% | Reference divider, bottom arm | Node A (GPIO 34) to GND |
| R6 + R7 | 100 ohm + 220 ohm (5%) | 317.2 ohm* | -0.88% | Range 0 arm (low ohm) | GPIO 25 to Node B (GPIO 35) |
| R5 | 1 kohm (5%) | 992.0 ohm | -0.80% | Range 1 arm (mid-low) | GPIO 26 to Node B (GPIO 35) |
| R4 | 10 kohm (5%) | 9.97 kohm | -0.30% | Range 2 arm (mid-high) | GPIO 27 to Node B (GPIO 35) |
| R2 | 100 kohm (5%) | 97.9 kohm | -2.10% | Range 3 arm (high ohm) | GPIO 32 to Node B (GPIO 35) |
| R8 | 330 ohm (5%) | 332.7 ohm | +0.82% | LED current limiting | GPIO 2 to red LED anode |
| U1 | ESP32 DevKit V1, 30-pin | - | - | MCU, 12-bit ADC1, CP2102 USB | Breadboard, left side |
| DISP1 | SSD1306 OLED, 128x64, I2C | - | - | Local readout at 0x3C | 3.3 V, GPIO 21 (SDA) / GPIO 22 (SCL) |
| D1 | Red LED, 5 mm | VF about 1.9 V | - | Unbalance and fault indicator | R8 to anode, cathode to GND |
| J1 | 2-pin screw terminal | - | - | Unknown resistor socket | Node B (GPIO 35) to GND |

\* R6 = 100.8 ohm and R7 = 216.4 ohm in series. No single 330 ohm resistor was available
for Range 0.

## Effective arm values in firmware

A GPIO at default drive strength behaves like roughly 25-40 ohm in series with whatever
it drives, so each arm is entered as `Rext + 30 ohm`:

| Range | External arm | Effective Rref | Pin resistance as a share of the arm |
|-------|--------------|----------------|--------------------------------------|
| 0 (317R) | 317.2 ohm | 347.2 ohm | 9.46% |
| 1 (1k) | 992.0 ohm | 1,022 ohm | 3.02% |
| 2 (10k) | 9.97 kohm | 10.00 kohm | 0.30% |
| 3 (100k) | 97.9 kohm | 97.93 kohm | 0.031% |

Ignoring the pin resistance on Range 0 would make a 100.8 ohm resistor read about 91.2
ohm (-9.6%) and a 332.7 ohm resistor read 304.0 ohm (-8.6%).

## LED current

With VCC = 3.352 V, VF about 1.9 V and R8 = 332.7 ohm:

```
ILED = (VCC - VF) / R8 = (3.352 - 1.90) / 332.7 = 4.36 mA
```

That neglects the roughly 30 ohm of GPIO 2 itself, which trims it to about 4.0 mA. Either
way it is bright on a desk and well below the 40 mA absolute maximum of the pin.

## Wiring notes

- **No analog multiplexer and no relays.** Each range arm runs straight from a GPIO to
  the shared Node B bus. On a range change the firmware sets all four pins to INPUT first,
  then drives only the active one, which prevents cross-conduction during the transition.
- **Common star ground.** The bottom of R3, the lower terminal of J1, the OLED ground and
  the LED cathode all meet on one ESP32 ground rail, which keeps ground-loop offsets out
  of the ADC readings.
- **ADC1 only.** GPIO 34 and 35 are ADC1 channels; ADC2 shares hardware with the Wi-Fi
  block and is noisier. Both are input-only pins, which is why the range arms use 25, 26,
  27 and 32.

## Images in this folder

| File | What it shows |
|------|---------------|
| `circuit-schematic.png` | Full schematic with the internal pin resistance drawn in |
| `circuit-schematic-hand-drawn.png` | The hand-drawn version made before the build |
| `block-diagram.jpg` | Hardware and firmware structure |
| `breadboard-wiring-plan.png` | The 63 x 10 breadboard layout actually used |
