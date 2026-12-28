// ui.cpp - frame around the pages, building blocks, and the Home, Energy and GPS
// pages. See ui.h.
#include "ui.h"

#include <algorithm>

#include "display_text.h"

namespace camper {

namespace {
constexpr uint32_t TOAST_MS = 3000;
constexpr uint32_t REPEAT_FIRST_MS = 500;
constexpr uint32_t REPEAT_MS = 200;
// Stops a repeat if the message that the finger was lifted got lost.
constexpr int REPEAT_LIMIT = 100;

constexpr int SPACE = 8;  // between everything
constexpr int HEADER_H = 56;
constexpr int BANNER_H = 40;
constexpr int NAV_W = 120;
constexpr int TITLE_H = 48;
constexpr int ROW_H = 62;  // about 8 mm, enough for a finger

struct NavItem {
  Page page;
  const char *name;
};
constexpr NavItem NAV[] = {{Page::HOME, "Home"},
                           {Page::ENERGY, "Energy"},
                           {Page::GRAPH, "Graphs"},
                           {Page::GPS, "GPS"},
                           {Page::SETTINGS, "Settings"}};

/// The button on the left that belongs to a page.
Page main_page(Page page) { return page > Page::SETTINGS ? Page::SETTINGS : page; }

bool electrical(Quantity q) {
  return q == Quantity::VOLTAGE || q == Quantity::CURRENT || q == Quantity::POWER || q == Quantity::ENERGY;
}
}  // namespace

// ------------------------------------------------------------- state changes ---

void Ui::show(Page page) {
  page_ = page;
  part_ = 0;
  graph_touch_x_ = -1;
  confirm_box_ = {};
  typed_.clear();
  keys_ = Keys::LOWER;
  if (page == Page::WIFI) panel_.wifi.search(now_ms_);
  if (page == Page::CLOCK) {
    const int64_t epoch = panel_.state.epoch;
    edit_time_ = local_time(time_valid(epoch) ? epoch : EARLIEST_VALID_TIME, zone_());
  }
  dirty_ = true;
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

void Ui::confirm_(std::string question, std::string yes, Action action) {
  confirm_box_ = {std::move(question), std::move(yes), std::move(action)};
}
void Ui::toast_(std::string text) {
  toast_text_ = std::move(text);
  toast_ms_ = now_ms_;
}

void Ui::press(int x, int y, uint32_t now_ms) {
  now_ms_ = now_ms;
  for (const Hit &hit : scene_.hits) {
    if (!hit.rect.contains(x, y)) continue;
    pressed_ = hit.rect;
    pressed_hit_ = hit;  // a copy: the page may be built again before the release
    press_x_ = x;
    dirty_ = true;
    if (hit.repeat) {
      repeats_ = 0;
      repeat_ms_ = now_ms + REPEAT_FIRST_MS;
      pressed_hit_.action(x);
    }
    return;
  }
}

void Ui::release(int x, int y, uint32_t now_ms) {
  now_ms_ = now_ms;
  if (pressed_.w == 0) return;
  const bool inside = pressed_.contains(x, y);
  const Hit hit = std::move(pressed_hit_);
  pressed_ = {};
  pressed_hit_ = {};
  dirty_ = true;
  if (inside && !hit.repeat) hit.action(x);
}

void Ui::tick(uint32_t now_ms) {
  now_ms_ = now_ms;
  if (!toast_text_.empty() && now_ms - toast_ms_ >= TOAST_MS) {
    toast_text_.clear();
    dirty_ = true;
  }
  if (pressed_.w == 0 || !pressed_hit_.repeat || static_cast<int32_t>(now_ms - repeat_ms_) < 0) return;
  if (++repeats_ > REPEAT_LIMIT) {
    pressed_ = {};
    pressed_hit_ = {};
  } else {
    repeat_ms_ = now_ms + REPEAT_MS;
    pressed_hit_.action(press_x_);
  }
  dirty_ = true;
}

std::vector<Ui::ChannelRef> Ui::channels_() const {
  std::vector<ChannelRef> all;
  for (size_t i = 0; i < panel_.registry.size(); i++) {
    if (!panel_.registry.enabled(i)) continue;
    const Probe &probe = panel_.registry.probe(i);
    for (uint8_t c = 0; c < probe.channels().size(); c++) all.push_back({i, c, &probe, &probe.channels()[c]});
  }
  return all;
}

// ----------------------------------------------------------- building blocks ---

void Ui::touch_(Rect rect, Action action) {
  scene_.touch(rect, [action = std::move(action)](int) { action(); });
}

void Ui::button_(Rect rect, const std::string &text, Action action, bool active, Font font) {
  const uint16_t color = control_color_(rect, active ? theme::ACCENT : theme::CONTROL);
  scene_.region(rect, color);
  const int h = font_height(font);
  scene_.text({rect.x + 4, rect.y + (rect.h - h) / 2, rect.w - 8, h}, text, font, theme::TEXT, Align::CENTER);
  touch_(rect, std::move(action));
}

/// A value in the largest font that fits, at most `font`. rect.h must fit that font.
void Ui::value_(Rect rect, const std::string &text, Font font, uint16_t color) {
  while (font != Font::SMALL && text_width(text, font) > rect.w) font = static_cast<Font>(static_cast<int>(font) - 1);
  scene_.text(rect, text, font, color);
}

void Ui::message_(const std::string &text) {
  scene_.region(content_, theme::PAGE);
  int y = content_.y + 120;
  for (const auto &line : wrap_text(text, Font::NORMAL, content_.w - 80)) {
    scene_.text({content_.x + 40, y, content_.w - 80, 32}, line, Font::NORMAL, theme::DIM, Align::CENTER);
    y += 40;
  }
}

std::pair<int, int> Ui::visible_(int count, int per_page) {
  parts_ = std::max(1, (count + per_page - 1) / per_page);
  part_ = std::min(part_, parts_ - 1);  // a probe may have been switched off
  return {part_ * per_page, std::min(count, (part_ + 1) * per_page)};
}

void Ui::list_(const std::string &title, const std::vector<Row> &rows, const Action &back) {
  const int first_y = content_.y + TITLE_H + SPACE;
  const int per_page = (content_.y + content_.h - first_y + SPACE) / (ROW_H + SPACE);
  const auto [first, last] = visible_(static_cast<int>(rows.size()), per_page);

  int x = content_.x, right = content_.x + content_.w;
  if (back) {
    button_({x, content_.y, 100, TITLE_H}, "Back", back);
    x += 100 + SPACE;
  }
  if (parts_ > 1) {
    button_({right - 110, content_.y, 110, TITLE_H}, "Down", [this] { part_ = std::min(part_ + 1, parts_ - 1); });
    button_({right - 228, content_.y, 110, TITLE_H}, "Up", [this] { part_ = std::max(part_ - 1, 0); });
    right -= 228 + SPACE;
  }
  scene_.region({x, content_.y, right - x, TITLE_H}, theme::PAGE);
  const int number_w = parts_ > 1 ? 60 : 0;
  scene_.text({x + 4, content_.y + 8, right - x - 8 - number_w, 32}, title, Font::NORMAL, theme::TEXT);
  if (parts_ > 1) {
    scene_.text({right - number_w, content_.y + 12, number_w - 4, 24},
                std::to_string(part_ + 1) + "/" + std::to_string(parts_), Font::SMALL, theme::DIM, Align::RIGHT);
  }
  for (int i = first; i < last; i++)
    draw_row_({content_.x, first_y + (i - first) * (ROW_H + SPACE), content_.w, ROW_H}, rows[i]);
}

void Ui::draw_row_(Rect r, const Row &row) {
  using Kind = Row::Kind;
  constexpr int PAD = 12;
  const int middle = r.y + (r.h - 32) / 2;
  if (row.kind == Kind::BUTTON) return button_(r, row.name, row.action, row.on);
  if (row.kind == Kind::NOTE) {
    scene_.region(r, theme::PAGE);
    const auto lines = wrap_text(row.name, Font::SMALL, r.w - 2 * PAD);
    int y = r.y + (r.h - static_cast<int>(lines.size()) * 28) / 2 + 2;
    for (const auto &line : lines) {
      scene_.text({r.x + PAD, y, r.w - 2 * PAD, 24}, line, Font::SMALL, theme::DIM);
      y += 28;
    }
    return;
  }
  if (row.kind == Kind::CHOICES) {
    const int count = static_cast<int>(row.choices.size());
    const int w = (r.w - (count - 1) * SPACE) / count;
    for (int i = 0; i < count; i++)
      button_({r.x + i * (w + SPACE), r.y, w, r.h}, row.choices[i], [step = row.step, i] { step(i); }, i == row.chosen);
    return;
  }

  scene_.region(r, row.action ? control_color_(r, theme::CARD) : theme::CARD);
  if (row.action) touch_(r, row.action);
  const int right = r.x + r.w - PAD;
  if (row.kind == Kind::STEPPER) {
    constexpr int BUTTON_W = 72;
    const int value_w = row.on ? 320 : 150;  // on: a long value
    const Rect plus{right - BUTTON_W, r.y + 5, BUTTON_W, r.h - 10};
    const Rect minus{plus.x - value_w - BUTTON_W, plus.y, BUTTON_W, plus.h};
    scene_.text({r.x + PAD, middle, minus.x - r.x - 2 * PAD, 32}, row.name, Font::NORMAL, theme::TEXT);
    for (const auto &[rect, sign, direction] : {std::tuple{minus, "-", -1}, std::tuple{plus, "+", 1}}) {
      const uint16_t color = control_color_(rect, theme::CONTROL);
      scene_.block(rect, color);
      scene_.text_on({rect.x + 16, rect.y + 6, rect.w - 32, 40}, sign, Font::LARGE, theme::TEXT, color, Align::CENTER);
      scene_.touch(rect, [step = row.step, direction](int) { step(direction); }, true);
    }
    scene_.text({minus.x + BUTTON_W + 4, middle, value_w - 8, 32}, row.value, Font::NORMAL, theme::TEXT, Align::CENTER);
  } else if (row.kind == Kind::SWITCH) {
    const Rect state{right - 100, r.y + 9, 100, r.h - 18};
    const uint16_t color = row.on ? theme::ACCENT : theme::CONTROL;
    scene_.text({r.x + PAD, middle, state.x - r.x - 2 * PAD, 32}, row.name, Font::NORMAL, theme::TEXT);
    scene_.block(state, color);
    scene_.text_on({state.x + 10, state.y + 6, state.w - 20, 32}, row.on ? "On" : "Off", Font::NORMAL, theme::TEXT,
                   color, Align::CENTER);
  } else {
    // INFO and LINK: name on the left, value on the right. A link ends in ">".
    const int arrow = row.action ? 32 : 0;
    const int value_w = row.value.empty() ? 0 : std::min(text_width(row.value, Font::NORMAL) + 40, 420);
    const int name_w = right - arrow - value_w - r.x - PAD;
    if (row.sub.empty()) {
      scene_.text({r.x + PAD, middle, name_w, 32}, row.name, Font::NORMAL, row.action ? theme::TEXT : theme::DIM);
    } else {
      scene_.text({r.x + PAD, r.y + 5, name_w, 24}, row.name, Font::SMALL, theme::TEXT);
      scene_.text({r.x + PAD, r.y + 33, name_w, 24}, row.sub, Font::SMALL, theme::DIM);
    }
    if (value_w > 0)
      scene_.text({right - arrow - value_w, middle, value_w, 32}, row.value, Font::NORMAL, theme::TEXT, Align::RIGHT);
    if (arrow > 0) scene_.text({right - 24, middle, 24, 32}, ">", Font::NORMAL, theme::DIM, Align::RIGHT);
  }
}

// ------------------------------------------------------------ frame and pages ---

const Scene &Ui::build(uint32_t now_ms) {
  now_ms_ = now_ms;
  dirty_ = false;
  scene_ = {};
  frame_();
  if (confirm_box_.action) {
    build_confirm_();
    return scene_;
  }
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
    case Page::WIFI: build_wifi_(); break;
    case Page::KEYBOARD: build_keyboard_(); break;
  }
  return scene_;
}

void Ui::frame_() {
  const SystemState &state = panel_.state;
  scene_.region({0, 0, SCREEN_W, HEADER_H}, theme::PAGE);
  scene_.text({12, 8, 120, 40}, clock_text(state.epoch, zone_()), Font::LARGE, theme::TEXT);
  const std::string date = time_valid(state.epoch) ? date_text(state.epoch, zone_()) : "Set the clock";
  scene_.text({144, 16, 336, 24}, toast_text_.empty() ? date : toast_text_, Font::SMALL,
              toast_text_.empty() ? theme::DIM : theme::TEXT);
  std::string link = state.mqtt ? "Phone link on" : state.wifi ? "Wi-Fi, no phone link"
                     : panel_.wifi.configured() ? "No Wi-Fi" : "Wi-Fi not set up";
  if (state.dev_upload) link = "Upload open";
  if (panel_.settings.low_battery()) link = "Saving power, " + link;
  scene_.text({484, 16, 304, 24}, link, Font::SMALL, theme::DIM, Align::RIGHT);

  // Dark text on yellow: warnings carry words, never only a colour.
  std::string warnings;
  for (uint8_t i = 0; i < static_cast<uint8_t>(Alarm::COUNT); i++) {
    const auto alarm = static_cast<Alarm>(i);
    if ((state.alarms & alarm_bit(alarm)) == 0) continue;
    warnings += warnings.empty() ? "!  " : ", ";
    warnings += alarm_name(alarm);
  }
  int top = HEADER_H;
  if (!warnings.empty()) {
    scene_.region({0, HEADER_H, SCREEN_W, BANNER_H}, theme::WARNING);
    scene_.text({12, HEADER_H + 8, SCREEN_W - 24, 24}, warnings, Font::SMALL, theme::PAGE);
    top += BANNER_H;
  }
  top += SPACE;
  content_ = {NAV_W + SPACE, top, SCREEN_W - NAV_W - 2 * SPACE, SCREEN_H - SPACE - top};

  constexpr int COUNT = static_cast<int>(std::size(NAV));
  const int step = (content_.h + SPACE) / COUNT;
  int y = top;
  for (const NavItem &item : NAV) {
    // No GPS button while the GPS probe is off.
    if (item.page == Page::GPS && !panel_.registry.has_role(Role::POSITION_LATITUDE)) continue;
    const Rect rect{0, y, NAV_W, step - SPACE};
    const bool active = item.page == main_page(page_);
    scene_.region(rect, control_color_(rect, active ? theme::CONTROL : theme::CARD));
    if (active) scene_.block({0, y, 5, rect.h}, theme::ACCENT);
    scene_.text({12, y + (rect.h - 24) / 2, NAV_W - 16, 24}, item.name, Font::SMALL, active ? theme::TEXT : theme::DIM);
    touch_(rect, [this, page = item.page] { show(page); });
    y += step;
  }
}

void Ui::build_confirm_() {
  const Rect card{content_.x, content_.y, content_.w, content_.h - 72 - SPACE};
  scene_.region(card, theme::CARD);
  int y = card.y + 30;
  for (const auto &line : wrap_text(confirm_box_.question, Font::NORMAL, card.w - 60)) {
    scene_.text({card.x + 30, y, card.w - 60, 32}, line, Font::NORMAL, theme::TEXT);
    y += 42;
  }
  const int w = (content_.w - SPACE) / 2, button_y = card.y + card.h + SPACE;
  button_({content_.x, button_y, w, 72}, "Cancel", [this] { confirm_box_ = {}; });
  button_({content_.x + w + SPACE, button_y, w, 72}, confirm_box_.yes,
          [this] {
            const Action action = std::move(confirm_box_.action);
            confirm_box_ = {};
            action();
          },
          true);
}

// ---------------------------------------------------------------------- Home ---

namespace {
constexpr int COLUMNS = 4, ROWS = 3;
constexpr int TILE_PAD = 10;

/// Places in a tile, from top to bottom. Tiles are 130 high, or 117 below a warning.
Rect caption_place(const Rect &t) { return {t.x + TILE_PAD, t.y + 8, t.w - 2 * TILE_PAD, 24}; }
Rect value_place(const Rect &t) { return {t.x + TILE_PAD, t.y + 38, t.w - 2 * TILE_PAD, 40}; }
Rect note_place(const Rect &t) { return {t.x + TILE_PAD, t.y + t.h - 32, t.w - 2 * TILE_PAD, 24}; }
}  // namespace

void Ui::tile_(Rect t, const ChannelRef &c) {
  const Reading r = reading_(c);
  const bool ok = r.status == Status::OK;
  scene_.region(t, control_color_(t, theme::CARD));
  const bool waste = c.channel->role == Role::WASTE_FULL;
  scene_.text(caption_place(t), waste ? "Waste water" : c.channel->name, Font::SMALL, theme::DIM);
  const std::string value = waste && ok ? (r.value >= 0.5 ? "Full" : "OK") : value_text(r, c.channel->quantity);
  value_(value_place(t), value, Font::LARGE, theme::TEXT);
  // A good value needs no explanation; a missing one does.
  if (!ok) {
    scene_.text(note_place(t), r.status == Status::STALE ? age_text(r.age_ms) + " ago" : status_text(r), Font::SMALL,
                theme::DIM);
  } else if (c.channel->quantity == Quantity::LEVEL) {
    const int w = t.w - 2 * TILE_PAD, y = t.y + t.h - 24;
    const int full = std::clamp(static_cast<int>(std::lround(r.value * w / 100)), 0, w);
    if (full > 0) scene_.block({t.x + TILE_PAD, y, full, 12}, theme::SERIES);
    if (full < w) scene_.block({t.x + TILE_PAD + full, y, w - full, 12}, theme::LINE);
  }
  if (c.channel->history) touch_(t, [this, key = c.key()] { show_graph(key, Range::DAY); });
}

void Ui::pump_tile_(Rect t) {
  // Shows what the output really does, never what was asked for.
  const bool on = panel_.pump.is_on();
  scene_.region(t, control_color_(t, on ? theme::ACCENT : theme::CONTROL));
  scene_.text(caption_place(t), panel_.pump.name(), Font::SMALL, theme::TEXT);
  scene_.text(value_place(t), on ? "On" : "Off", Font::LARGE, theme::TEXT);
  scene_.text(note_place(t), on ? "Off in " + age_text(panel_.pump.remaining_s(now_ms_) * 1000) : "Tap to start",
              Font::SMALL, theme::TEXT);
  touch_(t, [this] {
    if (!panel_.pump.command(!panel_.pump.is_on(), now_ms_)) toast_("Not possible right now");
  });
}

// The 12V main can only be switched with the physical button: this is no button.
void Ui::main_tile_(Rect t) {
  scene_.region(t, theme::CARD);
  scene_.text(caption_place(t), "12V main", Font::SMALL, theme::DIM);
  scene_.text(value_place(t), !panel_.state.main_known ? "--" : panel_.state.main_on ? "On" : "Off", Font::LARGE,
              theme::TEXT);
}

void Ui::build_home_() {
  std::vector<std::function<void(Rect)>> tiles;
  // First, because it is the only tile that does something.
  if (panel_.pump.feature()) tiles.emplace_back([this](Rect t) { pump_tile_(t); });
  for (const auto &c : channels_())
    if (c.channel->on_home) tiles.emplace_back([this, c](Rect t) { tile_(t, c); });
  tiles.emplace_back([this](Rect t) { main_tile_(t); });

  constexpr int PLACES = COLUMNS * ROWS;
  const int count = static_cast<int>(tiles.size());
  const int per_page = count <= PLACES ? PLACES : PLACES - 1;  // the last place is for "More"
  const auto [first, last] = visible_(count, per_page);
  const int w = (content_.w - (COLUMNS - 1) * SPACE) / COLUMNS;
  const int h = (content_.h - (ROWS - 1) * SPACE) / ROWS;
  auto place = [&](int i) {
    return Rect{content_.x + i % COLUMNS * (w + SPACE), content_.y + i / COLUMNS * (h + SPACE), w, h};
  };
  for (int i = first; i < last; i++) tiles[i](place(i - first));
  if (count > PLACES) button_(place(PLACES - 1), "More", [this] { part_ = (part_ + 1) % parts_; });
}

// -------------------------------------------------------------------- Energy ---

void Ui::build_energy_() {
  // One card for every probe that measures something electrical, whatever its type. It
  // shows the first four values and, below the name, the state.
  std::vector<std::vector<ChannelRef>> cards;
  for (const auto &c : channels_()) {
    if (cards.empty() || cards.back()[0].index != c.index) cards.emplace_back();
    cards.back().push_back(c);
  }
  std::erase_if(cards, [](const auto &card) {
    return std::none_of(card.begin(), card.end(), [](const auto &c) { return electrical(c.channel->quantity); });
  });
  if (cards.empty()) return message_("No energy probe is switched on.");

  // Six cards fit, or five below a warning.
  constexpr int CELLS = 4, LEAST_H = 60;
  const int PLACES = (content_.h + SPACE) / (LEAST_H + SPACE);
  constexpr int NAME_W = 128, CELL_W = 131;
  const int count = static_cast<int>(cards.size());
  const auto [first, last] = visible_(count, count <= PLACES ? PLACES : PLACES - 1);
  const int h = (content_.h - (PLACES - 1) * SPACE) / PLACES;
  for (int i = first; i < last; i++) {
    const int y = content_.y + (i - first) * (h + SPACE);
    const int line1 = y + (h - 60) / 2, line2 = line1 + 28;
    scene_.region({content_.x, y, content_.w, h}, theme::CARD);
    // The state takes the second line. Without one, a long name may use it.
    const char *name = cards[i][0].probe->info().name;
    const bool has_state = std::any_of(cards[i].begin(), cards[i].end(),
                                       [](const auto &c) { return c.channel->quantity == Quantity::STATE; });
    const auto words = wrap_text(name, Font::SMALL, NAME_W);
    const bool two_lines = !has_state && words.size() == 2;
    scene_.text({content_.x + 8, line1, NAME_W, 24}, two_lines ? words[0] : name, Font::SMALL, theme::TEXT);
    if (two_lines) scene_.text({content_.x + 8, line2, NAME_W, 24}, words[1], Font::SMALL, theme::TEXT);
    int cell = 0;
    for (const auto &c : cards[i]) {
      const Reading r = reading_(c);
      if (c.channel->quantity == Quantity::STATE) {
        scene_.text({content_.x + 8, line2 + 4, NAME_W, 24}, value_text(r, Quantity::STATE), Font::SMALL, theme::DIM);
      }
      if (c.channel->quantity == Quantity::STATE || cell == CELLS) continue;
      const int x = content_.x + 8 + NAME_W + 4 + cell++ * CELL_W;
      scene_.text({x, line1, CELL_W - 2, 24}, c.channel->name, Font::SMALL, theme::DIM);
      value_({x, line2, CELL_W - 2, 32}, value_text(r, c.channel->quantity), Font::NORMAL, theme::TEXT);
      if (c.channel->history) touch_({x, y, CELL_W, h}, [this, key = c.key()] { show_graph(key, Range::DAY); });
    }
  }
  if (count > PLACES) {
    button_({content_.x, content_.y + (PLACES - 1) * (h + SPACE), content_.w, h}, "More",
            [this] { part_ = (part_ + 1) % parts_; });
  }
}

// ----------------------------------------------------------------------- GPS ---

void Ui::build_gps_() {
  const auto all = channels_();
  const auto latitude =
      std::find_if(all.begin(), all.end(), [](const auto &c) { return c.channel->role == Role::POSITION_LATITUDE; });
  if (latitude == all.end()) return message_("GPS is switched off.");
  std::vector<Row> rows;
  for (const auto &c : all) {
    if (c.index != latitude->index) continue;
    Reading r = reading_(c);
    const Quantity q = c.channel->quantity;
    // An old position is still useful, and its age is shown below.
    if (r.status == Status::STALE && (q == Quantity::LATITUDE || q == Quantity::LONGITUDE)) r.status = Status::OK;
    rows.push_back({Row::Kind::INFO, c.channel->name, value_text(r, q), {}, {}, {}});
  }
  const Reading fix = reading_(*latitude);
  rows.push_back({Row::Kind::INFO, "Last fix", fix.age_ms == UINT32_MAX ? "No fix yet" : age_text(fix.age_ms) + " ago",
                  {}, {}, {}});
  rows.push_back(setting_row_(SettingId::SEND_LOCATION));
  rows.push_back({Row::Kind::BUTTON, "Look for satellites now", {}, {},
                  [this] {
                    if (panel_.on_refresh) panel_.on_refresh();
                    toast_("Looking for satellites");
                  },
                  {}});
  list_("GPS", rows);
}

}  // namespace camper
