// panel_display.h - runs the display: draws the pages, handles touches, switches it off.
//
// Used by: camper_io, which passes the bytes of the serial port in both directions.
// Combines nextion_link.h (bytes), ui.h (pages) and power.h (when to switch off).
#pragma once

#include "nextion_link.h"
#include "panel.h"
#include "power.h"
#include "ui.h"

namespace camper {

class PanelDisplay {
 public:
  /// write: puts bytes on the serial port to the display.
  PanelDisplay(Panel &panel, std::function<void(const std::string &)> write, uint32_t now_ms = 0);

  void receive(uint8_t byte, uint32_t now_ms);
  /// Call from loop().
  void tick(uint32_t now_ms);

  /// True while somebody can see the pages.
  bool on() const { return power_.on(); }
  const NextionLink &link() const { return link_; }
  Ui &ui() { return ui_; }

 private:
  static constexpr uint32_t REFRESH_MS = 500;
  static constexpr uint32_t HEARTBEAT_MS = 2000;   // notice a display that is gone
  static constexpr uint32_t RTC_WRITE_MS = 86400000;

  void on_touch_(int x, int y, bool pressed);
  void read_clock_();
  void on_number_(const std::string &command, int32_t value);
  void write_clock_();
  int brightness_() const;

  Panel &panel_;
  NextionLink link_;
  Ui ui_;
  ScreenPower power_;
  uint32_t now_ms_ = 0;

  Scene shown_;            // picture on the display
  bool have_picture_ = false;
  uint32_t drawn_ms_ = 0, heartbeat_ms_ = 0;
  int shown_brightness_ = -1;

  // Clock chip of the display, which keeps the time while the panel has no power.
  int rtc_first_second_ = -1;
  DateTime rtc_{};
  bool rtc_written_ = false;
  int64_t rtc_offset_ = 0;  // UTC minus our own seconds counter, at the last write
  uint32_t rtc_write_ms_ = 0;
};

}  // namespace camper
