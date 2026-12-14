#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>
#include "pet_app.h"
#include "pet_logic.h"
#include "towa_animation.h"
#include "pet_tests.h"

using namespace TowaPet;
namespace {
Adafruit_SSD1306 oled(128, 64, &Wire, -1, 400000, 400000);
Preferences storage;
Pet pet;
MotionGate motion;
LightControl lightControl;
Debouncer buttons[3];
Debouncer pirInput;
bool pirRawLast = false;
constexpr uint8_t BUTTON_PINS[] = {FEED_PIN, PLAY_PIN, CLEAN_PIN};
constexpr Action BUTTON_ACTIONS[] = {Action::Feed, Action::Play, Action::Clean};
bool oledReady = false, storageReady = false, testsPassed = false;
uint8_t oledAddress = 0;
uint16_t lightRaw = 0;
uint32_t bootAt = 0, lastFrameAt = 0, frames = 0, lastSensorAt = 0;
uint32_t lastLogAt = 0, lastSaveAt = 0, savedStats = 0, lastActionAt = 0;
bool demo = false;
uint32_t demoAt = 0;

const char* actionName(Action action) {
  switch (action) {
    case Action::Feed: return "FEED";
    case Action::Play: return "PLAY";
    case Action::Clean: return "CLEAN";
    case Action::Greet: return "HI!";
    default: return "TOWA";
  }
}
const char* stateName(uint32_t now) {
  if (pet.action != Action::None) return actionName(pet.action);
  if (pet.rest(now) == Rest::Sleep) return "SLEEP";
  if (pet.rest(now) == Rest::Drowsy) return "ZZZ...";
  return "TOWA";
}
TowaExpression expressionFor(uint32_t now) {
  switch (pet.action) {
    case Action::Feed: return TOWA_EAT;
    case Action::Play: case Action::Clean: return TOWA_PLAY;
    case Action::Greet: return TOWA_GREET;
    default: break;
  }
  if (pet.rest(now) == Rest::Sleep) return TOWA_SLEEP;
  if (pet.rest(now) == Rest::Drowsy) return TOWA_DROWSY;
  return TOWA_IDLE;
}
uint16_t sampleLight() {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < 8; ++i) sum += analogRead(LIGHT_PIN);
  return sum / 8;
}
void status(uint32_t now) {
  Serial.printf("STATUS ms=%lu state=%s food=%u mood=%u clean=%u LDR=%u dark=%d PIR=%d ready=%d BTN=%d%d%d OLED=%s frames=%lu test=%s lightAuto=%d LDRmV=%lu\n",
    static_cast<unsigned long>(now), stateName(now), pet.food, pet.mood, pet.clean,
    lightRaw, pet.dark, pirInput.stable, motion.ready,
    buttons[0].stable, buttons[1].stable, buttons[2].stable,
    oledReady ? "OK" : "MISSING", static_cast<unsigned long>(frames), testsPassed ? "PASS" : "FAIL", lightControl.automatic, static_cast<unsigned long>(analogReadMilliVolts(LIGHT_PIN)));
}
void setLightMode(bool automatic, uint32_t now) {
  lightControl.setAutomatic(automatic, pet, now);
  const bool saved = storageReady && storage.putBool("light-auto", automatic) == 1;
  Serial.printf("LIGHT MODE %s saved=%d raw=%u\n", automatic ? "AUTO" : "MANUAL_AWAKE", saved, lightRaw);
}
void lightDiagnostic() {
  uint16_t minimum = 4095, maximum = 0;
  uint32_t sum = 0, mv = 0;
  for (uint8_t i = 0; i < 16; ++i) {
    const uint16_t value = analogRead(LIGHT_PIN);
    if (value < minimum) minimum = value;
    if (value > maximum) maximum = value;
    sum += value;
    mv += analogReadMilliVolts(LIGHT_PIN);
  }
  Serial.printf("LIGHT DIAG pin=%u raw_min=%u raw_max=%u raw_avg=%lu mV_avg=%lu auto=%d\n",
    LIGHT_PIN, minimum, maximum, static_cast<unsigned long>(sum / 16), static_cast<unsigned long>(mv / 16), lightControl.automatic);
}
void perform(Action action, uint32_t now, const char* source) {
  pet.perform(action, now);
  lastActionAt = now;
  Serial.printf("EVENT source=%s action=%s ms=%lu food=%u mood=%u clean=%u\n", source, actionName(action), static_cast<unsigned long>(now), pet.food, pet.mood, pet.clean);
}
void drawStat(const char* label, uint8_t value, int16_t y) {
  oled.setCursor(74, y);
  oled.print(label);
  char number[4];
  snprintf(number, sizeof(number), "%3u", value);
  oled.setCursor(110, y);
  oled.print(number);
  oled.drawRect(74, y + 9, 54, 5, SSD1306_WHITE);
  const uint8_t width = (uint16_t(value) * 50 + 50) / 100;
  if (width) oled.fillRect(76, y + 10, width, 3, SSD1306_WHITE);
}
void drawCleaning(uint32_t elapsed) {
  // Tiny bubbles stay beside the portrait, leaving the approved face untouched.
  for (uint8_t i = 0; i < 3; ++i) {
    const int16_t y = 51 - ((elapsed / 45 + i * 13) % 38);
    const int16_t x = i == 1 ? 3 : 66;
    oled.drawCircle(x, y, (i & 1) + 1, SSD1306_WHITE);
  }
}
void paint(uint32_t now) {
  if (!oledReady || uint32_t(now - lastFrameAt) < FRAME_MS) return;
  lastFrameAt = now;
  TowaExpression expression = expressionFor(now);
  bool cleaning = pet.action == Action::Clean;
  uint32_t elapsed = pet.action != Action::None ? uint32_t(now - pet.actionAt)
    : pet.dark ? uint32_t(now - pet.darkAt) : uint32_t(now - bootAt);
  const char* label = stateName(now);
  bool loopAction = cleaning;
  if (demo) {
    const uint32_t elapsedDemo = now - demoAt;
    const uint32_t step = elapsedDemo / 1500;
    if (step >= 7) {
      demo = false;
      Serial.println("DEMO DONE: live controls resumed");
    } else {
      constexpr TowaExpression states[] = {TOWA_IDLE, TOWA_EAT, TOWA_PLAY, TOWA_GREET, TOWA_PLAY, TOWA_DROWSY, TOWA_SLEEP};
      constexpr const char* labels[] = {"TOWA", "FEED", "PLAY", "HI!", "CLEAN", "ZZZ...", "SLEEP"};
      expression = states[step]; label = labels[step]; cleaning = step == 4;
      elapsed = elapsedDemo % 1500; loopAction = true;
    }
  }
  TowaMotionPose pose = towaSampleMotion(expression, animationTime(elapsed), loopAction);
  if (expression == TOWA_IDLE) pose.dy += ((elapsed / 600) % 4 == 1 ? 1 : 0);
  if (cleaning) pose.dx = ((elapsed / 120) % 2 == 0) ? 0 : 1;
  oled.clearDisplay();
  towaDrawMotion(oled, pose);
  if (cleaning) drawCleaning(elapsed);
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setTextWrap(false);
  oled.setCursor(74, 1);
  oled.print(label);
  if (pet.needsCare()) { oled.setCursor(122, 1); oled.print('!'); }
  if (!lightControl.automatic) { oled.setCursor(74, 9); oled.print("MANUAL"); }
  drawStat("FOOD", pet.food, 16);
  drawStat("MOOD", pet.mood, 32);
  drawStat("CLEAN", pet.clean, 48);
  oled.display();
  ++frames;
}
void updateLed(uint32_t now) {
  bool on;
  if (pet.action != Action::None) on = ((now - pet.actionAt) / 120) % 2 == 0;
  else if (pet.dark) on = false;
  else if (pet.needsCare()) on = (now / 500) % 2 == 0;
  else on = true;
  digitalWrite(LED_PIN, on ? HIGH : LOW);
}
void saveIfNeeded(uint32_t now) {
  if (!storageReady || savedStats == pet.packed()) return;
  const bool periodic = uint32_t(now - lastSaveAt) >= 60000;
  const bool afterAction = lastActionAt != 0 && uint32_t(now - lastActionAt) >= 5000 && uint32_t(now - lastSaveAt) >= 10000;
  if (!periodic && !afterAction) return;
  lastSaveAt = now;
  const uint32_t packed = pet.packed();
  if (storage.putUInt("stats", packed) == sizeof(uint32_t)) {
    savedStats = packed;
    Serial.println("SAVE OK");
  } else Serial.println("SAVE FAILED");
}
void serialCommands(uint32_t now) {
  // Limit work per frame, even if a terminal sends a long line.
  for (uint8_t i = 0; i < 8 && Serial.available(); ++i) {
    switch (Serial.read()) {
      case '?': status(now); break;
      case 'l': lightDiagnostic(); break;
      case 'w': setLightMode(false, now); break;
      case 'a': setLightMode(true, now); break;
      case 't': testsPassed = runPetTests(); break;
      case 'v': demo = true; demoAt = now; Serial.println("DEMO START: 7 states, 10.5 seconds"); break;
      default: break;
    }
  }
}
}

void petSetup() {
  Serial.begin(115200);
  bootAt = millis();
  pet.begin(bootAt); motion.begin(bootAt);
  lastSaveAt = lastActionAt = bootAt;
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  pinMode(PIR_PIN, INPUT_PULLDOWN);
  pinMode(LIGHT_PIN, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(LIGHT_PIN, ADC_11db);
  for (uint8_t i = 0; i < 3; ++i) {
    pinMode(BUTTON_PINS[i], INPUT_PULLUP);
    buttons[i].begin(digitalRead(BUTTON_PINS[i]) == LOW, bootAt);
  }
  pirInput.debounceMs = PIR_DEBOUNCE_MS;
  pirRawLast = digitalRead(PIR_PIN) == HIGH;
  pirInput.begin(pirRawLast, bootAt);
  Serial.println("TOWA PET v1.2 | candidate-2 | speed=1.50x | no buzzer");
  testsPassed = runPetTests();
  storageReady = storage.begin("towa-pet", false);
  if (storageReady) {
    savedStats = storage.getUInt("stats", pet.packed());
    if (!pet.load(savedStats)) savedStats = 0;
    lightControl.setAutomatic(storage.getBool("light-auto", true), pet, millis());
    Serial.printf("STORAGE OK food=%u mood=%u clean=%u\n", pet.food, pet.mood, pet.clean);
  } else Serial.println("STORAGE unavailable: running in RAM");
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);
  Wire.setTimeOut(50);
  for (const uint8_t address : {uint8_t(0x3c), uint8_t(0x3d)}) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) { oledAddress = address; break; }
  }
  if (oledAddress) oledReady = oled.begin(SSD1306_SWITCHCAPVCC, oledAddress, false, false);
  if (oledReady) {
    oled.clearDisplay(); oled.setTextWrap(false);
    Serial.printf("OLED OK address=0x%02X SDA=%u SCL=%u\n", oledAddress, SDA_PIN, SCL_PIN);
  } else Serial.println("OLED MISSING: check 3V3/GND/SDA21/SCL22");
  lightRaw = sampleLight();
  Serial.printf("PINS LED=%u FEED=%u PLAY=%u CLEAN=%u PIR=%u LDR=%u\n", LED_PIN, FEED_PIN, PLAY_PIN, CLEAN_PIN, PIR_PIN, LIGHT_PIN);
  Serial.printf("LIGHT raw=%u bright<%u dark>%u | PIR warmup=%lus\n", lightRaw, BRIGHT_RAW, DARK_RAW, static_cast<unsigned long>(PIR_WARMUP_MS / 1000));
  Serial.println("Commands: ? status, l light diagnostics, w manual awake, a auto light, t self-tests, v animation preview");
}

void petLoop() {
  const uint32_t now = millis();
  pet.tick(now);
  if (uint32_t(now - lastSensorAt) >= 50) {
    lastSensorAt = now;
    lightRaw = (uint32_t(lightRaw) * 3 + sampleLight()) / 4;
    const bool wasDark = pet.dark;
    lightControl.observe(pet, lightRaw, now);
    if (wasDark != pet.dark) Serial.printf("LIGHT %s raw=%u\n", pet.dark ? "DARK" : "BRIGHT", lightRaw);
  }
  for (uint8_t i = 0; i < 3; ++i) {
    if (buttons[i].update(digitalRead(BUTTON_PINS[i]) == LOW, now)) {
      demo = false;
      perform(BUTTON_ACTIONS[i], now, "button");
    }
  }
  const bool previousPir = pirInput.stable;
  const bool pirHigh = digitalRead(PIR_PIN) == HIGH;
  if (pirHigh != pirRawLast) {
    pirRawLast = pirHigh;
    Serial.printf("PIR RAW high=%d ms=%lu\n", pirHigh, static_cast<unsigned long>(now));
  }
  pirInput.update(pirHigh, now);
  if (pirInput.stable != previousPir) Serial.printf("PIR EDGE high=%d ready=%d dark=%d ms=%lu\n", pirInput.stable, motion.ready, pet.dark, static_cast<unsigned long>(now));
  const bool wasReady = motion.ready;
  if (motion.update(pirInput.stable, !pet.dark, pet.action == Action::None, now)) perform(Action::Greet, now, "PIR");
  if (!wasReady && motion.ready) Serial.println("PIR READY");
  serialCommands(now);
  updateLed(now);
  paint(now);
  saveIfNeeded(now);
  if (uint32_t(now - lastLogAt) >= 2000) { lastLogAt = now; status(now); }
  delay(1);
}