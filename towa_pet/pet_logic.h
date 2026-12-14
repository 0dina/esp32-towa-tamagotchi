#pragma once
#include <stdint.h>

namespace TowaPet {
constexpr uint8_t LED_PIN = 18, PIR_PIN = 25, LIGHT_PIN = 34;
constexpr uint8_t FEED_PIN = 32, PLAY_PIN = 33, CLEAN_PIN = 26;
constexpr uint8_t SDA_PIN = 21, SCL_PIN = 22;
constexpr uint32_t PIR_WARMUP_MS = 60000;
constexpr uint32_t PIR_DEBOUNCE_MS = 30;
constexpr uint32_t GREET_COOLDOWN_MS = 2000;
constexpr uint32_t PIR_PENDING_MS = 2000;
constexpr uint16_t BRIGHT_RAW = 1489, DARK_RAW = 1986;
constexpr uint32_t FRAME_MS = 33;

// 150% of the approved animation's original playback speed.
inline uint32_t animationTime(uint32_t realMs) {
  return static_cast<uint32_t>((static_cast<uint64_t>(realMs) * 3) / 2);
}
inline uint32_t actionMs(uint32_t originalMs) { return (originalMs * 2 + 2) / 3; }
inline uint8_t clampStat(int value) { return value < 0 ? 0 : value > 100 ? 100 : value; }

enum class Action : uint8_t { None, Feed, Play, Clean, Greet };
enum class Rest : uint8_t { Awake, Drowsy, Sleep };

struct Debouncer {
  bool raw = false, stable = false;
  uint32_t changedAt = 0;
  uint32_t debounceMs = 30;
  void begin(bool input, uint32_t now) { raw = stable = input; changedAt = now; }
  bool update(bool input, uint32_t now) {
    if (input != raw) { raw = input; changedAt = now; }
    if (stable != raw && uint32_t(now - changedAt) >= debounceMs) {
      stable = raw;
      return stable;
    }
    return false;
  }
};

struct Pet {
  uint8_t food = 75, mood = 75, clean = 85;
  bool dark = false;
  Action action = Action::None;
  uint32_t actionAt = 0, darkAt = 0, lastDecayAt = 0;
  bool lightPending = false, lightTarget = false;
  uint32_t lightAt = 0;

  void begin(uint32_t now) { lastDecayAt = actionAt = darkAt = now; }
  Rest rest(uint32_t now) const {
    if (!dark) return Rest::Awake;
    return uint32_t(now - darkAt) >= 3000 ? Rest::Sleep : Rest::Drowsy;
  }
  bool needsCare() const { return food <= 25 || mood <= 25 || clean <= 25; }
  uint32_t duration() const {
    switch (action) {
      case Action::Feed: return actionMs(2000);
      case Action::Play: return actionMs(1700);
      case Action::Clean: return actionMs(2100);
      case Action::Greet: return actionMs(1400);
      default: return 0;
    }
  }
  void perform(Action next, uint32_t now) {
    action = next; actionAt = now;
    switch (next) {
      case Action::Feed: food = clampStat(food + 20); mood = clampStat(mood + 3); clean = clampStat(clean - 2); break;
      case Action::Play: mood = clampStat(mood + 20); food = clampStat(food - 4); clean = clampStat(clean - 3); break;
      case Action::Clean: clean = clampStat(clean + 30); mood = clampStat(mood + 5); break;
      default: break;
    }
  }
  void observeLight(uint16_t raw, uint32_t now) {
    bool target = dark;
    if (raw > DARK_RAW) target = true;
    else if (raw < BRIGHT_RAW) target = false;
    if (target == dark) { lightPending = false; return; }
    if (!lightPending || target != lightTarget) {
      lightPending = true; lightTarget = target; lightAt = now;
    }
    const uint32_t holdMs = target ? 2000 : 800;
    if (uint32_t(now - lightAt) >= holdMs) {
      dark = target; darkAt = now; lightPending = false;
    }
  }
  void tick(uint32_t now) {
    if (action != Action::None && uint32_t(now - actionAt) >= duration()) action = Action::None;
    while (uint32_t(now - lastDecayAt) >= 60000) {
      lastDecayAt += 60000;
      food = clampStat(food - (dark ? 1 : 2));
      clean = clampStat(clean - 1);
      mood = clampStat(mood + (dark ? 1 : -1));
    }
  }
  uint32_t packed() const { return 0x01000000u | uint32_t(clean) << 16 | uint32_t(mood) << 8 | food; }
  bool load(uint32_t packedValue) {
    const uint8_t f = packedValue, m = packedValue >> 8, c = packedValue >> 16;
    if ((packedValue >> 24) != 1 || f > 100 || m > 100 || c > 100) return false;
    food = f; mood = m; clean = c; return true;
  }
};

// Explicit fallback selected for an unresponsive sensor; raw values stay unmodified.
// Saturated darkness alone is NOT treated as a sensor fault.
struct LightControl {
  bool automatic = true;
  void setAutomatic(bool enabled, Pet& pet, uint32_t now) {
    automatic = enabled;
    pet.lightPending = false;
    if (!automatic) { pet.dark = false; pet.darkAt = now; }
  }
  void observe(Pet& pet, uint16_t raw, uint32_t now) {
    if (automatic) pet.observeLight(raw, now);
    else { pet.dark = false; pet.lightPending = false; }
  }
};

struct MotionGate {
  uint32_t bootAt = 0, greetedAt = 0, pendingAt = 0;
  bool ready = false, previous = false, greeted = false, pending = false;
  void begin(uint32_t now) {
    bootAt = now; ready = previous = greeted = pending = false;
  }
  bool update(bool high, bool awake, bool idle, uint32_t now) {
    if (!ready && uint32_t(now - bootAt) < PIR_WARMUP_MS) {
      previous = high; pending = false; return false;
    }
    if (!ready) { ready = true; previous = false; }
    const bool rising = high && !previous;
    previous = high;
    // A sleeping pet discards motion; it must not greet stale motion after waking.
    if (!awake) { pending = false; return false; }
    if (rising) { pending = true; pendingAt = now; }
    if (!pending) return false;
    if (uint32_t(now - pendingAt) > PIR_PENDING_MS) { pending = false; return false; }
    // Briefly retain a real edge during feeding/play/cleaning or the cooldown.
    if (!idle || (greeted && uint32_t(now - greetedAt) < GREET_COOLDOWN_MS)) return false;
    pending = false; greeted = true; greetedAt = now; return true;
  }
};
}
