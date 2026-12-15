#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#define BLYNK_TEMPLATE_ID "TMPL37jz-4viQ"
#define BLYNK_TEMPLATE_NAME "Adaptive Multi Cell BMS"
#define BLYNK_AUTH_TOKEN "FHV89caT4dYseOoJp5O6SZvyBHsFRDyc"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

// ==========================================
// TASK 1: HARDWARE CONFIGURATION
// ==========================================

#define CELL1 34
#define CELL2 32
#define CELL3 35
#define CELL4 33

#define GREEN_LED 23
#define RED_LED   25
#define BUZZER    19
#define RELAY     18

// Active LOW relay
#define RELAY_ON  LOW
#define RELAY_OFF HIGH

LiquidCrystal_I2C lcd(0x27, 20, 4);

const int cellPins[4] = {CELL1, CELL2, CELL3, CELL4};

// ==========================================
// VOLTAGE LIMITS - SIMULATION ONLY
// ==========================================

const float MIN_VOLTAGE = 3.0;
const float MAX_VOLTAGE = 4.2;

const float MINOR_IMBALANCE = 1.0;
const float CRITICAL_IMBALANCE = 3.0;

// ==========================================
// TIMING
// ==========================================

const unsigned long SAMPLE_INTERVAL = 200;
const unsigned long LCD_INTERVAL = 250;
const unsigned long SCREEN_INTERVAL = 3000;
const unsigned long BUZZER_INTERVAL = 500;
const unsigned long RELAY_GUARD = 3000;
const unsigned long RECOVERY_INTERVAL = 5000;
const unsigned long FROZEN_INTERVAL = 30000;

// ==========================================
// TASK 1: BATTERY STATES
// ==========================================

enum BatteryState {
  HEALTHY,
  MINOR,
  CRITICAL,
  PACK_FAILURE
};

enum RuntimeMode {
  NORMAL,
  DEGRADED,
  FAILSAFE,
  SHUTDOWN
};

BatteryState batteryState = PACK_FAILURE;
RuntimeMode runtimeMode = SHUTDOWN;

float voltage[4] = {0, 0, 0, 0};
float previousVoltage[4] = {0, 0, 0, 0};

int rawADC[4] = {0, 0, 0, 0};
int previousADC[4] = {-1, -1, -1, -1};

bool sensorFault[4] = {false, false, false, false};
bool rapidChange[4] = {false, false, false, false};
bool frozenADC[4] = {false, false, false, false};
bool testFreezeADC = false;
int frozenTestValue = 0;


unsigned long lastRawChange[4] = {0, 0, 0, 0};

float averageVoltage = 0;
float highestVoltage = 0;
float lowestVoltage = 0;
float imbalance = 0;
String riskLevel = "LOW";
String operatorRecommendation = "System Normal";

int weakestCell = 1;
int strongestCell = 1;

// ==========================================
// SYSTEM VARIABLES
// ==========================================

unsigned long lastSample = 0;

unsigned long lastLCD = 0;
unsigned long lastScreen = 0;
unsigned long lastBuzzer = 0;
unsigned long lastRelayChange = 0;
unsigned long recoveryStart = 0;
unsigned long lastWiFiPrint = 0;

int screenNumber = 0;

bool relayCutoff = true;
bool buzzerState = false;
bool alarmRequired = false;

bool systemFault = false;
bool recoveryTiming = false;

// ==========================================
// TASK 4: FAULT LOG
// ==========================================

String faultLog[10];
unsigned long faultTime[10];

int faultIndex = 0;
int faultCount = 0;

void addFault(String message) {
  faultLog[faultIndex] = message;
  faultTime[faultIndex] = millis();

  Serial.print("FAULT: ");
  Serial.print(message);
  Serial.print(" | Time: ");
  Serial.print(millis());
  Serial.println(" ms");

  faultIndex = (faultIndex + 1) % 10;

  if (faultCount < 10) {
    faultCount++;
  }
}

// ==========================================
// STATE NAME FUNCTIONS
// ==========================================

String batteryName() {
  switch (batteryState) {
    case HEALTHY: return "HEALTHY";
    case MINOR: return "MINOR";
    case CRITICAL: return "CRITICAL";
    default: return "PACK FAILURE";
  }
}

String modeName() {
  switch (runtimeMode) {
    case NORMAL: return "NORMAL";
    case DEGRADED: return "DEGRADED";
    case FAILSAFE: return "FAILSAFE";
    default: return "SHUTDOWN";
  }
}

// ==========================================
// TASK 1: READ CELL VOLTAGES
// ==========================================


void readCells() {

  for (int i = 0; i < 4; i++) {

    // Read ADC or simulate frozen ADC for Cell 1
    if (i == 0 && testFreezeADC) {
      rawADC[i] = frozenTestValue;
    } else {
      rawADC[i] = analogRead(cellPins[i]);
    }

    // Convert ADC into simulated 2.5V to 4.3V
    voltage[i] = 2.5 + (rawADC[i] / 4095.0) * 1.8;

    // Sensor disconnection check
    sensorFault[i] = (rawADC[i] <= 5 || rawADC[i] >= 4090);

    if (sensorFault[i]) {
      Serial.print("SENSOR FAULT: CELL ");
      Serial.println(i + 1);
    }

    // Detect sudden voltage change
    rapidChange[i] = false;

    if (previousADC[i] != -1) {
      if (abs(rawADC[i] - previousADC[i]) > 800) {
        rapidChange[i] = true;
      }
    }

    // Simulation-only frozen ADC test
    if (i == 0 && testFreezeADC) {

      if (millis() - lastRawChange[i] >= FROZEN_INTERVAL) {
        frozenADC[i] = true;
      }

    } else {
      frozenADC[i] = false;
      lastRawChange[i] = millis();
    }

    previousADC[i] = rawADC[i];
  }
}

// ==========================================
// TASK 1: BATTERY ANALYTICS
// ==========================================

void calculateBattery() {

  averageVoltage = 0;

  highestVoltage = voltage[0];
  lowestVoltage = voltage[0];

  weakestCell = 1;
  strongestCell = 1;

  for (int i = 0; i < 4; i++) {

    averageVoltage += voltage[i];

    if (voltage[i] < lowestVoltage) {
      lowestVoltage = voltage[i];
      weakestCell = i + 1;
    }

    if (voltage[i] > highestVoltage) {
      highestVoltage = voltage[i];
      strongestCell = i + 1;
    }
  }

  averageVoltage = averageVoltage / 4.0;

  if (averageVoltage > 0) {
    imbalance =
      ((highestVoltage - lowestVoltage) / averageVoltage) * 100.0;
  } else {
    imbalance = 0;
  }

  bool voltageFailure = false;

  for (int i = 0; i < 4; i++) {

    if (voltage[i] < MIN_VOLTAGE ||
        voltage[i] > MAX_VOLTAGE) {

      voltageFailure = true;
    }
  }

  if (voltageFailure) {
    batteryState = PACK_FAILURE;
  }
  else if (imbalance >= CRITICAL_IMBALANCE) {
    batteryState = CRITICAL;
  }
  else if (imbalance >= MINOR_IMBALANCE) {
    batteryState = MINOR;
  }
  else {
    batteryState = HEALTHY;
  }
    // Risk Level Analysis
  if (batteryState == PACK_FAILURE) {
    riskLevel = "CRITICAL";
  }
  else if (batteryState == CRITICAL) {
    riskLevel = "HIGH";
  }
  else if (batteryState == MINOR) {
    riskLevel = "MEDIUM";
  }
  else {
    riskLevel = "LOW";
  }
    // Operator Recommendations
  if (batteryState == PACK_FAILURE) {
    operatorRecommendation = "Check Cell Sensor";
  }
  else if (batteryState == CRITICAL) {
    operatorRecommendation = "Check Cell Imbalance";
  }
  else if (batteryState == MINOR) {
    operatorRecommendation = "Monitor Battery";
  }
  else {
    operatorRecommendation = "System Normal";
  }
}

// ==========================================
// TASK 2: EVENT-DRIVEN SAFETY CHECKS
// ==========================================

void checkSafety() {

  bool anySensorFault = false;
  bool anyRapidChange = false;
  bool anyFrozenADC = false;

  for (int i = 0; i < 4; i++) {

    if (sensorFault[i]) {
      anySensorFault = true;
    }

    if (rapidChange[i]) {
      anyRapidChange = true;
    }

    if (frozenADC[i]) {
      anyFrozenADC = true;
    }
  }

  // Runtime mode decision
  if (anySensorFault) {
    runtimeMode = SHUTDOWN;
  }
  else if (batteryState == PACK_FAILURE) {
    runtimeMode = FAILSAFE;
  }
  else if (batteryState == CRITICAL ||
           anyRapidChange ||
           anyFrozenADC) {
    runtimeMode = FAILSAFE;
  }
  else if (batteryState == MINOR) {
    runtimeMode = DEGRADED;
  }
  else {
    runtimeMode = NORMAL;
  }

  // Recovery timer
  if (runtimeMode == NORMAL) {

    if (!recoveryTiming) {
      recoveryStart = millis();
      recoveryTiming = true;
    }

    if (millis() - recoveryStart >= RECOVERY_INTERVAL) {
      systemFault = false;
    }

  } else {

    recoveryTiming = false;
    systemFault = true;
  }

  // Alarm decision
  alarmRequired =
    (runtimeMode == FAILSAFE ||
     runtimeMode == SHUTDOWN);
}

// ==========================================
// TASK 2: RELAY PROTECTION
// ==========================================

void updateRelay() {

  bool requiredCutoff =
    (runtimeMode == FAILSAFE ||
     runtimeMode == SHUTDOWN);

  if (requiredCutoff != relayCutoff) {

    if (millis() - lastRelayChange >= RELAY_GUARD) {

      relayCutoff = requiredCutoff;

      if (relayCutoff) {
        digitalWrite(RELAY, RELAY_OFF);
        addFault("Relay cutoff activated");
      } else {
        digitalWrite(RELAY, RELAY_ON);
        addFault("Relay reconnected");
      }

      lastRelayChange = millis();
    }
  }
}

// ==========================================
// TASK 2: BUZZER CONTROL
// ==========================================

void updateBuzzer() {

  if (!alarmRequired) {

    noTone(BUZZER);
    buzzerState = false;
    return;
  }

  if (millis() - lastBuzzer >= BUZZER_INTERVAL) {

    lastBuzzer = millis();
    buzzerState = !buzzerState;

    if (buzzerState) {
      tone(BUZZER, 1000);
    } else {
      noTone(BUZZER);
    }
  }
}

// ==========================================
// TASK 3: LED STATUS
// ==========================================

void updateLEDs() {

  if (runtimeMode == NORMAL || runtimeMode == DEGRADED) {

    digitalWrite(GREEN_LED, HIGH);
    digitalWrite(RED_LED, LOW);

  } else {

    digitalWrite(GREEN_LED, LOW);
    digitalWrite(RED_LED, HIGH);
  }
}

// ==========================================
// TASK 3: LCD DISPLAY
// ==========================================

void displayLCD() {

  if (millis() - lastLCD < LCD_INTERVAL) {
    return;
  }

  lastLCD = millis();

  lcd.clear();

  // Critical fault screen has priority
  if (runtimeMode == SHUTDOWN ||
      runtimeMode == FAILSAFE) {

    lcd.setCursor(0, 0);
    lcd.print("!! SAFETY ALERT !!");

    lcd.setCursor(0, 1);
    lcd.print("Mode: ");
    lcd.print(modeName());

    lcd.setCursor(0, 2);
    lcd.print("Relay: DISCONNECTED");

    lcd.setCursor(0, 3);

    if (runtimeMode == SHUTDOWN) {
      lcd.print("Check Cell Sensor");
    } else {
      lcd.print("Check Battery Pack");
    }

    return;
  }

  // Automatic screen rotation
  if (millis() - lastScreen >= SCREEN_INTERVAL) {

    screenNumber = (screenNumber + 1) % 3;
    lastScreen = millis();
  }

  // SCREEN 1: Individual cells
  if (screenNumber == 0) {

    for (int i = 0; i < 4; i++) {

      lcd.setCursor(0, i);
      lcd.print("C");
      lcd.print(i + 1);
      lcd.print(":");
      lcd.print(voltage[i], 2);
      lcd.print("V ");

      if (voltage[i] >= MIN_VOLTAGE &&
          voltage[i] <= MAX_VOLTAGE) {

        lcd.print("GOOD");
      } else {
        lcd.print("BAD ");
      }
    }
  }

  // SCREEN 2: Battery analytics
  else if (screenNumber == 1) {

    lcd.setCursor(0, 0);
    lcd.print("BATTERY ANALYTICS");

    lcd.setCursor(0, 1);
    lcd.print("Average:");
    lcd.print(averageVoltage, 2);
    lcd.print("V");

    lcd.setCursor(0, 2);
    lcd.print("Imbalance:");
    lcd.print(imbalance, 1);
    lcd.print("%");

    lcd.setCursor(0, 3);
    lcd.print("Weak C");
    lcd.print(weakestCell);
    lcd.print(" Strong C");
    lcd.print(strongestCell);
  }

  // SCREEN 3: Runtime diagnostics
  else {

    lcd.setCursor(0, 0);
    lcd.print("SYSTEM DIAGNOSTICS");

    lcd.setCursor(0, 1);
    lcd.print("Battery:");
    lcd.print(batteryName());

    lcd.setCursor(0, 2);
    lcd.print("Mode:");
    lcd.print(modeName());

    lcd.setCursor(0, 3);
    lcd.print("Faults:");
    lcd.print(faultCount);
  }
}

// ==========================================
// TASK 4: SERIAL DIAGNOSTICS
// ==========================================

void printDiagnostics() {

  Serial.println();
  Serial.println("===== BATTERY REPORT =====");

  for (int i = 0; i < 4; i++) {

    Serial.print("Cell ");
    Serial.print(i + 1);

    Serial.print(" | Voltage: ");
    Serial.print(voltage[i], 2);

    Serial.print(" V | ADC: ");
    Serial.print(rawADC[i]);

    Serial.print(" | Sensor: ");

    Serial.print(sensorFault[i] ? "FAULT" : "OK");
    Serial.print(" | Rapid Change: ");
Serial.print(rapidChange[i] ? "YES" : "NO");

    Serial.print(" | Frozen suspect: ");
    Serial.println(frozenADC[i] ? "YES" : "NO");
  }

  Serial.print("Average: ");
  Serial.println(averageVoltage, 2);

  Serial.print("Imbalance: ");
  Serial.println(imbalance, 2);
  Serial.print("Weakest Cell: ");
Serial.println(weakestCell);

Serial.print("Strongest Cell: ");
Serial.println(strongestCell);

  Serial.print("Battery State: ");
  Serial.println(batteryName());

  Serial.print("Runtime Mode: ");
  Serial.println(modeName());

  Serial.println("==========================");
}

// ==========================================
// SETUP
// ==========================================

void setup() {
Serial.begin(115200);
analogReadResolution(12);

testFreezeADC = false;
frozenTestValue = analogRead(cellPins[0]);
lastRawChange[0] = millis();

  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(RELAY, OUTPUT);

  digitalWrite(GREEN_LED, LOW);
  digitalWrite(RED_LED, LOW);
  digitalWrite(RELAY, RELAY_OFF);

  noTone(BUZZER);

  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();

  lcd.setCursor(0, 0);
  lcd.print("MULTI CELL BMS");

  lcd.setCursor(0, 1);
  lcd.print("System Starting");

  lastRelayChange = millis();

  for (int i = 0; i < 4; i++) {
    lastRawChange[i] = millis();
  }

  Serial.println("BMS SYSTEM STARTED");

Serial.println("Connecting to WiFi...");
WiFi.begin("Wokwi-GUEST", "");

unsigned long startTime = millis();

while (WiFi.status() != WL_CONNECTED &&
       millis() - startTime < 15000) {
  if (millis() - lastWiFiPrint >= 500) {
    lastWiFiPrint = millis();
    Serial.print(".");
  }
}

Serial.println();
Serial.print("WiFi Status Code: ");
Serial.println(WiFi.status());

if (WiFi.status() == WL_CONNECTED) {
  Serial.println("WiFi Connected");

  Blynk.config(BLYNK_AUTH_TOKEN);

  if (Blynk.connect(10000)) {
    Serial.println("Blynk Connected");
  } else {
    Serial.println("Blynk Connection Failed");
  }
} else {
  Serial.println("WiFi Connection Failed");
}
}



// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

  
  Blynk.run();
  
  unsigned long currentTime = millis();

  // Periodic sampling
  if (currentTime - lastSample >= SAMPLE_INTERVAL) {

    lastSample = currentTime;

    readCells();

    calculateBattery();

    checkSafety();

    updateRelay();

    updateBuzzer();

    updateLEDs();

    printDiagnostics();
    // Send data to Blynk Dashboard
    if (Blynk.connected()){
   Blynk.virtualWrite(V0, voltage[0]);
    Blynk.virtualWrite(V1, voltage[1]);
    Blynk.virtualWrite(V2, voltage[2]);
   Blynk.virtualWrite(V3, voltage[3]);

    Blynk.virtualWrite(V4, averageVoltage);
    Blynk.virtualWrite(V5, imbalance);

    Blynk.virtualWrite(V6, batteryName());
    Blynk.virtualWrite(V7, modeName());

     Blynk.virtualWrite(V8, alarmRequired ? modeName() : "NONE");
     Blynk.virtualWrite(V9, alarmRequired ? 1 : 0);
     Blynk.virtualWrite(V10, riskLevel);
     Blynk.virtualWrite(V11, operatorRecommendation);
    
  }
  }

  // LCD refresh
  displayLCD();
}
