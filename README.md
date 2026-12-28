# Auto-Ranging Digital Wheatstone Bridge (ESP32)

An auto-ranging digital Wheatstone bridge built on an ESP32 DevKit V1. The firmware
drives one of four reference arms at a time through a GPIO, reads both the reference
divider (Node A) and the measurement junction (Node B) with the ESP32's 12-bit ADC, and
works out the unknown resistance in deflection mode, so the bridge never has to be
balanced by hand. It covers four switched ranges (317.2 ohm, 992.0 ohm, 9.97 kohm and
97.9 kohm) and shows the active range, both node voltages, the unbalance voltage and the
result on a 128x64 SSD1306 OLED and on the USB serial console. Against a digital
multimeter on four bench loads, every reading was within 1% of the DMM value.

![Breadboard prototype with the OLED reading OPEN](images/breadboard-prototype.jpg)

Two more views of the same build:

| | |
|---|---|
| ![Top view of the wired breadboard](images/breadboard-top-view.jpg) | ![Angled view of the build with the Rx screw terminal](images/breadboard-rx-terminal.jpg) |
| The wired breadboard from above: the four range arms and the jumpers that run back to the ESP32, with the status LED lit in the middle. | The build from an angle, with the 2-pin screw terminal that takes Rx at the bottom left and the LED lit. |

## Features

- **Four ranges switched in firmware.** No relays, no jumpers, no manual range switch.
  Only one GPIO drives the bridge at a time; the other three are set to inputs so they
  do not sink current or add parallel paths.
- **Node A tracking.** The bridge measures its own supply instead of assuming 3.300 V.
  VA is read on GPIO 34 and the rail is calculated as `VCC = VA * (R1 + R3) / R3`, which
  came out at 3.352 V, so regulator drift and USB cable drop do not turn into reading
  error.
- **GPIO output resistance compensation.** Each arm's effective value includes the
  roughly 30 ohm of the pin driving it. On the 317 ohm range that is 9.46% of the arm, so
  leaving it out would make every low reading about 9% low.
- **Real component calibration.** The DMM-measured resistor values are hard-coded as
  defaults and also stored in NVS flash, so a calibration survives a reset and a reflash.
- **Fault guards.** REF ERR when the divider or the stored calibration is wrong, SHORT on
  the lowest range, and OPEN when the terminals are empty, instead of printing noise.
- **Balance LED.** GPIO 2 lights whenever `|VB - VA|` is more than 20 mV.
- **Bench console.** `CAL`, `REF`, `SHOW` and `CLR` over USB serial at 115200 baud.
- **Averaging with the eFuse curve.** 64 samples per node through
  `analogReadMilliVolts()`, which uses Espressif's per-chip calibration instead of a raw
  counts-to-millivolts scale.

## How it works

### The bridge

Two resistive dividers sit across the same 3.3 V rail. The left one is fixed: R1 on top,
R3 on the bottom, meeting at Node A.

```
VA = VCC * R3 / (R1 + R3)          (1)
```

The right one is the switched arm: the selected reference resistor Rref on top, the
unknown Rx on the bottom, meeting at Node B.

```
VB = VCC * Rx / (Rref + Rx)        (2)
```

At balance the two ratios are equal, VCC drops out of the equations, and
`Rx = Rref * R3 / R1`. Because R1 and R3 were measured equal at 9.97 kohm, R3/R1 is
1.000, so balance happens when Rx equals the effective resistance of the active arm.

### Deflection mode instead of nulling

Four fixed steps cannot null an arbitrary resistor, so the firmware never waits for
balance. It reads VB, knows Rref and the live VCC, and solves (2) for Rx:

```
Rx = Rref * VB / (VCC - VB)        (3)
```

The reading is then as good as the voltage measurement, even when the bridge is far from
balanced. That is why the 332.7 ohm load below reports -0.02% while the firmware
correctly prints UNBAL: the bridge really is unbalanced (its arm is 347.2 ohm), but the
deflection is measured accurately.

### Tracking the supply on Node A

Assuming 3.300 V is the easy way to lose accuracy: an AMS1117-3.3 on a DevKit usually
sits between 3.33 V and 3.38 V, and the USB cable drops a little more under load.
Reading Node A lets the firmware back out the real rail:

```
VCC = VA * (R1 + R3) / R3          (4)
```

VA held at 1,675-1,677 mV in every session, giving VCC = 3.352 V, 1.6% above nominal.

### The four ranges

| Range | GPIO | Arm (DMM measured) | Effective arm (+30 ohm pin) | Moves up when | Moves down when |
|-------|------|--------------------|-----------------------------|---------------|-----------------|
| 0 (317R) | 25 | R6 + R7 = 317.2 ohm | 347.2 ohm | VB/VCC > 0.68 | - |
| 1 (1k) | 26 | R5 = 992.0 ohm | 1,022 ohm | VB/VCC > 0.78 | VB/VCC < 0.35 |
| 2 (10k) | 27 | R4 = 9.97 kohm | 10.00 kohm | VB/VCC > 0.78 | VB/VCC < 0.22 |
| 3 (100k) | 32 | R2 = 97.9 kohm | 97.93 kohm | - | VB/VCC < 0.20 |

The thresholds are asymmetric on purpose. The range steps are not equal: 1,022/347.2 is
2.94x while 10,000/1,022 is 9.78x, so a single pair of thresholds lets a 332.7 ohm
resistor sit on the 1 kohm range at 24.6% of VCC instead of dropping to 317 ohm where it
sits at 49%. With the table above, each neighbouring pair overlaps (550-738 ohm,
2.82-3.62 kohm and 24.5-35.5 kohm), so a resistor near a boundary does not hunt between
ranges. After every range change the firmware waits 25 ms for Node B to settle.

![Active bands and hysteresis overlap for the four ranges](docs/figures/hysteresis-bands.jpg)

### Why the pin resistance matters

A GPIO at default drive strength is not an ideal switch. It behaves like roughly 25-40
ohm in series with the arm, so `Rref,eff = Rext + ROH`, and the firmware starts with 30
ohm. How much that matters depends entirely on the range: 9.46% of the 317.2 ohm arm,
3.02% of 992 ohm, 0.30% of 9.97 kohm and 0.031% of 97.9 kohm. Ignoring it on Range 0
would make a 100.8 ohm resistor read about 91.2 ohm (-9.6%) and a 332.7 ohm resistor read
304.0 ohm (-8.6%).

### Faults and the LED

- **REF ERR**: the calculated VCC left 2,700-3,900 mV, which means a loose jumper on R1
  or R3, or corrupted stored calibration. Rx is not computed and the LED stays on.
- **SHORT**: on Range 0 a raw reading at or below 30 counts (the ~142 mV ADC floor,
  Rx at or below about 15 ohm).
- **OPEN**: on Range 3, VB at or above min(3,080 mV, 0.925 * VCC), which at 3,352 mV
  trips first at about 1.11 Mohm, safely below the 3,145 mV ADC ceiling.
- **BAL / UNBAL**: the LED goes out only when `|VB - VA|` is 20 mV or less. A looser
  60 mV threshold would call a +/-7.4% mismatch balanced; 20 mV keeps it at about
  +2.42% / -2.36%.

## Hardware

![Complete schematic](hardware/circuit-schematic.png)

![System block diagram](hardware/block-diagram.jpg)

![Breadboard wiring plan](hardware/breadboard-wiring-plan.png)

The hand-drawn version of the same circuit, drawn before the build:

![Hand-drawn schematic](hardware/circuit-schematic-hand-drawn.png)

### Components and measured values

Every resistor was measured off-circuit with a digital multimeter before wiring, because
5% carbon film parts rarely match their colour code closely enough for a bridge. No
single 330 ohm resistor was available for Range 0, so R6 (100.8 ohm) and R7 (216.4 ohm)
were put in series to make 317.2 ohm.

| Ref | Nominal | DMM measured | Function |
|-----|---------|--------------|----------|
| R1 | 10 kohm (5%) | 9.97 kohm | Reference divider, top arm (3.3 V to Node A) |
| R3 | 10 kohm (5%) | 9.97 kohm | Reference divider, bottom arm (Node A to GND) |
| R6 + R7 | 100 ohm + 220 ohm | 317.2 ohm (100.8 + 216.4) | Range 0 arm, GPIO 25 to Node B |
| R5 | 1 kohm (5%) | 992.0 ohm | Range 1 arm, GPIO 26 to Node B |
| R4 | 10 kohm (5%) | 9.97 kohm | Range 2 arm, GPIO 27 to Node B |
| R2 | 100 kohm (5%) | 97.9 kohm | Range 3 arm, GPIO 32 to Node B |
| R8 | 330 ohm (5%) | 332.7 ohm | LED series resistor, GPIO 2 |
| U1 | ESP32 DevKit V1, 30-pin | - | MCU, 12-bit ADC1, CP2102 USB |
| DISP1 | SSD1306 OLED 128x64, I2C | - | Local readout at 0x3C, SDA GPIO 21, SCL GPIO 22 |
| D1 | Red LED, 5 mm | VF about 1.9 V | Unbalance and fault indicator |
| J1 | 2-pin screw terminal | - | Unknown resistor socket, Node B to GND |

The full table with nominal deviations and connection notes is in
[hardware/BOM.md](hardware/BOM.md).

### Pin assignment

| GPIO | Mode | Signal | Notes |
|------|------|--------|-------|
| 25 | Digital out / high-Z | Range 0 | 317.2 ohm external + 30 ohm pin = 347.2 ohm |
| 26 | Digital out / high-Z | Range 1 | 992.0 ohm + 30 ohm = 1,022 ohm |
| 27 | Digital out / high-Z | Range 2 | 9.97 kohm + 30 ohm = 10.00 kohm |
| 32 | Digital out / high-Z | Range 3 | 97.9 kohm + 30 ohm = 97.93 kohm |
| 34 | ADC1_CH6, input only | Node A | Measures the R1/R3 midpoint, about 1,676 mV |
| 35 | ADC1_CH7, input only | Node B | Measures the junction across Rx, 0-3.145 V |
| 2 | Digital out | Status LED | HIGH when dV is more than 20 mV, or on a fault |
| 21 | I2C SDA | OLED data | SSD1306 at 0x3C |
| 22 | I2C SCL | OLED clock | 100 kHz default |

ADC1 is used rather than ADC2 because ADC2 shares hardware with the Wi-Fi block and has
a wider noise spread.

## Bench results

Four DMM-characterised resistors plus an open circuit, captured from the serial output at
115200 baud. Relative error is against the DMM reading:
`err = (Rx,measured - Rx,DMM) / Rx,DMM * 100%`.

| Test load | Range | DMM | VA (mV) | VB (mV) | dV (mV) | Mean Rx (min-max) | Rel. error | Status |
|-----------|-------|-----|---------|---------|---------|-------------------|------------|--------|
| Open (no Rx) | 100k (G32) | - | 1,676 | 3,145 | +1,469 | OPEN / >1 Mohm | - | ON (fault) |
| R6 | 317R (G25) | 100.8 ohm | 1,676.3 | 748.3 | -928.0 | 99.80 ohm (99.6-99.9) | -0.99% | UNBAL |
| R7 | 317R (G25) | 216.4 ohm | 1,676.0 | 1,283.7 | -392.3 | 215.43 ohm (215.3-215.5) | -0.45% | UNBAL |
| R8 | 317R (G25) | 332.7 ohm | 1,676.2 | 1,640.5 | -35.8 | 332.65 ohm (332.3-333.1) | -0.02% | UNBAL |
| R2 | 100k (G32) | 97.90 kohm | 1,676.0 | 1,675.7 | -0.3 | 97.90 kohm (97.78-98.11) | +0.00% | BAL |

n = 3-4 consecutive prints per load. The raw serial log is in
[docs/report.pdf](docs/report.pdf), Section 6.1.

The residual on Range 0 shrinks as Rx grows and the pin current falls, which points at
the pin resistance rather than the ADC. At 100.8 ohm the pin sources 7.48 mA and the
implied ROH is 33.6 ohm, at 216.4 ohm it is 31.5 ohm, and at 332.7 ohm it is 30.0 ohm. A
fixed 30 ohm offset therefore leaves a 3.6 ohm residual, almost exactly the -1.0 ohm
measured at 100.8 ohm.

![Measured error with and without pin-resistance compensation, and error amplification](docs/figures/error-analysis.jpg)

![Divider response of the four ranges with the measured points](docs/figures/divider-response.jpg)

### Not measured

Range 1 (992.0 ohm) and Range 2 (9.97 kohm) are wired and configured in the firmware and
should sit near balance (VB about 1,658 mV at 1 kohm, 1,676 mV at 10 kohm), but no
readings were logged for them and no error is claimed for either range. The four loads
above are the complete data set.

## Build and flash

1. Install the Arduino IDE and the **esp32** board package by Espressif
   (Boards Manager).
2. Install **Adafruit GFX Library** and **Adafruit SSD1306** (Library Manager). The
   Adafruit BusIO library comes with them.
3. Open `firmware/wheatstone_bridge/wheatstone_bridge.ino`.
4. Select board **ESP32 Dev Module** and the board's serial port; the default upload
   speed works. On the bench build the CP2102 enumerated as COM5, which needed the
   Silicon Labs CP210x driver on Windows.
5. Upload, then open the Serial Monitor at 115200 baud with newline line endings.
6. Wire it as in the schematic, with the four range arms on GPIO 25, 26, 27 and 32, Node
   A on GPIO 34, Node B on GPIO 35, the LED on GPIO 2 and the OLED on GPIO 21/22.

### Calibration at the bench

1. Measure every resistor off-circuit with a DMM.
2. Power up with the defaults (which already include the 30 ohm estimate).
3. Check the divider: with the terminals open the console should show VA of 1,675-1,677
   mV and VB at 3,145 mV with OPEN / >1 MOhm. Anything else means a wiring or divider
   fault.
4. Put a known resistor near the middle of a range in the terminal, then send
   `CAL <value>`. The firmware computes `Rref,eff = Rx,known * (VCC - VB) / VB` and
   stores it in NVS.

| Command | Action |
|---------|--------|
| `CAL <ohms>` | Single-point calibration on the active range, saved to NVS |
| `REF <R1> <R3>` | Update the divider values after DMM verification |
| `SHOW` | Print the calibration version, live VA/VCC and all stored resistor values |
| `CLR` | Wipe the namespace and restore the DMM defaults plus the 30 ohm estimate |

## Repository layout

```
auto-ranging-wheatstone-bridge/
├── README.md
├── LICENSE
├── .gitignore
├── firmware/
│   ├── README.md                     libraries, board setting, serial commands
│   └── wheatstone_bridge/
│       └── wheatstone_bridge.ino     the sketch that was flashed
├── hardware/
│   ├── BOM.md                        components, DMM values, connections
│   ├── circuit-schematic.png         full schematic with pin resistances
│   ├── circuit-schematic-hand-drawn.png
│   ├── block-diagram.jpg             hardware and firmware structure
│   └── breadboard-wiring-plan.png    the wiring actually used
├── images/
│   ├── breadboard-prototype.jpg      the built board, OLED reading OPEN
│   ├── breadboard-top-view.jpg       top view of the wiring
│   ├── breadboard-rx-terminal.jpg    angled view with the Rx terminal
│   └── oled-ref-error.jpg            the false REF ERR during debugging
└── docs/
    ├── report.pdf                    the full course report
    └── figures/
        ├── hysteresis-bands.jpg
        ├── divider-response.jpg
        └── error-analysis.jpg
```

New photos and drawings go in `images/` and `hardware/`, named for what they show
(`breadboard-prototype.jpg`, `oled-open-reading.jpg`, `case-assembled.jpg`) and linked
from the section they belong to.

## Troubleshooting notes

Five things went wrong between the first breadboard and repeatable readings, kept here
because they are the ones most likely to come up again:

- **Board not enumerating.** Three quick red blinks and no COM port. Isolating the ESP32
  off the breadboard ruled out a short; a different USB cable plus the Silicon Labs
  CP210x driver brought it up on COM5.
- **Gibberish on the Serial Monitor.** The monitor had defaulted to 9600 while the sketch
  runs at 115200.
- **332.7 ohm stuck on the 1 kohm range.** VB sat at 823 mV (24.6% of VCC) and the
  symmetric down threshold of 0.20 was too low for the 2.94x step between the two lowest
  ranges. Fixed by the asymmetric thresholds (`downTh[1] = 0.35`, `upTh[0] = 0.68`).
- **False REF ERR after a reset.** The stored calibration was written as `r1` / `r3`,
  which the range loop then overwrote with 1,022 and 97,930, so the divider read back
  wrong and VCC calculated as 1,695 mV. The keys became `divR1`, `divR3` and `ref0`-`ref3`
  under `CAL_VERSION = 3`, with `prefs.clear()` on a version mismatch.
- **OLED text wrapping.** Long strings near 1,000 ohm and 100 kohm spilled onto the next
  line. `display.setTextWrap(false)`, rounding thresholds at 999.95, 99,950 and 999,500,
  and rerouting the OLED wiring behind the panel fixed it.

![OLED showing the false REF ERR from the NVS key collision](images/oled-ref-error.jpg)

In that capture VA reads 1,678 mV, which is healthy, while the corrupted divider values
made VCC calculate as 1,695 mV and trip the guard.

## Known limits

- **Low end.** Below about 35-40 ohm the ADC floor (around 142 mV) compresses the
  reading, contact resistance becomes 1-2% of Rx, and the GPIO 25 current approaches
  9 mA. A MOSFET switch or direct pin sensing would remove the limit.
- **Pin-resistance droop.** ROH creeps from 30.0 to 33.6 ohm across Range 0, which is
  where the remaining ~1% at 100 ohm comes from. A Kelvin sense wire from the active pin
  to GPIO 36 would let the firmware measure the drive voltage directly.
- **High end.** Above 100 kohm, leakage and mains pickup cause about +/-2 mV of jitter
  (0.2% spread) because the 3.8 ms sampling window is shorter than one 20 ms mains
  cycle.
- **Resolution.** An external 16-bit differential ADC (ADS1115) across VA-VB, with 0.1%
  metal-film resistors on stripboard, would be the next step for a sub-0.1% instrument.

## Credits

Faris Mohamed Ali - design, firmware and bench testing. Course project for **Electronic
Measurements I (CEE213)**, first semester 2026/2027, Department of Electronics and
Communications Engineering, Thebes Higher Institute for Engineering. Supervisor: Dr.
Bahaa Eldin Mohamed. The report lists the team as Faris Mohamed Ali, Abdelrahman Wael
Farag, Amr Esmail Mohamed and Abdelrahman Mohamed Mohamed; the firmware and the bench
measurements in this repository are Faris's.

Licensed under the MIT License, see [LICENSE](LICENSE).
