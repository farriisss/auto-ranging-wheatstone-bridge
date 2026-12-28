/*
 * Auto-Ranging Digital Wheatstone Bridge - ESP32 DevKit V1
 * Course: Electronic Measurements I (CEE213) - Thebes High Institute of Engineering
 * Author: Faris Mohamed Ali
 *
 * Pinout:
 *   Range 0 (317R): GPIO 25 -> R6+R7 (100.8 + 216.4 = 317.2 Ohm) -> Node B
 *   Range 1 (1k):   GPIO 26 -> R5 (992.0 Ohm)                     -> Node B
 *   Range 2 (10k):  GPIO 27 -> R4 (9.97 kOhm)                     -> Node B
 *   Range 3 (100k): GPIO 32 -> R2 (97.9 kOhm)                     -> Node B
 *   Node A (VA):    GPIO 34 (ADC1_CH6) <- R1(9.97k) / R3(9.97k) divider
 *   Node B (VB):    GPIO 35 (ADC1_CH7) <- Rx screw terminal to GND
 *   LED Status:     GPIO 2  -> R8 (332.7 Ohm) -> Red LED -> GND
 *   OLED SSD1306:   SDA = GPIO 21, SCL = GPIO 22 (I2C addr 0x3C)
 *
 * Serial Commands (115200 baud, Newline):
 *   CAL <ohms>      Single-point calibration on active range (saves to NVS)
 *   REF <R1> <R3>   Update reference divider values in NVS
 *   SHOW            Print stored calibration and live rail estimates
 *   CLR             Clear NVS and restore hard-coded DMM defaults
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include <math.h>

#define SCREEN_W   128
#define SCREEN_H   64
#define OLED_ADDR  0x3C
Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);
Preferences prefs;

// Hardware pins
const int PIN_VA   = 34;
const int PIN_VB   = 35;
const int PIN_LED  = 2;
const int RANGE_PINS[4] = {25, 26, 27, 32};
const char* RANGE_NAMES[4] = {"317R", "1k", "10k", "100k"};

// Calibration layout version (auto-resets stale NVS keys)
const int CAL_VERSION = 3;

// Hard-coded DMM-measured defaults (with ~30 Ohm GPIO R_OH compensation)
const float DEFAULT_R1 = 9970.0f;
const float DEFAULT_R3 = 9970.0f;
const float R_OH_EST   = 30.0f;
const float DEFAULT_RREF[4] = {
  317.2f + R_OH_EST,     // Range 0: 347.2 Ohm eff.
  992.0f + R_OH_EST,     // Range 1: 1022.0 Ohm eff.
  9970.0f + R_OH_EST,    // Range 2: 10000.0 Ohm eff.
  97900.0f + R_OH_EST    // Range 3: 97930.0 Ohm eff.
};

float r1Val = DEFAULT_R1;
float r3Val = DEFAULT_R3;
float rRef[4] = {
  DEFAULT_RREF[0], DEFAULT_RREF[1], DEFAULT_RREF[2], DEFAULT_RREF[3]
};

// Asymmetric auto-ranging thresholds (r = VB / VCC)
const float UP_TH[3]   = {0.68f, 0.78f, 0.78f};  // 0->1, 1->2, 2->3
const float DOWN_TH[3] = {0.35f, 0.22f, 0.20f};  // 1->0, 2->1, 3->2

// Guard & balance thresholds
const float VCC_MIN_MV    = 2700.0f;
const float VCC_MAX_MV    = 3900.0f;
const float OPEN_MV_ABS   = 3080.0f;   // Below 3145 mV ADC ceiling
const float OPEN_RATIO    = 0.925f;
const int   SHORT_RAW_MAX = 30;        // ~142 mV floor on 317R
const float BAL_THRESH_MV = 20.0f;     // +/-20 mV (~ +/-2.4% mismatch)

const int N_SAMPLES = 64;
int currentRange = 2;                  // Start safely on 10k
bool oledOk = false;

void selectRange(int r) {
  // Release all pins to High-Z before driving the active branch HIGH
  for (int i = 0; i < 4; i++) {
    pinMode(RANGE_PINS[i], INPUT);
  }
  currentRange = constrain(r, 0, 3);
  pinMode(RANGE_PINS[currentRange], OUTPUT);
  digitalWrite(RANGE_PINS[currentRange], HIGH);
  delay(25);  // Allow Node B to settle
}

float readNodeMv(int pin, int* rawOut = nullptr) {
  // Two dummy reads stabilize the ADC sample-and-hold cap
  (void)analogRead(pin);
  (void)analogReadMilliVolts(pin);

  uint32_t sumMv = 0;
  uint32_t sumRaw = 0;
  for (int i = 0; i < N_SAMPLES; i++) {
    sumMv  += analogReadMilliVolts(pin);
    if (rawOut) sumRaw += analogRead(pin);
    delayMicroseconds(50);
  }
  if (rawOut) *rawOut = (int)(sumRaw / N_SAMPLES);
  return (float)sumMv / (float)N_SAMPLES;
}

float estimateVcc(float vaMv) {
  return vaMv * (r1Val + r3Val) / r3Val;
}

void saveCalibration() {
  prefs.begin("bridge", false);
  prefs.putInt("ver", CAL_VERSION);
  prefs.putFloat("divR1", r1Val);
  prefs.putFloat("divR3", r3Val);
  for (int i = 0; i < 4; i++) {
    char key[8];
    snprintf(key, sizeof(key), "ref%d", i);
    prefs.putFloat(key, rRef[i]);
  }
  prefs.end();
}

void loadCalibration() {
  prefs.begin("bridge", false);
  int ver = prefs.getInt("ver", 0);
  if (ver != CAL_VERSION) {
    prefs.clear();
    prefs.end();
    r1Val = DEFAULT_R1;
    r3Val = DEFAULT_R3;
    for (int i = 0; i < 4; i++) rRef[i] = DEFAULT_RREF[i];
    saveCalibration();
    Serial.println("[NVS] Reset to CAL_VERSION 3 defaults.");
    return;
  }
  r1Val = prefs.getFloat("divR1", DEFAULT_R1);
  r3Val = prefs.getFloat("divR3", DEFAULT_R3);
  for (int i = 0; i < 4; i++) {
    char key[8];
    snprintf(key, sizeof(key), "ref%d", i);
    rRef[i] = prefs.getFloat(key, DEFAULT_RREF[i]);
  }
  prefs.end();
}

String formatRx(float rx, bool asciiOnly) {
  const char* unitOhm  = asciiOnly ? " ohm" : " Ohm";
  if (rx >= 999500.0f) {
    return String(rx / 1000000.0f, 2) + (asciiOnly ? " MOhm" : " M");
  } else if (rx >= 99950.0f) {
    return String(rx / 1000.0f, 1) + (asciiOnly ? " kOhm" : " k");
  } else if (rx >= 999.95f) {
    return String(rx / 1000.0f, 2) + (asciiOnly ? " kOhm" : " k");
  } else {
    return String(rx, 1) + unitOhm;
  }
}

void handleSerialCommand(String cmd, float vaMv, float vbMv) {
  cmd.trim();
  if (cmd.length() == 0) return;

  String upper = cmd;
  upper.toUpperCase();

  if (upper == "SHOW") {
    Serial.printf("[CAL v%d] divR1=%.1f divR3=%.1f | VA=%.1f mV VCC=%.1f mV\n",
                  CAL_VERSION, r1Val, r3Val, vaMv, estimateVcc(vaMv));
    for (int i = 0; i < 4; i++) {
      Serial.printf("  ref%d (%s, G%d) = %.2f Ohm\n",
                    i, RANGE_NAMES[i], RANGE_PINS[i], rRef[i]);
    }
  } else if (upper == "CLR") {
    prefs.begin("bridge", false);
    prefs.clear();
    prefs.end();
    r1Val = DEFAULT_R1;
    r3Val = DEFAULT_R3;
    for (int i = 0; i < 4; i++) rRef[i] = DEFAULT_RREF[i];
    saveCalibration();
    Serial.println("[NVS] Cleared and restored defaults.");
  } else if (upper.startsWith("REF ")) {
    float newR1 = 0, newR3 = 0;
    if (sscanf(cmd.c_str() + 4, "%f %f", &newR1, &newR3) == 2 &&
        newR1 > 100.0f && newR3 > 100.0f) {
      r1Val = newR1;
      r3Val = newR3;
      saveCalibration();
      Serial.printf("[OK] Updated divR1=%.1f, divR3=%.1f\n", r1Val, r3Val);
    } else {
      Serial.println("[ERR] Usage: REF <R1_ohm> <R3_ohm>");
    }
  } else if (upper.startsWith("CAL ")) {
    float knownRx = cmd.substring(4).toFloat();
    float vccMv = estimateVcc(vaMv);
    if (knownRx > 10.0f && vbMv > 150.0f && vbMv < vccMv - 150.0f) {
      float newRef = knownRx * (vccMv - vbMv) / vbMv;
      rRef[currentRange] = newRef;
      saveCalibration();
      Serial.printf("[OK] Calibrated %s (G%d) -> ref%d=%.2f Ohm\n",
                    RANGE_NAMES[currentRange], RANGE_PINS[currentRange],
                    currentRange, newRef);
    } else {
      Serial.println("[ERR] Insert mid-range Rx before CAL.");
    }
  }
}

void drawOled(const char* bigLine, const char* subLine, float vaMv, float vbMv) {
  if (!oledOk) return;
  display.clearDisplay();
  display.setTextWrap(false);
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(0, 0);
  display.printf("Range: %s [G%d]", RANGE_NAMES[currentRange], RANGE_PINS[currentRange]);
  display.setCursor(0, 11);
  display.printf("VA:%d  VB:%d mV", (int)roundf(vaMv), (int)roundf(vbMv));
  display.drawLine(0, 22, 127, 22, SSD1306_WHITE);

  display.setTextSize(2);
  display.setCursor(0, 28);
  display.print(bigLine);

  display.setTextSize(1);
  display.setCursor(0, 52);
  display.print(subLine);
  display.display();
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VA, ADC_11db);
  analogSetPinAttenuation(PIN_VB, ADC_11db);

  Wire.begin(21, 22);
  oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (oledOk) {
    display.setTextWrap(false);
    display.clearDisplay();
    display.display();
  }

  loadCalibration();
  selectRange(2);
  Serial.println("Wheatstone Bridge Ready (115200 baud). Commands: CAL, REF, SHOW, CLR");
}

void loop() {
  int rawVb = 0;
  float vaMv = readNodeMv(PIN_VA);
  float vbMv = readNodeMv(PIN_VB, &rawVb);
  float vccMv = estimateVcc(vaMv);

  if (Serial.available()) {
    handleSerialCommand(Serial.readStringUntil('\n'), vaMv, vbMv);
  }

  // 1. Validate reference divider / VCC
  if (vccMv < VCC_MIN_MV || vccMv > VCC_MAX_MV || isnan(vccMv)) {
    digitalWrite(PIN_LED, HIGH);
    Serial.printf("[%s G%d] VA=%d VB=%d mV | REF ERR (VCC=%d mV)\n",
                  RANGE_NAMES[currentRange], RANGE_PINS[currentRange],
                  (int)roundf(vaMv), (int)roundf(vbMv), (int)roundf(vccMv));
    drawOled("REF ERR", "Check R1/R3 -> G34", vaMv, vbMv);
    delay(450);
    return;
  }

  // 2. Auto-ranging with hysteresis
  float ratio = vbMv / vccMv;
  if (currentRange < 3 && ratio > UP_TH[currentRange]) {
    selectRange(currentRange + 1);
    return;
  }
  if (currentRange > 0 && ratio < DOWN_TH[currentRange - 1]) {
    selectRange(currentRange - 1);
    return;
  }

  // 3. OPEN / SHORT guards
  float openLimit = min(OPEN_MV_ABS, OPEN_RATIO * vccMv);
  if (currentRange == 3 && vbMv >= openLimit) {
    digitalWrite(PIN_LED, HIGH);
    Serial.printf("[%s] VA=%d VB=%d mV | OPEN / >1 MOhm\n",
                  RANGE_NAMES[currentRange], (int)roundf(vaMv), (int)roundf(vbMv));
    drawOled("OPEN", "Insert Rx / >1M", vaMv, vbMv);
    delay(400);
    return;
  }
  if (currentRange == 0 && rawVb <= SHORT_RAW_MAX) {
    digitalWrite(PIN_LED, HIGH);
    Serial.printf("[%s G%d] VA=%d VB=%d mV | SHORT / <15 Ohm\n",
                  RANGE_NAMES[currentRange], RANGE_PINS[currentRange],
                  (int)roundf(vaMv), (int)roundf(vbMv));
    drawOled("SHORT", "< 15 Ohm / Wire", vaMv, vbMv);
    delay(400);
    return;
  }

  // 4. Calculate Rx and balance status
  float denom = max(vccMv - vbMv, 1.0f);
  float rx = rRef[currentRange] * (vbMv / denom);
  float dV = vbMv - vaMv;
  bool balanced = fabsf(dV) <= BAL_THRESH_MV;
  digitalWrite(PIN_LED, balanced ? LOW : HIGH);

  String rxSer  = formatRx(rx, true);
  String rxOled = formatRx(rx, false);
  char subBuf[26];
  snprintf(subBuf, sizeof(subBuf), "dV:%+dmV  %s", (int)roundf(dV), balanced ? "BAL" : "UNBAL");

  Serial.printf("[%s G%d] VA=%d VB=%d mV | dV=%+d mV | Rx=%s (%s)\n",
                RANGE_NAMES[currentRange], RANGE_PINS[currentRange],
                (int)roundf(vaMv), (int)roundf(vbMv), (int)roundf(dV),
                rxSer.c_str(), balanced ? "BAL" : "UNBAL");

  drawOled(rxOled.c_str(), subBuf, vaMv, vbMv);
  delay(450);
}
