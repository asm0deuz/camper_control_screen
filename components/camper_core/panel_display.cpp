// panel_display.cpp - see panel_display.h.
#include "panel_display.h"

#include <cstdlib>

namespace camper {

PanelDisplay::PanelDisplay(Panel &panel, std::function<void(const std::string &)> write, uint32_t now_ms)
    : panel_(panel), link_(std::move(write)), ui_(panel), power_(now_ms) {
  link_.on_ready = [this] {
    have_picture_ = false;
    shown_brightness_ = -1;
    if (panel_.state.epoch == 0) read_clock_();
  };
  // Without a display nobody can stop the pump. A planned sleep does not come here.
  link_.on_lost = [this] { panel_.pump.link_lost(false); };
  link_.on_wake = [this] { power_.touch(now_ms_); };
  link_.on_touch = [this](int x, int y, bool pressed) { on_touch_(x, y, pressed); };
  link_.on_number = [this](const std::string &command, int32_t value) { on_number_(command, value); };
}

void PanelDisplay::receive(uint8_t byte, uint32_t now_ms) {
  now_ms_ = now_ms;
  link_.receive(byte, now_ms);
}

void PanelDisplay::on_touch_(int x, int y, bool pressed) {
  if (pressed) {
    if (power_.touch(now_ms_)) ui_.press(x, y, now_ms_);
  } else {
    power_.release();
    ui_.release(x, y, now_ms_);
  }
}

int PanelDisplay::brightness_() const {
  const Settings &s = panel_.settings;
  const int day = s.effective(SettingId::BRIGHTNESS);
  if (!s.get(SettingId::NIGHT_MODE) || panel_.state.epoch == 0) return day;
  const DateTime t = local_time(panel_.state.epoch, s.get(SettingId::TIME_ZONE));
  const bool night = is_night(t.hour * 60 + t.minute, s.get(SettingId::NIGHT_START), s.get(SettingId::NIGHT_END));
  return night ? s.effective(SettingId::NIGHT_BRIGHTNESS) : day;
}

void PanelDisplay::tick(uint32_t now_ms) {
  now_ms_ = now_ms;
  const Settings &s = panel_.settings;
  const SystemState &state = panel_.state;
  const bool main_off = state.main_known && !state.main_on;
  const bool on = power_.tick(now_ms, s.effective(SettingId::SCREEN_OFF_S) * 1000,
                              main_off && s.effective(SettingId::SLEEP_ON_MAIN_OFF) != 0,
                              state.update == UpdateState::INSTALLING);
  if (!on) {
    link_.sleep();
  } else if (link_.sleeping()) {
    link_.wake();
  }
  link_.tick(now_ms);
  ui_.tick(now_ms);
  // Only draw when the last picture is complete, so that a slow display skips pictures
  // instead of falling behind.
  if (!on || !link_.connected() || !link_.idle()) return;

  const int brightness = brightness_();
  if (brightness != shown_brightness_) {
    shown_brightness_ = brightness;
    link_.send("dim=" + std::to_string(brightness));
  }
  if (!have_picture_ || ui_.dirty() || now_ms - drawn_ms_ >= REFRESH_MS) {
    drawn_ms_ = now_ms;
    const Scene &scene = ui_.build(now_ms);
    for (auto &command : draw_commands(have_picture_ ? &shown_ : nullptr, scene, theme::PAGE))
      link_.send(std::move(command));
    shown_ = scene;
    have_picture_ = true;
  }
  write_clock_();
  if (link_.idle() && now_ms - heartbeat_ms_ >= HEARTBEAT_MS) {
    heartbeat_ms_ = now_ms;
    link_.send("get dp");  // any question will do: it is the answer that counts
  }
}

// --------------------------------------------------------- clock of the display ---

// The seconds are read before and after the rest: if they went back to 0 in between,
// the parts do not belong together.
void PanelDisplay::read_clock_() {
  rtc_first_second_ = -1;
  for (const char *c : {"get rtc5", "get rtc0", "get rtc1", "get rtc2", "get rtc3", "get rtc4", "get rtc5"})
    link_.send(c);
}

void PanelDisplay::on_number_(const std::string &command, int32_t value) {
  if (command.rfind("get rtc", 0) != 0) return;
  switch (command.back()) {
    case '0': rtc_.year = value; return;
    case '1': rtc_.month = value; return;
    case '2': rtc_.day = value; return;
    case '3': rtc_.hour = value; return;
    case '4': rtc_.minute = value; return;
    default: break;
  }
  if (rtc_first_second_ < 0) {
    rtc_first_second_ = value;
    return;
  }
  if (value < rtc_first_second_) return read_clock_();
  rtc_.second = value;
  // The internet may have been faster. An empty clock battery gives a date before 2026,
  // which set_time() refuses.
  if (panel_.state.epoch == 0) panel_.set_time(epoch_from_local(rtc_, 4));  // zone 4 is UTC
}

void PanelDisplay::write_clock_() {
  const int64_t epoch = panel_.state.epoch;
  if (epoch == 0) return;
  // Different by more than 2 s from what our own counter expects: the clock was set.
  const int64_t offset = epoch - now_ms_ / 1000;
  if (rtc_written_ && std::llabs(offset - rtc_offset_) <= 2 && now_ms_ - rtc_write_ms_ < RTC_WRITE_MS) return;
  const DateTime t = civil_from_epoch(epoch);
  if (t.second >= 50) return;  // the minute must not end between the commands below
  rtc_written_ = true;
  rtc_offset_ = offset;
  rtc_write_ms_ = now_ms_;
  // Day 1 first, because the old day may not exist in the new month.
  const int parts[][2] = {{2, 1}, {0, t.year}, {1, t.month}, {2, t.day}, {3, t.hour}, {4, t.minute}, {5, t.second}};
  for (const auto &[number, value] : parts) link_.send("rtc" + std::to_string(number) + "=" + std::to_string(value));
}

}  // namespace camper
