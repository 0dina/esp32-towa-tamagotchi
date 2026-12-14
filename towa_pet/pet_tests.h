#pragma once
#include "pet_logic.h"
#include "towa_animation.h"

// Deterministic checks run on isolated objects; never change the real pet or GPIOs.
inline bool runPetTests() {
  using namespace TowaPet;
  unsigned checks = 0, failed = 0;
  auto check = [&](bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failed; Serial.printf("TEST FAIL: %s\n", name); }
  };
  Pet p; p.begin(0);
  p.observeLight(3000, 0); p.observeLight(3000, 1999);
  check(!p.dark, "short darkness does not sleep");
  p.observeLight(3000, 2000);
  check(p.rest(2000) == Rest::Drowsy, "darkness enters drowsy");
  check(p.rest(4999) == Rest::Drowsy && p.rest(5000) == Rest::Sleep, "drowsy then sleep");
  p.observeLight(1700, 5100);
  check(p.dark, "hysteresis keeps darkness");
  p.observeLight(800, 5200); p.observeLight(800, 5999);
  check(p.dark, "brief brightness does not wake");
  p.observeLight(800, 6000);
  check(!p.dark, "sustained brightness wakes");
  p.observeLight(3000, 6100); p.observeLight(1700, 6200); p.observeLight(3000, 9000);
  check(!p.dark, "interrupted darkness resets timer");
  p.perform(Action::Feed, 10000);
  check(p.food == 95 && p.mood == 78 && p.clean == 83, "feeding changes stats");
  p.tick(11333); check(p.action == Action::Feed, "feeding not ended early");
  p.tick(11334); check(p.action == Action::None, "feeding completes at 1.5x");
  p.perform(Action::Play, 12000);
  check(p.food == 91 && p.mood == 98 && p.clean == 80, "play changes stats");
  p.perform(Action::Clean, 13000);
  check(p.clean == 100 && p.mood == 100, "cleaning clamps to 100");
  p.food = 0; p.clean = 1; p.mood = 0; p.perform(Action::Play, 14000);
  check(p.food == 0 && p.clean == 0 && p.needsCare(), "stats never underflow");
  p.food = 100; p.perform(Action::Feed, 15000);
  check(p.food == 100, "food never overflows");
  Pet decay; decay.begin(0); decay.tick(120000);
  check(decay.food == 71 && decay.mood == 73 && decay.clean == 83, "two-minute decay");
  decay.dark = true; decay.tick(180000);
  check(decay.food == 70 && decay.mood == 74, "sleep decay is slower");
  Pet stored; check(stored.load(decay.packed()) && stored.packed() == decay.packed(), "saved stats round-trip");
  check(!stored.load(0xffffffffu) && !stored.load(0x010000ffu), "invalid storage rejected");
  Pet wrap; wrap.begin(0xfffffff0u); wrap.perform(Action::Play, 0xfffffff0u);
  wrap.tick(uint32_t(0xfffffff0u + actionMs(1700)));
  check(wrap.action == Action::None, "action timer survives millis wrap");
  Debouncer b; b.begin(false, 0);
  check(!b.update(true, 10) && !b.update(false, 15) && !b.update(true, 20), "contact bounce ignored");
  check(!b.update(true, 49) && b.update(true, 50), "stable press accepted");
  check(!b.update(true, 500), "held button fires once");
  b.update(false, 501); b.update(false, 531); b.update(true, 600);
  check(b.update(true, 630), "next press accepted");
  MotionGate gate; gate.begin(0);
  check(!gate.update(true, true, true, 59999), "PIR warmup suppresses greeting");
  check(gate.update(true, true, true, 60000), "PIR ready high greets once");
  check(!gate.update(true, true, true, 70000), "held PIR does not repeat");
  gate.update(false, true, true, 70100);
  check(!gate.update(true, false, true, 70200), "sleep ignores PIR");
  gate.update(false, true, true, 70300);
  check(gate.update(true, true, true, 70400), "new motion greets");
  gate.update(false, true, true, 70500);
  check(!gate.update(true, true, true, 70600), "greeting cooldown");
  check(gate.update(false, true, true, 72400), "recent edge delivered after two-second cooldown");
  check(!gate.update(false, true, true, 75000), "queued edge delivered only once");
  MotionGate busy; busy.begin(0);
  check(!busy.update(true, true, false, 60000), "motion waits while feeding");
  check(busy.update(true, true, true, 61000), "motion greets immediately after feeding");
  check(!busy.update(true, true, true, 65000), "held PIR never repeats after action");
  MotionGate expired; expired.begin(0);
  expired.update(true, true, false, 60000);
  check(!expired.update(false, true, true, 62001), "old queued motion expires");
  MotionGate sleepy; sleepy.begin(0);
  sleepy.update(true, true, false, 60000);
  sleepy.update(true, false, true, 60500);
  check(!sleepy.update(true, true, true, 61000), "sleep cancels queued motion");
  MotionGate wrapGate; wrapGate.begin(0xffff0000u);
  check(wrapGate.update(true, true, true, 0xfffffff0u), "motion before millis rollover");
  wrapGate.update(false, true, true, 5);
  check(!wrapGate.update(true, true, true, 20), "cooldown across rollover");
  check(wrapGate.update(true, true, true, 1984), "queued motion across rollover");
  Debouncer fastPir; fastPir.debounceMs = PIR_DEBOUNCE_MS; fastPir.begin(false, 0);
  fastPir.update(true, 100);
  check(!fastPir.update(true, 129) && fastPir.update(true, 130), "PIR qualifies in thirty milliseconds");
  Pet manualPet; manualPet.begin(0); manualPet.dark = true;
  LightControl control; control.setAutomatic(false, manualPet, 1000);
  check(!manualPet.dark && !manualPet.lightPending, "manual awake exits sleep");
  control.observe(manualPet, 4095, 20000);
  check(!manualPet.dark, "manual awake ignores saturated input without changing it");
  MotionGate manualGate; manualGate.begin(0);
  check(manualGate.update(true, !manualPet.dark, true, 60000), "manual awake allows actual motion greeting");
  control.setAutomatic(true, manualPet, 61000);
  control.observe(manualPet, 4095, 61000); control.observe(manualPet, 4095, 62999);
  check(!manualPet.dark, "auto re-enable restarts dark debounce");
  control.observe(manualPet, 4095, 63000);
  check(manualPet.dark, "auto light still sleeps on sustained darkness");
  control.observe(manualPet, 500, 64000); control.observe(manualPet, 500, 64800);
  check(!manualPet.dark, "auto light still wakes in brightness");
  check(animationTime(1000) == 1500 && actionMs(2000) == 1334, "animation speed is 150 percent");
  for (uint8_t s = 0; s < TOWA_EXPRESSION_COUNT; ++s) {
    const auto& sequence = TOWA_MOTIONS[s];
    uint32_t sum = 0;
    for (uint8_t i = 0; i < sequence.count; ++i) sum += sequence.steps[i].ms;
    check(sum == sequence.duration, "animation sequence timing");
    const auto pose = towaSampleMotion(static_cast<TowaExpression>(s), sequence.duration);
    check(pose.bitmap != nullptr && pose.finished == !sequence.loop, "animation loop/end boundary");
  }
  Serial.printf("SELFTEST %s checks=%u failed=%u\n", failed ? "FAIL" : "PASS", checks, failed);
  return failed == 0;
}