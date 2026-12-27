// ui.cpp - frame around the pages, building blocks, and the Home, Energy and GPS
// pages. See ui.h.
#include "ui.h"

#include <cstring>

namespace camper {

namespace {
constexpr uint32_t REFRESH_MS = 500;
constexpr uint32_t TOAST_MS = 3000;
constexpr int GAP_PX = 8;

struct NavItem {
  Page page;
  const char *icon;
  const char *name;
};
constexpr NavItem NAV[] = {
    {Page::HOME, LV_SYMBOL_HOME, "Home"},
    {Page::ENERGY, LV_SYMBOL_CHARGE, "Energy"},
    {Page::GRAPH, LV_SYMBOL_IMAGE, "Graphs"},
    {Page::GPS, LV_SYMBOL_GPS, "GPS"},
    {Page::SETTINGS, LV_SYMBOL_SETTINGS, "Settings"},
};

/// The bottom button that belongs to a page.
Page main_page(Page page) { return page > Page::SETTINGS ? Page::SETTINGS : page; }
}  // namespace

void set_text(lv_obj_t *label, const std::string &text) {
  if (strcmp(lv_label_get_text(label), text.c_str()) != 0) lv_label_set_text(label, text.c_str());
}

// ----------------------------------------------------------- building blocks ---

lv_obj_t *Ui::box_(lv_obj_t *parent, lv_color_t color, int radius) {
  lv_obj_t *box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_style_bg_color(box, color, 0);
  lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(box, radius, 0);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  return box;
}

lv_obj_t *Ui::label_(lv_obj_t *parent, const std::string &text, const lv_font_t *font, lv_color_t color) {
  lv_obj_t *label = lv_label_create(parent);
  lv_label_set_text(label, text.c_str());
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, color, 0);
  return label;
}

void Ui::on_click_(lv_obj_t *obj, Action action, bool repeat) {
  // The action lives as long as the widget: LVGL reports when it is deleted.
  auto *stored = new Action(std::move(action));  // NOLINT
  auto run = [](lv_event_t *e) { (*static_cast<Action *>(lv_event_get_user_data(e)))(); };
  lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(obj, run, repeat ? LV_EVENT_SHORT_CLICKED : LV_EVENT_CLICKED, stored);
  if (repeat) lv_obj_add_event_cb(obj, run, LV_EVENT_LONG_PRESSED_REPEAT, stored);
  lv_obj_add_event_cb(
      obj, [](lv_event_t *e) { delete static_cast<Action *>(lv_event_get_user_data(e)); }, LV_EVENT_DELETE, stored);
}

lv_obj_t *Ui::button_(lv_obj_t *parent, const std::string &text, Action action, bool primary) {
  lv_obj_t *button = box_(parent, primary ? theme::accent() : theme::control(), 8);
  lv_obj_set_size(button, parent == content_ ? LV_PCT(100) : LV_SIZE_CONTENT, 48);  // 48 px is about 7 mm, enough for a finger
  lv_obj_set_style_pad_hor(button, 16, 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_60, LV_STATE_PRESSED);
  lv_obj_center(label_(button, text, &lv_font_montserrat_20, theme::text()));
  if (action) on_click_(button, std::move(action));
  return button;
}

lv_obj_t *Ui::row_(lv_obj_t *parent) {
  lv_obj_t *row = box_(parent, theme::card(), 8);
  lv_obj_set_size(row, LV_PCT(100), 56);  // room for two lines of text
  lv_obj_set_style_pad_hor(row, 12, 0);
  lv_obj_set_style_pad_column(row, GAP_PX, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return row;
}

void Ui::title_(const std::string &text, Page back) {
  lv_obj_t *row = box_(content_, theme::page(), 0);
  lv_obj_set_size(row, LV_PCT(100), 48);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 12, 0);
  button_(row, LV_SYMBOL_LEFT, [this, back] { show(back); });
  label_(row, text, &lv_font_montserrat_20, theme::text());
}

void Ui::bind_text_(lv_obj_t *label, std::function<std::string()> text) {
  set_text(label, text());
  refresh_([label, text = std::move(text)] { set_text(label, text()); });
}

lv_obj_t *Ui::info_row_(lv_obj_t *parent, const std::string &name, std::function<std::string()> value) {
  lv_obj_t *row = row_(parent);
  lv_obj_set_flex_grow(label_(row, name, &lv_font_montserrat_20, theme::dim()), 1);
  bind_text_(label_(row, "", &lv_font_montserrat_20, theme::text()), std::move(value));
  return row;
}

void Ui::stepper_row_(const std::string &name, std::function<std::string()> value, std::function<void(int)> step) {
  lv_obj_t *row = row_(content_);
  lv_obj_t *caption = label_(row, name, &lv_font_montserrat_20, theme::text());
  lv_obj_set_flex_grow(caption, 1);
  lv_label_set_long_mode(caption, LV_LABEL_LONG_MODE_WRAP);
  on_click_(button_(row, LV_SYMBOL_MINUS, nullptr), [step] { step(-1); }, true);
  lv_obj_t *text = label_(row, "", &lv_font_montserrat_20, theme::text());
  lv_obj_set_width(text, 104);
  lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
  bind_text_(text, std::move(value));
  on_click_(button_(row, LV_SYMBOL_PLUS, nullptr), [step] { step(1); }, true);
}

void Ui::switch_row_(const std::string &name, std::function<bool()> value, std::function<void(bool)> change) {
  lv_obj_t *row = row_(content_);
  lv_obj_set_flex_grow(label_(row, name, &lv_font_montserrat_20, theme::text()), 1);
  lv_obj_t *toggle = lv_switch_create(row);
  lv_obj_set_size(toggle, 64, 36);
  lv_obj_set_style_bg_color(toggle, theme::control(), LV_PART_MAIN);
  lv_obj_set_style_bg_color(toggle, theme::accent(), static_cast<int>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(toggle, theme::text(), LV_PART_KNOB);
  // The switch itself only shows the state. A press on the row asks for a change, and
  // the switch moves when the I/O node has really done it.
  lv_obj_remove_flag(toggle, LV_OBJ_FLAG_CLICKABLE);
  auto sync = [toggle, value] { lv_obj_set_state(toggle, LV_STATE_CHECKED, value()); };
  sync();
  refresh_(sync);
  on_click_(row, [value, change = std::move(change)] { change(!value()); });
}

void Ui::confirm_(const std::string &question, const std::string &yes, Action action) {
  lv_obj_t *dim = box_(lv_layer_top(), lv_color_black(), 0);
  lv_obj_set_size(dim, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_opa(dim, LV_OPA_70, 0);
  lv_obj_add_flag(dim, LV_OBJ_FLAG_CLICKABLE);  // nothing behind it can be pressed
  lv_obj_t *box = box_(dim, theme::card(), 12);
  lv_obj_set_size(box, 420, LV_SIZE_CONTENT);
  lv_obj_center(box);
  lv_obj_set_style_pad_all(box, 20, 0);
  lv_obj_set_style_pad_row(box, 20, 0);
  lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
  lv_obj_t *text = label_(box, question, &lv_font_montserrat_20, theme::text());
  lv_obj_set_width(text, LV_PCT(100));
  lv_obj_t *buttons = box_(box, theme::card(), 0);
  lv_obj_set_size(buttons, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(buttons, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(buttons, 12, 0);
  // Deleted a moment later, because a button may not delete itself while it is pressed.
  button_(buttons, "Cancel", [dim] { lv_obj_delete_async(dim); });
  button_(
      buttons, yes,
      [dim, action = std::move(action)] {
        action();
        lv_obj_delete_async(dim);
      },
      true);
}

void Ui::toast_(const std::string &text) {
  set_text(lv_obj_get_child(toast_box_, 0), text);
  lv_obj_set_hidden(toast_box_, false);
  toast_until_ms_ = now_ms_ + TOAST_MS;
}

// ------------------------------------------------------------ frame and pages ---

void Ui::begin(lv_obj_t *screen) {
  lv_obj_set_style_bg_color(screen, theme::page(), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(screen, 0, 0);
  lv_obj_set_style_pad_row(screen, 0, 0);
  lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);

  lv_obj_t *header = box_(screen, theme::page(), 0);
  lv_obj_set_size(header, LV_PCT(100), 48);
  lv_obj_set_style_pad_hor(header, 12, 0);
  lv_obj_set_style_pad_column(header, 14, 0);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  clock_ = label_(header, "--:--", &lv_font_montserrat_28, theme::text());
  date_ = label_(header, "", &lv_font_montserrat_20, theme::dim());
  lv_obj_set_flex_grow(date_, 1);
  icons_ = label_(header, "", &lv_font_montserrat_20, theme::dim());

  // Dark text on yellow: warnings carry a symbol and words, never only a colour.
  banner_ = box_(screen, theme::warning(), 0);
  lv_obj_set_size(banner_, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_style_pad_hor(banner_, 12, 0);
  lv_obj_set_style_pad_ver(banner_, 6, 0);
  lv_obj_set_width(label_(banner_, "", &lv_font_montserrat_20, theme::page()), LV_PCT(100));
  lv_obj_set_hidden(banner_, true);

  content_ = box_(screen, theme::page(), 0);
  lv_obj_set_width(content_, LV_PCT(100));
  lv_obj_set_flex_grow(content_, 1);
  lv_obj_set_style_pad_hor(content_, GAP_PX, 0);
  lv_obj_set_style_pad_top(content_, 4, 0);
  lv_obj_set_style_pad_bottom(content_, 4, 0);

  nav_ = box_(screen, theme::card(), 0);
  lv_obj_set_size(nav_, LV_PCT(100), 64);
  lv_obj_set_flex_flow(nav_, LV_FLEX_FLOW_ROW);
  for (const NavItem &item : NAV) {
    lv_obj_t *button = box_(nav_, theme::card(), 0);
    lv_obj_set_height(button, LV_PCT(100));
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_flex_flow(button, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(button, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label_(button, item.icon, &lv_font_montserrat_20, theme::dim());
    label_(button, item.name, &lv_font_montserrat_16, theme::dim());
    on_click_(button, [this, page = item.page] { show(page); });
  }

  toast_box_ = box_(lv_layer_top(), theme::control(), 8);
  lv_obj_set_size(toast_box_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_all(toast_box_, 14, 0);
  lv_obj_align(toast_box_, LV_ALIGN_BOTTOM_MID, 0, -76);
  label_(toast_box_, "", &lv_font_montserrat_20, theme::text());
  lv_obj_set_hidden(toast_box_, true);

  shield_ = box_(lv_layer_sys(), theme::page(), 0);
  lv_obj_set_size(shield_, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_opa(shield_, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(shield_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_hidden(shield_, true);
}

void Ui::set_shield(bool on) {
  lv_obj_set_hidden(shield_, !on);
}

void Ui::show(Page page) {
  page_ = page;
  rebuild_needed_ = true;  // done in tick(): the pressed button is on the old page
}
void Ui::show_graph(HistoryKey key, Range range) {
  graph_key_ = key;
  graph_range_ = range;
  show(Page::GRAPH);
}
void Ui::show_probe(uint8_t probe_id) {
  probe_id_ = probe_id;
  show(Page::PROBE);
}

const ChannelView *Ui::channel_(HistoryKey key) const {
  for (const auto &c : model_.channels())
    if (c.key == key) return &c;
  return nullptr;
}

Reading Ui::reading_(HistoryKey key) const {
  const ChannelView *c = channel_(key);
  if (c == nullptr) return {};
  if (!c->enabled) return {NAN, Status::DISABLED, UINT32_MAX};
  Reading r = c->reading;
  if (!model_.connected(now_ms_) && r.status == Status::OK) r.status = Status::STALE;
  return r;
}

void Ui::tick(uint32_t now_ms) {
  now_ms_ = now_ms;
  if (built_layout_ != model_.layout_version() || built_ready_ != model_.ready() ||
      built_mismatch_ != model_.version_mismatch() || built_pump_ != model_.flag(protocol::FLAG_PUMP_FEATURE)) {
    rebuild_needed_ = true;
  }
  if (rebuild_needed_) rebuild_();
  if (model_.take_rejected()) {
    pending_.clear();
    toast_("Not possible right now");
  }
  if (toast_until_ms_ != 0 && static_cast<int32_t>(now_ms - toast_until_ms_) >= 0) {
    toast_until_ms_ = 0;
    lv_obj_set_hidden(toast_box_, true);
  }
  if (now_ms - refreshed_ms_ < REFRESH_MS) return;
  refreshed_ms_ = now_ms;
  refresh_frame_();
  for (auto &refresh : refreshers_) refresh();
}

void Ui::refresh_frame_() {
  const int64_t own = hooks_.epoch ? hooks_.epoch() : 0;
  const int64_t epoch = time_valid(own) ? own : model_.epoch();
  const int zone = model_.settings().get(SettingId::TIME_ZONE);
  set_text(clock_, clock_text(epoch, zone));
  set_text(date_, time_valid(epoch) ? date_text(epoch, zone) : "Set the clock");

  std::string icons;
  if (model_.connected(now_ms_)) {
    if (model_.flag(protocol::FLAG_LOW_BATTERY)) icons += LV_SYMBOL_BATTERY_EMPTY "  ";
    if (model_.flag(protocol::FLAG_MQTT)) icons += LV_SYMBOL_UPLOAD "  ";  // the phone gets data
    icons += model_.flag(protocol::FLAG_WIFI) ? LV_SYMBOL_WIFI : "No Wi-Fi";
  }
  set_text(icons_, icons);

  // No banner while still connecting after a start.
  const uint16_t alarms = model_.ready() ? model_.alarms(now_ms_) : 0;
  std::string text;
  for (uint8_t i = 0; i < static_cast<uint8_t>(Alarm::COUNT); i++) {
    const auto alarm = static_cast<Alarm>(i);
    if ((alarms & alarm_bit(alarm)) == 0) continue;
    text += text.empty() ? LV_SYMBOL_WARNING "  " : ", ";
    text += alarm_name(alarm);
  }
  set_text(lv_obj_get_child(banner_, 0), text);
  lv_obj_set_hidden(banner_, text.empty());
}

void Ui::rebuild_() {
  rebuild_needed_ = false;
  built_layout_ = model_.layout_version();
  built_ready_ = model_.ready();
  built_mismatch_ = model_.version_mismatch();
  built_pump_ = model_.flag(protocol::FLAG_PUMP_FEATURE);

  refreshers_.clear();  // before the widgets they point to
  chart_ = chart_area_ = chart_note_ = nullptr;
  lv_obj_clean(content_);
  lv_obj_scroll_to_y(content_, 0, LV_ANIM_OFF);
  // Most pages are a list that scrolls up and down.
  lv_obj_set_flex_flow(content_, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(content_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
  lv_obj_set_style_pad_gap(content_, GAP_PX, 0);
  lv_obj_add_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(content_, LV_DIR_VER);

  for (uint32_t i = 0; i < std::size(NAV); i++) {
    lv_obj_t *button = lv_obj_get_child(nav_, i);
    const bool active = NAV[i].page == main_page(page_);
    lv_obj_set_style_bg_color(button, active ? theme::control() : theme::card(), 0);
    for (int part = 0; part < 2; part++)
      lv_obj_set_style_text_color(lv_obj_get_child(button, part), active ? theme::text() : theme::dim(), 0);
    if (NAV[i].page == Page::GPS) {  // no GPS page while the GPS probe is off
      const ChannelView *gps = model_.find(Role::POSITION_LATITUDE);
      lv_obj_set_hidden(button, gps == nullptr || !gps->enabled);
    }
  }

  if (model_.version_mismatch()) {
    build_message_("The screen and the I/O board run different versions.\n\nUpdate the older one.");
    // The way out must stay reachable.
    if (hooks_.update_screen) button_(content_, "Update the screen", hooks_.update_screen, true);
    return;
  }
  if (!model_.ready()) return build_message_("Connecting to the I/O board...");
  switch (page_) {
    case Page::HOME: build_home_(); break;
    case Page::ENERGY: build_energy_(); break;
    case Page::GRAPH: build_graph_(); break;
    case Page::GPS: build_gps_(); break;
    case Page::SETTINGS: build_settings_(); break;
    case Page::PROBES: build_probes_(); break;
    case Page::PROBE: build_probe_(); break;
    case Page::POWER: build_power_(); break;
    case Page::FEATURES: build_features_(); break;
    case Page::CLOCK: build_clock_(); break;
    case Page::UPDATES: build_updates_(); break;
  }
  refreshed_ms_ = now_ms_ - REFRESH_MS;  // fill in the values at once
}

void Ui::build_message_(const char *text) {
  lv_obj_t *label = label_(content_, text, &lv_font_montserrat_20, theme::dim());
  lv_obj_set_width(label, LV_PCT(90));
  lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(label, 100, 0);
}

// ---------------------------------------------------------------------- Home ---

namespace {
// Three tiles next to each other: 480 px minus margins and gaps, divided by 3.
constexpr int TILE_W = (480 - 4 * GAP_PX) / 3;
constexpr int TILE_H = 102;  // three rows fit, even below a warning
}  // namespace

void Ui::tile_(lv_obj_t *parent, const ChannelView &c) {
  lv_obj_t *tile = box_(parent, theme::card(), 10);
  lv_obj_set_size(tile, TILE_W, TILE_H);
  lv_obj_set_style_pad_all(tile, 10, 0);
  lv_obj_t *caption = label_(tile, c.role == Role::WASTE_FULL ? "Waste water" : c.name, &lv_font_montserrat_16, theme::dim());
  lv_obj_set_width(caption, LV_PCT(100));
  lv_label_set_long_mode(caption, LV_LABEL_LONG_MODE_DOTS);

  lv_obj_t *value = label_(tile, "", &lv_font_montserrat_28, theme::text());
  lv_obj_align(value, LV_ALIGN_LEFT_MID, 0, 2);
  lv_obj_t *note = label_(tile, "", &lv_font_montserrat_16, theme::dim());
  lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 0, 0);

  lv_obj_t *bar = nullptr;
  if (c.quantity == Quantity::LEVEL) {
    bar = lv_bar_create(tile);
    lv_obj_set_size(bar, LV_PCT(100), 10);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_bar_set_range(bar, 0, 100);
    lv_obj_set_style_radius(bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, 3, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar, theme::control(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, theme::series(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
  }

  refresh_([this, value, note, bar, key = c.key, q = c.quantity, role = c.role] {
    const Reading r = reading_(key);
    const bool ok = r.status == Status::OK;
    std::string text = value_text(r, q);
    if (role == Role::WASTE_FULL && ok) text = r.value >= 0.5 ? "Full" : "OK";
    set_text(value, text);
    // A good value needs no explanation; a missing one does.
    // Without connection the banner explains it once for all tiles.
    set_text(note, ok || !model_.connected(now_ms_) ? "" : status_text(r));
    if (bar != nullptr) {
      lv_obj_set_hidden(bar, !ok);
      if (ok) lv_bar_set_value(bar, static_cast<int32_t>(std::lround(r.value)), LV_ANIM_OFF);
    }
  });
  if (c.history) on_click_(tile, [this, key = c.key] { show_graph(key, Range::DAY); });
}

void Ui::pump_tile_() {
  lv_obj_t *pump = box_(content_, theme::control(), 10);
  lv_obj_set_size(pump, TILE_W, TILE_H);
  lv_obj_set_style_pad_all(pump, 10, 0);
  label_(pump, "Water pump", &lv_font_montserrat_16, theme::text());
  lv_obj_t *pump_state = label_(pump, "", &lv_font_montserrat_28, theme::text());
  lv_obj_align(pump_state, LV_ALIGN_LEFT_MID, 0, 2);
  lv_obj_t *left = label_(pump, "", &lv_font_montserrat_16, theme::text());
  lv_obj_align(left, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  // Shows the state reported by the I/O board, never the state that was asked for.
  refresh_([this, pump, pump_state, left] {
    const bool on = model_.flag(protocol::FLAG_PUMP_ON);
    set_text(pump_state, !model_.connected(now_ms_) ? "--" : on ? "On" : "Off");
    set_text(left, on ? "Off in " + age_text(model_.pump_remaining() * 1000u) : "Tap to start");
    lv_obj_set_style_bg_color(pump, on ? theme::accent() : theme::control(), 0);
  });
  on_click_(pump, [this] {
    model_.send(protocol::Command::SET_PUMP, 0, model_.flag(protocol::FLAG_PUMP_ON) ? 0 : 1);
  });
}

void Ui::build_home_() {
  lv_obj_set_flex_flow(content_, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(content_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  // First, because it is the only tile that does something.
  if (model_.flag(protocol::FLAG_PUMP_FEATURE)) pump_tile_();
  for (const auto &c : model_.channels())
    if (c.enabled && c.on_home) tile_(content_, c);

  // The 12V main can only be switched with the physical button: this is no button.
  lv_obj_t *main_tile = box_(content_, theme::card(), 10);
  lv_obj_set_size(main_tile, TILE_W, TILE_H);
  lv_obj_set_style_pad_all(main_tile, 10, 0);
  label_(main_tile, "12V main", &lv_font_montserrat_16, theme::dim());
  lv_obj_t *state = label_(main_tile, "", &lv_font_montserrat_28, theme::text());
  lv_obj_align(state, LV_ALIGN_LEFT_MID, 0, 2);
  bind_text_(state, [this] {
    if (!model_.connected(now_ms_) || !model_.flag(protocol::FLAG_MAIN_KNOWN)) return std::string("--");
    return std::string(model_.flag(protocol::FLAG_MAIN_ON) ? "On" : "Off");
  });
}

// -------------------------------------------------------------------- Energy ---

void Ui::build_energy_() {
  // Every probe that measures something electrical, whatever its type.
  auto electrical = [](Quantity q) {
    return q == Quantity::VOLTAGE || q == Quantity::CURRENT || q == Quantity::POWER || q == Quantity::ENERGY;
  };
  uint8_t done = 0;
  for (const auto &first : model_.channels()) {
    if (!first.enabled || first.probe_id() == done || !electrical(first.quantity)) continue;
    done = first.probe_id();
    lv_obj_t *card = box_(content_, theme::card(), 10);
    lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_set_style_pad_row(card, 4, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_width(label_(card, first.probe_name, &lv_font_montserrat_20, theme::text()), LV_PCT(100));
    for (const auto &c : model_.channels()) {
      if (c.probe_id() != done) continue;
      lv_obj_t *cell = box_(card, theme::card(), 0);
      lv_obj_set_size(cell, LV_PCT(33), 50);
      label_(cell, c.name, &lv_font_montserrat_16, theme::dim());
      lv_obj_t *value = label_(cell, "", &lv_font_montserrat_20, theme::text());
      lv_obj_align(value, LV_ALIGN_BOTTOM_LEFT, 0, 0);
      bind_text_(value, [this, key = c.key, q = c.quantity] { return value_text(reading_(key), q); });
      if (c.history) on_click_(cell, [this, key = c.key] { show_graph(key, Range::DAY); });
    }
  }
  if (done == 0) build_message_("No energy probe is switched on.");
}

// ----------------------------------------------------------------------- GPS ---

void Ui::build_gps_() {
  const ChannelView *latitude = model_.find(Role::POSITION_LATITUDE);
  if (latitude == nullptr || !latitude->enabled) return build_message_("GPS is switched off.");
  const uint8_t probe = latitude->probe_id();
  for (const auto &c : model_.channels()) {
    if (c.probe_id() != probe) continue;
    info_row_(content_, c.name, [this, key = c.key, q = c.quantity] {
      Reading r = reading_(key);
      // An old position is still useful, and its age is shown below.
      if (r.status == Status::STALE && (q == Quantity::LATITUDE || q == Quantity::LONGITUDE)) r.status = Status::OK;
      return value_text(r, q);
    });
  }
  info_row_(content_, "Last fix", [this, key = latitude->key] {
    const Reading r = reading_(key);
    return r.age_ms == UINT32_MAX ? std::string("No fix yet") : age_text(r.age_ms) + " ago";
  });
  setting_row_(SettingId::SEND_LOCATION);
  button_(content_, LV_SYMBOL_REFRESH "  Look for satellites now",
          [this] { model_.send(protocol::Command::REFRESH); });
}

}  // namespace camper
