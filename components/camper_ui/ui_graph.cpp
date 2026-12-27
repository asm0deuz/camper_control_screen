// ui_graph.cpp - the graph page. See ui.h.
//
// One graph shows one channel, so there is never a second scale to misread. The bright
// line is the average, the two dark lines are the lowest and highest value. Missing
// points are gaps. Touching the graph shows the values at that moment.
#include "ui.h"

namespace camper {

namespace {
constexpr int CHART_X = 58;  // room for the numbers on the left
constexpr int CHART_W = 480 - 16 - CHART_X - 12;
constexpr int CHART_H = 164;
constexpr int CHART_Y = 12;
constexpr uint32_t RELOAD_MS = 60000;  // a new point comes at most once a minute

/// Name of a channel for a title: without the probe name if that says the same.
std::string full_name(const ChannelView &c) {
  return c.probe_name == c.name ? c.name : c.probe_name + ": " + c.name;
}

/// Time of a point as the axis shows it.
std::string time_text(int64_t epoch, Range range, int zone, bool precise) {
  // Daily production is stored under local days already.
  const DateTime t = range == Range::DAILY_YIELD ? civil_from_epoch(epoch) : local_time(epoch, zone);
  static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  char text[32];
  if (range == Range::HOUR || range == Range::DAY) {
    snprintf(text, sizeof(text), "%02d:%02d", t.hour, t.minute);
  } else if (range == Range::DAILY_YIELD || !precise) {
    snprintf(text, sizeof(text), "%s %02d/%02d", DAYS[t.weekday], t.day, t.month);
  } else {
    snprintf(text, sizeof(text), "%s %02d/%02d %02d:%02d", DAYS[t.weekday], t.day, t.month, t.hour, t.minute);
  }
  return text;
}
}  // namespace

void Ui::step_graph_channel_(int direction) {
  std::vector<HistoryKey> keys;
  for (const auto &c : model_.channels())
    if (c.enabled && c.history) keys.push_back(c.key);
  if (keys.empty()) return;
  const auto it = std::find(keys.begin(), keys.end(), graph_key_);
  const size_t at = it == keys.end() ? 0 : it - keys.begin();
  show_graph(keys[(at + keys.size() + direction) % keys.size()], graph_range_);
}

void Ui::build_graph_() {
  const ChannelView *channel = channel_(graph_key_);
  if (channel == nullptr || !channel->enabled || !channel->history) {
    // First visit, or the probe was switched off: start with the leisure battery.
    channel = model_.find(Role::LEISURE_VOLTAGE);
    if (channel == nullptr || !channel->enabled) {
      channel = nullptr;
      for (const auto &c : model_.channels()) {
        if (c.enabled && c.history) {
          channel = &c;
          break;
        }
      }
    }
    if (channel == nullptr) return build_message_("No probe with a graph is switched on.");
    graph_key_ = channel->key;
  }
  const bool has_daily = channel->role == Role::SOLAR_YIELD_TODAY;
  if (graph_range_ == Range::DAILY_YIELD && !has_daily) graph_range_ = Range::DAY;

  lv_obj_t *top = box_(content_, theme::page(), 0);
  lv_obj_set_size(top, LV_PCT(100), 48);
  lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(top, 8, 0);
  button_(top, LV_SYMBOL_LEFT, [this] { step_graph_channel_(-1); });
  lv_obj_t *name = label_(top, full_name(*channel), &lv_font_montserrat_20, theme::text());
  lv_obj_set_flex_grow(name, 1);
  lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
  button_(top, LV_SYMBOL_RIGHT, [this] { step_graph_channel_(1); });

  chart_area_ = box_(content_, theme::card(), 10);
  lv_obj_set_width(chart_area_, LV_PCT(100));
  lv_obj_set_flex_grow(chart_area_, 1);
  lv_obj_center(label_(chart_area_, "Loading...", &lv_font_montserrat_20, theme::dim()));

  lv_obj_t *buttons = box_(content_, theme::page(), 0);
  lv_obj_set_size(buttons, LV_PCT(100), 48);
  lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(buttons, 6, 0);
  for (uint8_t i = 0; i < RANGE_COUNT; i++) {
    const auto range = static_cast<Range>(i);
    if (range == Range::DAILY_YIELD && !has_daily) continue;
    lv_obj_t *button = button_(
        buttons, RANGES[i].name, [this, range] { show_graph(graph_key_, range); }, range == graph_range_);
    lv_obj_set_style_pad_hor(button, 0, 0);
    lv_obj_set_flex_grow(button, 1);
  }
  lv_obj_remove_flag(content_, LV_OBJ_FLAG_SCROLLABLE);

  model_.request_graph(graph_key_, graph_range_);
  graph_ms_ = now_ms_;
  graph_drawn_ = false;
  refresh_([this] {
    const auto &graph = model_.graph();
    if (!graph_drawn_ && graph && graph->key == graph_key_ && graph->range == graph_range_) {
      graph_drawn_ = true;
      draw_graph_(*graph);
    } else if (now_ms_ - graph_ms_ >= RELOAD_MS) {
      model_.request_graph(graph_key_, graph_range_);  // the old one stays until the new one is here
      graph_ms_ = now_ms_;
      graph_drawn_ = false;
    }
  });
}

void Ui::draw_graph_(const Graph &graph) {
  lv_obj_clean(chart_area_);
  const ChannelView *channel = channel_(graph.key);
  if (channel == nullptr) return;
  const Quantity q = channel->quantity;
  const float scale = history_scale(q);
  const int zone = model_.settings().get(SettingId::TIME_ZONE);
  const bool bars = graph.range == Range::DAILY_YIELD;
  const auto count = static_cast<uint32_t>(graph.points.size());

  bool any = false;
  for (const Point &p : graph.points) any |= p.avg != GAP;
  if (!any) {
    lv_obj_center(label_(chart_area_, "Nothing recorded yet", &lv_font_montserrat_20, theme::dim()));
    return;
  }

  Axis axis;
  if (q == Quantity::LEVEL) {
    axis = {0, 100, 25, 0};
  } else if (q == Quantity::CONTACT) {
    axis = {0, 1, 1, 0};
  } else {
    axis = graph_axis(graph.points, scale, q == Quantity::POWER || q == Quantity::ENERGY);
  }

  chart_note_ = label_(chart_area_, "", &lv_font_montserrat_16, theme::dim());
  lv_obj_align(chart_note_, LV_ALIGN_BOTTOM_LEFT, 12, -8);
  const std::string unit = unit_of(q);
  // Newest value and the extremes of the whole range: the three questions a graph is
  // usually opened for.
  const std::string legend = [&] {
    if (bars) {
      double total = 0;
      for (const Point &p : graph.points)
        if (p.avg != GAP) total += p.avg * scale;
      return "Total " + number_text(total, 1) + " " + unit + " in 31 days";
    }
    int16_t low = INT16_MAX, high = -INT16_MAX;
    for (const Point &p : graph.points) {
      if (p.avg == GAP) continue;
      low = std::min(low, p.min);
      high = std::max(high, p.max);
    }
    return "Now " + value_text(reading_(graph.key), q) + "     Lowest " + number_text(low * scale, decimals_of(q)) +
           "     Highest " + number_text(high * scale, decimals_of(q));
  }();
  set_text(chart_note_, legend);

  chart_ = lv_chart_create(chart_area_);
  lv_obj_remove_style_all(chart_);
  lv_obj_set_pos(chart_, CHART_X, CHART_Y);
  lv_obj_set_size(chart_, CHART_W, CHART_H);
  lv_chart_set_type(chart_, bars ? LV_CHART_TYPE_BAR : LV_CHART_TYPE_LINE);
  lv_chart_set_point_count(chart_, count);
  lv_chart_set_div_line_count(chart_, axis.steps() + 1, 0);
  lv_obj_set_style_line_color(chart_, theme::line(), LV_PART_MAIN);
  lv_obj_set_style_line_width(chart_, 1, LV_PART_MAIN);
  lv_obj_set_style_line_width(chart_, 2, LV_PART_ITEMS);
  lv_obj_set_style_width(chart_, 0, LV_PART_INDICATOR);  // no dots on the points
  lv_obj_set_style_height(chart_, 0, LV_PART_INDICATOR);
  if (bars) {
    lv_obj_set_style_pad_column(chart_, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(chart_, 3, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(chart_, LV_OPA_COVER, LV_PART_ITEMS);
  }
  // LVGL works with whole numbers: use the storage steps of the points themselves.
  lv_chart_set_axis_range(chart_, LV_CHART_AXIS_PRIMARY_Y, std::lround(axis.min / scale), std::lround(axis.max / scale));
  auto add = [&](lv_color_t color, int16_t Point::*part) {
    lv_chart_series_t *series = lv_chart_add_series(chart_, color, LV_CHART_AXIS_PRIMARY_Y);
    for (uint32_t i = 0; i < count; i++) {
      const int16_t v = graph.points[i].*part;
      lv_chart_set_series_value_by_id(chart_, series, i, v == GAP ? LV_CHART_POINT_NONE : v);
    }
  };
  add(theme::series(), &Point::avg);  // LVGL draws the first series on top
  // In the hour range each point is one measurement, so there is no spread to show.
  if (!bars && graph.range != Range::HOUR) {
    add(theme::series_dim(), &Point::min);
    add(theme::series_dim(), &Point::max);
  }
  lv_chart_refresh(chart_);

  for (int i = 0; i <= axis.steps(); i++) {
    const double v = axis.min + i * axis.step;
    std::string text = q == Quantity::CONTACT ? (i ? "Yes" : "No") : number_text(v, axis.decimals);
    if (i == axis.steps() && !unit.empty()) text += unit.size() > 2 ? "" : unit;  // the unit once, at the top
    lv_obj_t *label = label_(chart_area_, text, &lv_font_montserrat_16, theme::dim());
    lv_obj_set_width(label, CHART_X - 8);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(label, 0, CHART_Y + CHART_H - CHART_H * i / axis.steps() - 9);
  }
  const auto step_s = static_cast<int64_t>(RANGES[static_cast<uint8_t>(graph.range)].step_s);
  auto time_of = [&graph, count, step_s](uint32_t i) { return graph.end - static_cast<int64_t>(count - 1 - i) * step_s; };
  constexpr int LABELS = 4;
  for (int i = 0; i < LABELS; i++) {
    const uint32_t point = (count - 1) * i / (LABELS - 1);
    lv_obj_t *label =
        label_(chart_area_, time_text(time_of(point), graph.range, zone, false), &lv_font_montserrat_16, theme::dim());
    lv_obj_update_layout(label);
    const int width = lv_obj_get_width(label);
    const int middle = CHART_X + CHART_W * i / (LABELS - 1);
    // Centred on its point, but always inside the card.
    lv_obj_set_pos(label, std::clamp(middle - width / 2, 4, 480 - 16 - width - 4), CHART_Y + CHART_H + 8);
  }

  // Touch: values at that moment, in the line below the graph.
  auto *points = new std::vector<std::string>;  // NOLINT: deleted together with the chart
  for (uint32_t i = 0; i < count; i++) {
    const Point &p = graph.points[i];
    std::string text = time_text(time_of(i), graph.range, zone, true) + "     ";
    if (p.avg == GAP) {
      text += "no data";
    } else {
      text += number_text(p.avg * scale, decimals_of(q)) + " " + unit;
      if (!bars && graph.range != Range::HOUR)
        text += "     (" + number_text(p.min * scale, decimals_of(q)) + " to " + number_text(p.max * scale, decimals_of(q)) + ")";
    }
    points->push_back(std::move(text));
  }
  lv_obj_add_event_cb(
      chart_, [](lv_event_t *e) { delete static_cast<std::vector<std::string> *>(lv_event_get_user_data(e)); },
      LV_EVENT_DELETE, points);
  lv_obj_set_user_data(chart_, chart_note_);
  lv_obj_add_event_cb(
      chart_,
      [](lv_event_t *e) {
        auto *chart = static_cast<lv_obj_t *>(lv_event_get_target(e));
        const auto &texts = *static_cast<std::vector<std::string> *>(lv_event_get_user_data(e));
        const uint32_t i = lv_chart_get_pressed_point(chart);
        if (i < texts.size()) set_text(static_cast<lv_obj_t *>(lv_obj_get_user_data(chart)), texts[i]);
      },
      LV_EVENT_VALUE_CHANGED, points);
}

}  // namespace camper
