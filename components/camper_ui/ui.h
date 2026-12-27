// ui.h - all pages of the panel.
//
// Used by: camper_screen and camper_sim. Reads the ScreenModel and sends commands to
// it; knows nothing about Modbus, pins or probe types.
//
// How a page works: build_*() creates its widgets once and registers small functions
// in refreshers_ that update the texts twice a second. A page is built again only when
// another page is opened or the list of probes changes.
#pragma once

#include <lvgl.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "esphome/components/camper_core/display_text.h"
#include "esphome/components/camper_core/screen_model.h"

namespace camper {

enum class Page : uint8_t {
  HOME, ENERGY, GRAPH, GPS, SETTINGS,             // buttons at the bottom
  PROBES, PROBE, POWER, FEATURES, CLOCK, UPDATES  // below Settings
};

/// What the pages need from the hardware they run on.
struct UiHooks {
  std::string version;                              // firmware of the screen itself
  bool can_deep_sleep = false;                      // false hides the deep sleep setting
  std::function<int64_t()> epoch;                   // UTC time of the screen's own clock
  std::function<std::string()> update_status;       // text about the screen's own update
  std::function<void()> update_screen;              // look for and install new firmware
  std::function<void()> open_upload;                // development upload to the screen
};

class Ui {
 public:
  Ui(ScreenModel &model, UiHooks hooks) : model_(model), hooks_(std::move(hooks)) {}

  /// Create the header, the page area and the buttons at the bottom of an LVGL screen.
  void begin(lv_obj_t *screen);
  /// Update the texts and carry out page changes. Call from loop().
  void tick(uint32_t now_ms);

  void show(Page page);
  void show_graph(HistoryKey key, Range range);
  void show_probe(uint8_t probe_id);
  /// Cover everything with an invisible layer that swallows touches. Used while the
  /// screen is dark, so that the touch that wakes it cannot press a button.
  void set_shield(bool on);

 private:
  using Action = std::function<void()>;

  // --- ui.cpp: frame, home, energy, GPS ---
  void rebuild_();
  void refresh_frame_();
  void build_message_(const char *text);
  void build_home_();
  void build_energy_();
  void build_gps_();
  void pump_tile_();
  void tile_(lv_obj_t *parent, const ChannelView &channel);
  // --- ui_graph.cpp ---
  void build_graph_();
  void draw_graph_(const Graph &graph);
  void step_graph_channel_(int direction);
  // --- ui_settings.cpp ---
  void build_settings_();
  void build_probes_();
  void build_probe_();
  void build_power_();
  void build_features_();
  void build_clock_();
  void build_updates_();
  void setting_row_(SettingId id);
  int32_t shown_setting_(SettingId id) const;
  void change_setting_(SettingId id, int32_t value);

  // --- building blocks ---
  lv_obj_t *box_(lv_obj_t *parent, lv_color_t color, int radius);
  lv_obj_t *label_(lv_obj_t *parent, const std::string &text, const lv_font_t *font, lv_color_t color);
  lv_obj_t *button_(lv_obj_t *parent, const std::string &text, Action action, bool primary = false);
  lv_obj_t *row_(lv_obj_t *parent);
  void title_(const std::string &text, Page back);
  /// A row with a name on the left and a text that is kept up to date on the right.
  lv_obj_t *info_row_(lv_obj_t *parent, const std::string &name, std::function<std::string()> value);
  /// A row with - and + buttons around a value.
  void stepper_row_(const std::string &name, std::function<std::string()> value, std::function<void(int)> step);
  void switch_row_(const std::string &name, std::function<bool()> value, std::function<void(bool)> change);
  /// Run action when obj is clicked. repeat: also again and again while it is held.
  void on_click_(lv_obj_t *obj, Action action, bool repeat = false);
  void confirm_(const std::string &question, const std::string &yes, Action action);
  void toast_(const std::string &text);
  /// Keep a label equal to a text.
  void bind_text_(lv_obj_t *label, std::function<std::string()> text);
  void refresh_(Action action) { refreshers_.push_back(std::move(action)); }

  const ChannelView *channel_(HistoryKey key) const;
  /// The reading of a channel, or "no trusted value" while the link is lost.
  Reading reading_(HistoryKey key) const;

  ScreenModel &model_;
  UiHooks hooks_;
  uint32_t now_ms_ = 0, refreshed_ms_ = 0, toast_until_ms_ = 0;

  Page page_ = Page::HOME;
  bool rebuild_needed_ = true;
  uint32_t built_layout_ = 0;  // what the current page was built from
  bool built_ready_ = false, built_mismatch_ = false, built_pump_ = false;
  std::vector<Action> refreshers_;

  lv_obj_t *clock_ = nullptr, *date_ = nullptr, *icons_ = nullptr;
  lv_obj_t *banner_ = nullptr, *content_ = nullptr, *nav_ = nullptr;
  lv_obj_t *toast_box_ = nullptr, *shield_ = nullptr;

  HistoryKey graph_key_ = 0;
  Range graph_range_ = Range::DAY;
  bool graph_requested_ = false, graph_drawn_ = false;
  uint32_t graph_ms_ = 0;
  lv_obj_t *chart_ = nullptr, *chart_area_ = nullptr, *chart_note_ = nullptr;

  uint8_t probe_id_ = 0;
  DateTime edit_time_{};
  /// Values just chosen by the user, shown until the I/O node confirms them.
  struct Pending {
    int32_t value;
    uint32_t at_ms;
  };
  std::map<SettingId, Pending> pending_;
};

/// Colours of the dark theme. Dark, because the panel is used at night in one room.
namespace theme {
inline lv_color_t page() { return lv_color_hex(0x0B0B0B); }
inline lv_color_t card() { return lv_color_hex(0x191919); }
inline lv_color_t control() { return lv_color_hex(0x303030); }
inline lv_color_t text() { return lv_color_hex(0xEFEFEF); }
inline lv_color_t dim() { return lv_color_hex(0x9C9C9C); }
inline lv_color_t line() { return lv_color_hex(0x303030); }
inline lv_color_t accent() { return lv_color_hex(0x257DE0); }
inline lv_color_t series() { return lv_color_hex(0x338CED); }
inline lv_color_t series_dim() { return lv_color_hex(0x24507F); }  // lowest and highest values
inline lv_color_t good() { return lv_color_hex(0x0AAC23); }
inline lv_color_t warning() { return lv_color_hex(0xFBB315); }
}  // namespace theme

/// Change a label only if its text differs, so that nothing is redrawn needlessly.
void set_text(lv_obj_t *label, const std::string &text);

}  // namespace camper
