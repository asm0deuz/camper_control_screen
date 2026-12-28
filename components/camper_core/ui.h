// ui.h - the pages of the panel and what happens when they are touched.
//
// Used by: panel_display.h. Depends on: panel.h (what to show), scene.h (how to draw).
//
// build() describes the complete current page. There are no widgets that must be kept
// up to date: whatever changed is found by comparing the new page with the last one.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "panel.h"
#include "scene.h"

namespace camper {

enum class Page : uint8_t { HOME, ENERGY, GRAPH, GPS, SETTINGS, PROBES, PROBE, POWER, FEATURES, CLOCK, UPDATES, WIFI, KEYBOARD };

/// Colours. Text on card has a contrast of at least 6:1.
namespace theme {
inline constexpr uint16_t PAGE = rgb(0x0B0B0B);
inline constexpr uint16_t CARD = rgb(0x191919);
inline constexpr uint16_t CONTROL = rgb(0x303030);  // anything that can be pressed
inline constexpr uint16_t PRESSED = rgb(0x5A5A5A);
inline constexpr uint16_t LINE = rgb(0x3A3A3A);
inline constexpr uint16_t TEXT = rgb(0xEFEFEF);
inline constexpr uint16_t DIM = rgb(0x9C9C9C);
inline constexpr uint16_t ACCENT = rgb(0x257DE0);
inline constexpr uint16_t SERIES = rgb(0x338CED);
inline constexpr uint16_t SERIES_DIM = rgb(0x24507F);
inline constexpr uint16_t WARNING = rgb(0xFBB315);
}  // namespace theme

class Ui {
 public:
  explicit Ui(Panel &panel) : panel_(panel) {}

  void show(Page page);
  void show_graph(HistoryKey key, Range range);
  void show_probe(uint8_t probe_id);
  Page page() const { return page_; }

  /// Describe the current page. Touches then refer to this page.
  const Scene &build(uint32_t now_ms);
  /// True if something changed since build() that should be visible at once.
  bool dirty() const { return dirty_; }

  void press(int x, int y, uint32_t now_ms);
  /// Buttons act when they are released. Moving off a button first cancels it.
  void release(int x, int y, uint32_t now_ms);
  /// Repeats + and - while they are held. Call regularly.
  void tick(uint32_t now_ms);

 private:
  using Action = std::function<void()>;
  /// One value of one probe.
  struct ChannelRef {
    size_t index;  // in the registry
    uint8_t number;
    const Probe *probe;
    const Channel *channel;
    HistoryKey key() const { return history_key(probe->info().id, number); }
  };
  /// One line of a list page.
  struct Row {
    enum class Kind : uint8_t { INFO, STEPPER, SWITCH, LINK, BUTTON, NOTE, CHOICES } kind;
    std::string name;
    std::string value;
    std::string sub;                // LINK: second line
    Action action;                  // not for STEPPER
    std::function<void(int)> step;  // STEPPER: -1 or +1. CHOICES: number of the choice
    bool on = false;                // SWITCH: its state. BUTTON: important
    std::vector<std::string> choices{};
    int chosen = -1;
  };
  struct Confirm {
    std::string question, yes;
    Action action;
  };

  // Building blocks (ui.cpp)
  uint16_t control_color_(const Rect &rect, uint16_t color) const { return rect == pressed_ ? theme::PRESSED : color; }
  void touch_(Rect rect, Action action);
  void button_(Rect rect, const std::string &text, Action action, bool active = false, Font font = Font::NORMAL);
  void value_(Rect rect, const std::string &text, Font font, uint16_t color);
  void message_(const std::string &text);
  /// Choose the visible part of count things. Adds nothing to the page itself.
  std::pair<int, int> visible_(int count, int per_page);
  void list_(const std::string &title, const std::vector<Row> &rows, const Action &back = nullptr);
  void draw_row_(Rect rect, const Row &row);

  // Frame and pages
  void frame_();
  void build_confirm_();
  void build_home_();
  void tile_(Rect rect, const ChannelRef &c);
  void pump_tile_(Rect rect);
  void main_tile_(Rect rect);
  void build_energy_();
  void build_gps_();
  // Graph (ui_graph.cpp)
  void build_graph_();
  void draw_chart_(Rect card, const ChannelRef &c);
  void step_graph_channel_(int direction);
  // Settings (ui_settings.cpp)
  Row setting_row_(SettingId id);
  std::vector<Row> setting_rows_(SettingPage page);
  void change_setting_(SettingId id, int32_t value);
  void build_settings_();
  void build_probes_();
  void build_probe_();
  void build_power_();
  void build_features_();
  void build_clock_();
  void build_updates_();

  // Wi-Fi (ui_wifi.cpp)
  enum class Keys : uint8_t { LOWER, UPPER, DIGITS, SYMBOLS };
  void build_wifi_();
  void build_keyboard_();
  /// Open the keyboard for the name of a network, or for the password of `network`.
  void type_(bool name, std::string network, bool secured);
  void key_(char c);
  void typed_done_();

  std::vector<ChannelRef> channels_() const;
  Reading reading_(const ChannelRef &c) const { return panel_.registry.read(c.index, c.number, now_ms_); }
  int zone_() const { return panel_.settings.get(SettingId::TIME_ZONE); }
  void confirm_(std::string question, std::string yes, Action action);
  void toast_(std::string text);

  Panel &panel_;
  Scene scene_;
  uint32_t now_ms_ = 0;
  bool dirty_ = true;
  Page page_ = Page::HOME;
  Rect content_;      // free area for the page, set by frame_()
  int part_ = 0;      // which part of a page that is longer than the screen
  int parts_ = 1;

  HistoryKey graph_key_ = 0;
  Range graph_range_ = Range::DAY;
  int graph_touch_x_ = -1;  // where the graph was touched, -1 = not
  uint8_t probe_id_ = 0;
  DateTime edit_time_{};
  std::string typed_, wifi_name_;
  bool typing_name_ = false;
  bool wifi_secured_ = true;  // an empty password cannot be right
  Keys keys_ = Keys::LOWER;

  Confirm confirm_box_;  // open if it has an action
  std::string toast_text_;
  uint32_t toast_ms_ = 0;

  Rect pressed_;  // w = 0: nothing is pressed
  Hit pressed_hit_;
  int press_x_ = 0;
  uint32_t repeat_ms_ = 0;
  int repeats_ = 0;
};

}  // namespace camper
