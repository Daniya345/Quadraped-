#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>
#include <Adafruit_NeoPixel.h>
#include <math.h>
#include <WiFi.h>
#include <WebServer.h>

// ======================================================
// WI-FI & WEB SERVER CONFIG
// ======================================================
const char* ssid = "Daniya Galaxy S22 7292";
const char* password = "cherry4321";

WebServer server(80);
String activeCommand = "IDLE";
String previousMotion = "IDLE";
int speedPercent = 50; // Controlled by website speed slider (0 - 100)

// Continuous Joystick Vectors (-1.0 to +1.0)
float joyX = 0.0; // Left/Right steering (-1 = full left, +1 = full right)
float joyY = 0.0; // Forward/Backward throttle (-1 = full back, +1 = full forward)

// ======================================================
// WS2812 / WS2818 RGB LED STRIP CONFIG (8 LEDs)
// ======================================================
#define LED_PIN 13
#define NUM_LEDS 8

Adafruit_NeoPixel strip(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

bool lightOn = true;
uint8_t ledBrightness = 150;
uint8_t ledR = 255;
uint8_t ledG = 255;
uint8_t ledB = 255;

void updateLedStrip() {
  strip.setBrightness(lightOn ? ledBrightness : 0);
  uint32_t color = lightOn ? strip.Color(ledR, ledG, ledB) : strip.Color(0, 0, 0);
  for (int i = 0; i < NUM_LEDS; i++) {
    strip.setPixelColor(i, color);
  }
  strip.show();
}

// ======================================================
// PCA9685 & LEG IDs
// ======================================================
Adafruit_PWMServoDriver pwm = Adafruit_PWMServoDriver(0x40);

#define SERVOMIN 102
#define SERVOMAX 512
#define SERVO_FREQ 50

#define FL 0
#define FR 1
#define RL 2
#define RR 3

// ======================================================
// ROBOT GEOMETRY - CM (HIGH CLEARANCE FOR MUDDY TERRAIN)
// ======================================================
const float FEMUR = 5.5;
const float TIBIA = 8.3;
const float HIP_OFFSET = 3.0;

// Dynamic Body & Lift Heights (Default = High Mud Clearance)
float bodyHeight = 10.5;   // Raised from 8.0 cm to 10.5 cm to clear mud/ruts
float liftHeight = 4.5;    // Raised from 2.5 cm to 4.5 cm high-stepping gait

// ======================================================
// BASE GAIT SETTINGS (SCALED BY SPEED & JOYSTICK)
// ======================================================
const float MAX_STEP_LENGTH = 3.2;
const int BASE_LIFT_TIME = 380;
const int BASE_SWING_TIME = 620;
const int BASE_PAUSE_TIME = 50;
const int LOOP_TIME = 20;

// ======================================================
// SERVO CHANNELS, DIRECTIONS & OFFSETS
// ======================================================
const int channels[4][3] = {
  {0, 1, 3},       // FL
  {4, 5, 7},       // FR
  {8, 9, 11},      // RL
  {12, 13, 15}     // RR
};

const int direction[4][3] = {
  {-1, -1, +1},    // FL
  {+1, +1, -1},    // FR
  {-1, -1, +1},    // RL
  {+1, +1, -1}     // RR
};

const int offset[4][3] = {
  {-9, -5, +6},    // FL (Preserved your updated -3 knee offset)
  {-6, +2, +5},    // FR
  {-7, 0, +8},    // RL
  {+4, -9, -6}     // RR
};

// ======================================================
// BODY HIP, HOME & 90-DEGREE REFERENCE POSITIONS
// ======================================================
const float hipX[4] = {+3.75, +3.75, -3.75, -3.75};
const float hipY[4] = {+6.50, -6.50, +6.50, -6.50};

// Slightly tucked Y stance (±10.5 cm) gives extra vertical reach for 10.5 cm ride height
const float homeX[4] = {+10.0, +10.0, -10.0, -10.0};
const float homeY[4] = {+10.5, -10.5, +10.5, -10.5};
const float homeZ[4] = {0.0, 0.0, 0.0, 0.0};

const float refX[4] = {+3.75, +3.75, -3.75, -3.75};
const float refY[4] = {+14.5, -14.5, +14.5, -14.5};
const float refZ[4] = {0.0, 0.0, 0.0, 0.0};

float currentX[4];
float currentY[4];
float currentZ[4];

// ======================================================
// SPEED SCALING HELPER
// ======================================================
int getScaledTime(int baseMs) {
  float scale = 1.5 - ((float)speedPercent / 100.0);
  return max(60, (int)(baseMs * scale));
}

// ======================================================
// WEB SERVER HTTP HANDLER (JOYSTICK + GAIT + SPEED + RGB)
// ======================================================
void handleControl() {
  server.sendHeader("Access-Control-Allow-Origin", "*");

  // Continuous Joystick Endpoint: /control?var=joy&x=50&y=80
  if (server.hasArg("var") && server.arg("var") == "joy") {
    if (server.hasArg("x") && server.hasArg("y")) {
      joyX = constrain(server.arg("x").toFloat() / 100.0, -1.0, 1.0);
      joyY = constrain(server.arg("y").toFloat() / 100.0, -1.0, 1.0);

      if (fabs(joyX) < 0.08 && fabs(joyY) < 0.08) {
        joyX = 0.0;
        joyY = 0.0;
        if (activeCommand == "JOYSTICK") {
          activeCommand = "STOP";
        }
      } else {
        activeCommand = "JOYSTICK";
      }
      server.send(200, "text/plain", "OK");
      return;
    }
  }

  if (server.hasArg("var") && server.hasArg("val")) {
    String varName = server.arg("var");
    String val = server.arg("val");

    if (varName == "cmd") {
      if (val != activeCommand) {
        activeCommand = val;
        if (val != "JOYSTICK") {
          joyX = 0.0;
          joyY = 0.0;
        }
        Serial.print("[WEB CMD] -> ");
        Serial.println(activeCommand);
      }
      server.send(200, "text/plain", "OK");
      return;
    } 
    else if (varName == "terrain") {
      // "MUD" = High clearance (10.5cm body, 4.5cm step lift)
      // "FLAT" = Low creep (8.0cm body, 2.5cm step lift)
      if (val == "MUD") {
        bodyHeight = 10.5;
        liftHeight = 4.5;
        Serial.println("[TERRAIN] -> HIGH CLEARANCE (MUD)");
      } else {
        bodyHeight = 8.0;
        liftHeight = 2.5;
        Serial.println("[TERRAIN] -> STANDARD (FLAT)");
      }
      if (activeCommand == "IDLE") goHome();
      server.send(200, "text/plain", "OK");
      return;
    }
    else if (varName == "speed") {
      speedPercent = constrain(val.toInt(), 0, 100);
      Serial.print("[SPEED] -> ");
      Serial.print(speedPercent);
      Serial.println("%");
      server.send(200, "text/plain", "OK");
      return;
    }
    else if (varName == "light_power") {
      lightOn = (val == "1" || val == "ON");
      updateLedStrip();
      server.send(200, "text/plain", "OK");
      return;
    }
    else if (varName == "light_brightness") {
      int pct = constrain(val.toInt(), 0, 100);
      ledBrightness = map(pct, 0, 100, 0, 255);
      updateLedStrip();
      server.send(200, "text/plain", "OK");
      return;
    }
    else if (varName == "light_color") {
      if (val.length() == 6) {
        long number = strtol(val.c_str(), NULL, 16);
        ledR = (number >> 16) & 0xFF;
        ledG = (number >> 8) & 0xFF;
        ledB = number & 0xFF;
        lightOn = true;
        updateLedStrip();
      }
      server.send(200, "text/plain", "OK");
      return;
    }
  }
  server.send(400, "text/plain", "Bad Request");
}

// ======================================================
// SERVO OUTPUT & INVERSE KINEMATICS
// ======================================================
void setServoAngle(int channel, float angle) {
  angle = constrain(angle, 0.0, 180.0);
  int pulse = map((int)angle, 0, 180, SERVOMIN, SERVOMAX);
  pwm.setPWM(channel, 0, pulse);
}

bool calculateIK(
  int leg,
  float targetX,
  float targetY,
  float targetZ,
  float &hipAngle,
  float &femurAngle,
  float &kneeAngle
) {
  float x = targetX - hipX[leg];
  float y = targetY - hipY[leg];
  float z = targetZ - bodyHeight; // Uses active terrain ride height

  float outward = (leg == FL || leg == RL) ? +1.0 : -1.0;

  hipAngle = atan2(x, y * outward) * 180.0 / PI;

  float radial = sqrt(x * x + y * y);
  float planar = radial - HIP_OFFSET;
  if (planar < 0.1) planar = 0.1;

  float distance = sqrt(planar * planar + z * z);

  // Clamp slightly inside max reach (13.7 cm) so mud steps never fail IK
  float maxReach = (FEMUR + TIBIA) - 0.1;
  if (distance > maxReach) {
    float scale = maxReach / distance;
    planar *= scale;
    z *= scale;
    distance = maxReach;
  }
  if (distance < fabs(FEMUR - TIBIA)) return false;

  float alpha = atan2(z, planar);
  float beta = acos(
    constrain(
      (FEMUR * FEMUR + distance * distance - TIBIA * TIBIA) /
      (2.0 * FEMUR * distance),
      -1.0,
      1.0
    )
  );

  femurAngle = (alpha + beta) * 180.0 / PI;

  kneeAngle = acos(
    constrain(
      (FEMUR * FEMUR + TIBIA * TIBIA - distance * distance) /
      (2.0 * FEMUR * TIBIA),
      -1.0,
      1.0
    )
  ) * 180.0 / PI;

  return true;
}

bool moveLeg(int leg, float targetX, float targetY, float targetZ) {
  float hip, femur, knee;
  if (!calculateIK(leg, targetX, targetY, targetZ, hip, femur, knee)) {
    return false;
  }

  float refHip, refFemur, refKnee;
  // Reference IK always uses 8.0 cm calibration baseline
  float savedBodyHeight = bodyHeight;
  bodyHeight = 8.0;
  bool refOk = calculateIK(leg, refX[leg], refY[leg], refZ[leg], refHip, refFemur, refKnee);
  bodyHeight = savedBodyHeight;
  if (!refOk) return false;

  float servoHip   = constrain(90.0 + offset[leg][0] + direction[leg][0] * (hip - refHip), 0.0, 180.0);
  float servoFemur = constrain(90.0 + offset[leg][1] + direction[leg][1] * (femur - refFemur), 0.0, 180.0);
  float servoKnee  = constrain(90.0 + offset[leg][2] + direction[leg][2] * (knee - refKnee), 0.0, 180.0);

  setServoAngle(channels[leg][0], servoHip);
  setServoAngle(channels[leg][1], servoFemur);
  setServoAngle(channels[leg][2], servoKnee);

  return true;
}

// ======================================================
// NON-BLOCKING INTERPOLATED POSE MOVEMENT
// ======================================================
void movePose(float targetX[4], float targetY[4], float targetZ[4], int duration) {
  float startX[4], startY[4], startZ[4];

  for (int i = 0; i < 4; i++) {
    startX[i] = currentX[i];
    startY[i] = currentY[i];
    startZ[i] = currentZ[i];
  }

  int steps = duration / LOOP_TIME;
  if (steps < 1) steps = 1;

  for (int s = 1; s <= steps; s++) {
    server.handleClient();
    if (activeCommand == "EMERGENCY_STOP") return;

    float t = (float)s / (float)steps;
    float smooth = t * t * (3.0 - 2.0 * t);

    for (int leg = 0; leg < 4; leg++) {
      float x = startX[leg] + (targetX[leg] - startX[leg]) * smooth;
      float y = startY[leg] + (targetY[leg] - startY[leg]) * smooth;
      float z = startZ[leg] + (targetZ[leg] - startZ[leg]) * smooth;
      moveLeg(leg, x, y, z);
    }
    delay(LOOP_TIME);
  }

  for (int i = 0; i < 4; i++) {
    currentX[i] = targetX[i];
    currentY[i] = targetY[i];
    currentZ[i] = targetZ[i];
  }
}

// ======================================================
// CALIBRATED 90, HOME & SIT POSES
// ======================================================
void calibrated90() {
  Serial.println("CALIBRATED 90");
  for (int leg = 0; leg < 4; leg++) {
    setServoAngle(channels[leg][0], 90 + offset[leg][0]);
    delay(50);
    setServoAngle(channels[leg][1], 90 + offset[leg][1]);
    delay(50);
    setServoAngle(channels[leg][2], 90 + offset[leg][2]);
    delay(150);
  }
}

void goHome() {
  float targetX[4], targetY[4], targetZ[4];
  for (int i = 0; i < 4; i++) {
    targetX[i] = homeX[i];
    targetY[i] = homeY[i];
    targetZ[i] = homeZ[i];
  }
  movePose(targetX, targetY, targetZ, 700);
}

void goSit() {
  float targetX[4], targetY[4], targetZ[4];
  for (int i = 0; i < 4; i++) {
    targetX[i] = homeX[i];
    targetY[i] = homeY[i];
    targetZ[i] = bodyHeight - 3.5; // Lowers body safely to 3.5 cm above ground
  }
  movePose(targetX, targetY, targetZ, 800);
}

// ======================================================
// PROPORTIONAL ANALOG TRIPOD STEP (SUPPORTS SMOOTH DIAGONAL & IN-PLACE TURNS)
// leftScale & rightScale range from -1.0 to +1.0
// ======================================================
void tripodCycle(float leftScale, float rightScale, String expectedCmd) {
  float targetX[4], targetY[4], targetZ[4];
  int liftT = getScaledTime(BASE_LIFT_TIME);
  int swingT = getScaledTime(BASE_SWING_TIME);
  int pauseT = getScaledTime(BASE_PAUSE_TIME);

  // -------------------- TRIPOD A: FL + RR SWING --------------------
  for (int i = 0; i < 4; i++) { targetX[i] = currentX[i]; targetY[i] = currentY[i]; targetZ[i] = currentZ[i]; }
  targetZ[FL] = liftHeight;
  targetZ[RR] = liftHeight;
  movePose(targetX, targetY, targetZ, liftT);
  if (activeCommand == "EMERGENCY_STOP") return;

  // Always step symmetrically around homeX so legs never drift out of reach on diagonal turns
  targetX[FL] = homeX[FL] + (MAX_STEP_LENGTH * leftScale);
  targetX[RR] = homeX[RR] + (MAX_STEP_LENGTH * rightScale);
  targetX[FR] = homeX[FR] - (MAX_STEP_LENGTH * rightScale);
  targetX[RL] = homeX[RL] - (MAX_STEP_LENGTH * leftScale);
  movePose(targetX, targetY, targetZ, swingT);
  if (activeCommand == "EMERGENCY_STOP") return;

  targetZ[FL] = 0.0;
  targetZ[RR] = 0.0;
  movePose(targetX, targetY, targetZ, liftT);
  delay(pauseT);

  server.handleClient();
  if (activeCommand != expectedCmd) return;

  // Re-read latest joystick values mid-cycle for instant steering response
  if (expectedCmd == "JOYSTICK") {
    leftScale  = constrain(joyY + (joyX * 0.85), -1.0, 1.0);
    rightScale = constrain(joyY - (joyX * 0.85), -1.0, 1.0);
  }

  // -------------------- TRIPOD B: FR + RL SWING --------------------
  for (int i = 0; i < 4; i++) { targetX[i] = currentX[i]; targetY[i] = currentY[i]; targetZ[i] = currentZ[i]; }
  targetZ[FR] = liftHeight;
  targetZ[RL] = liftHeight;
  movePose(targetX, targetY, targetZ, liftT);
  if (activeCommand == "EMERGENCY_STOP") return;

  targetX[FR] = homeX[FR] + (MAX_STEP_LENGTH * rightScale);
  targetX[RL] = homeX[RL] + (MAX_STEP_LENGTH * leftScale);
  targetX[FL] = homeX[FL] - (MAX_STEP_LENGTH * leftScale);
  targetX[RR] = homeX[RR] - (MAX_STEP_LENGTH * rightScale);
  movePose(targetX, targetY, targetZ, swingT);
  if (activeCommand == "EMERGENCY_STOP") return;

  targetZ[FR] = 0.0;
  targetZ[RL] = 0.0;
  movePose(targetX, targetY, targetZ, liftT);
  delay(pauseT);
}

// ======================================================
// SETUP & LOOP
// ======================================================
void setup() {
  Serial.begin(115200);
  delay(500);

  strip.begin();
  updateLedStrip();

  WiFi.disconnect(true);
  delay(200);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_17dBm);
  WiFi.begin(ssid, password);

  Serial.print("Connecting to ");
  Serial.print(ssid);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() != WL_CONNECTED) {
    Serial.print("\nFAILED! WiFi Status Code: ");
    Serial.println(WiFi.status());
    return;
  }

  Serial.println("\nConnected!");
  Serial.print("Kinematics ESP32 IP: http://");
  Serial.println(WiFi.localIP());

  server.on("/control", HTTP_GET, handleControl);
  server.begin();

  Wire.begin(21, 22);
  pwm.begin();
  pwm.setPWMFreq(SERVO_FREQ);

  calibrated90();
  delay(2000);

  for (int i = 0; i < 4; i++) {
    currentX[i] = refX[i];
    currentY[i] = refY[i];
    currentZ[i] = refZ[i];
  }

  Serial.println("MOVING TO HIGH-CLEARANCE HOME...");
  goHome();
  Serial.println("READY FOR JOYSTICK & WEB COMMANDS");
}

void loop() {
  server.handleClient();

  if (WiFi.status() != WL_CONNECTED) return;

  if (activeCommand == "JOYSTICK") {
    previousMotion = "JOYSTICK";
    // Differential arcade mixing: smooth curving arcs + in-place rotation
    float leftScale  = constrain(joyY + (joyX * 0.85), -1.0, 1.0);
    float rightScale = constrain(joyY - (joyX * 0.85), -1.0, 1.0);
    tripodCycle(leftScale, rightScale, "JOYSTICK");
  }
  else if (activeCommand == "WALK") {
    previousMotion = "WALK";
    tripodCycle(+1.0, +1.0, "WALK");
  } 
  else if (activeCommand == "REVERSE") {
    previousMotion = "REVERSE";
    tripodCycle(-1.0, -1.0, "REVERSE");
  } 
  else if (activeCommand == "STOP" || activeCommand == "STAND" || activeCommand == "START") {
    goHome();
    previousMotion = "IDLE";
    activeCommand = "IDLE";
  } 
  else if (activeCommand == "SIT") {
    goSit();
    previousMotion = "IDLE";
    activeCommand = "IDLE";
  } 
  else if (activeCommand == "EMERGENCY_STOP") {
    previousMotion = "IDLE";
  }
}