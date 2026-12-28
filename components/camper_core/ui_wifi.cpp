// ui_wifi.cpp - the Wi-Fi page and the keyboard for its password. See ui.h.
#include "ui.h"

namespace camper {

namespace {
constexpr int SPACE = 8;    // as on the other pages
constexpr int KEY_GAP = 6;

/// The keys in three rows, with the letters in the Belgian order (AZERTY). The first two have at most 10 keys, the last at most 7.
struct KeyRows {
  const char *rows[3];
};
constexpr KeyRows KEYS[] = {{{"azertyuiop", "qsdfghjklm", "wxcvbn"}},
                            {{"AZERTYUIOP", "QSDFGHJKLM", "WXCVBN"}},
                            {{"1234567890", "-/:;()$&@\"", ".,?!'_+"}},
                            {{"[]{}#%^*=\\", "|~<>`", ""}}};

const char *signal_text(int dbm) { return dbm >= -60 ? "Strong" : dbm >= -75 ? "Medium" : "Weak"; }
}  // namespace

void Ui::type_(bool name, std::string network, bool secured) {
  show(Page::KEYBOARD);
  typing_name_ = name;
  wifi_name_ = std::move(network);
  wifi_secured_ = secured;
}

void Ui::build_wifi_() {
  const WifiSetup &wifi = panel_.wifi;
  const std::string status = wifi.trying()        ? "Connecting to " + wifi.tried_name()
                             : !wifi.configured() ? "Choose the network of the camper"
                             : panel_.state.wifi  ? "Connected to " + wifi.saved_name()
                                                  : "Not connected to " + wifi.saved_name();
  std::vector<Row> rows{{Row::Kind::NOTE, status, {}, {}, {}, {}}};
  if (wifi.failed())
    rows.push_back({Row::Kind::NOTE, "Could not connect to " + wifi.tried_name() + ". Is the password right?", {}, {}, {}, {}});
  if (wifi.searching()) {
    rows.push_back({Row::Kind::NOTE, "Searching for networks", {}, {}, {}, {}});
  } else if (!wifi.trying()) {
    for (const WifiNetwork &n : wifi.networks()) {
      Row row{Row::Kind::LINK, n.name, n.secured ? signal_text(n.signal) : "No password", {}, {}, {}};
      row.action = [this, n] {
        if (n.secured) return type_(false, n.name, true);
        confirm_("Connect to " + n.name + "?\n\nIt has no password, so others nearby can use it too.", "Connect",
                 [this, name = n.name] { panel_.wifi.connect({name, {}}, now_ms_); });
      };
      rows.push_back(row);
    }
    rows.push_back({Row::Kind::LINK, "Network with a hidden name", {}, {}, [this] { type_(true, {}, false); }, {}});
    rows.push_back({Row::Kind::BUTTON, "Search again", {}, {}, [this] { panel_.wifi.search(now_ms_); }, {}});
  }
  list_("Wi-Fi", rows, [this] { show(Page::SETTINGS); });
}

void Ui::key_(char c) {
  if (typed_.size() < (typing_name_ ? WIFI_NAME_MAX : WIFI_PASSWORD_MAX)) typed_ += c;
  if (keys_ == Keys::UPPER) keys_ = Keys::LOWER;  // like a phone: one capital letter
}

void Ui::typed_done_() {
  if (typing_name_) {
    if (typed_.empty()) return toast_("Type the name first");
    return type_(false, typed_, false);
  }
  if (!wifi_password_valid(typed_) && (wifi_secured_ || !typed_.empty()))
    return toast_("A password has at least 8 characters");
  if (!panel_.wifi.connect({wifi_name_, typed_}, now_ms_)) toast_("Not possible right now");
  show(Page::WIFI);
}

void Ui::build_keyboard_() {
  const int x = content_.x, w = content_.w;
  button_({x, content_.y, 100, 48}, "Back", [this] { show(Page::WIFI); });
  const Rect title{x + 100 + SPACE, content_.y, w - 100 - SPACE, 48};
  scene_.region(title, theme::PAGE);
  scene_.text({title.x + 4, title.y + 8, title.w - 8, 32},
              typing_name_ ? "Name of the network" : "Password of " + wifi_name_, Font::NORMAL, theme::TEXT);

  // Shown as typed: mistakes are more likely here than somebody looking on.
  const Rect field{x, title.y + title.h + SPACE, w, 44};
  std::string end = typed_ + "|";
  while (text_width(end, Font::NORMAL) > field.w - 24) end.erase(0, 1);
  scene_.region(field, theme::CARD);
  scene_.text({field.x + 12, field.y + 6, field.w - 24, 32}, end, Font::NORMAL, theme::TEXT);

  const int first_y = field.y + field.h + SPACE;
  const int h = (content_.y + content_.h - first_y - 3 * SPACE) / 4;
  const int key_w = (w - 9 * KEY_GAP) / 10;
  const int side_w = (w - 7 * key_w - 8 * KEY_GAP) / 2;  // beside the 7 keys of the third row
  for (int r = 0; r < 3; r++) {
    const std::string row = KEYS[static_cast<int>(keys_)].rows[r];
    const int count = static_cast<int>(row.size());
    int key_x = x + (w - count * key_w - (count - 1) * KEY_GAP) / 2;
    for (const char c : row) {
      button_({key_x, first_y + r * (h + SPACE), key_w, h}, std::string(1, c), [this, c] { key_(c); });
      key_x += key_w + KEY_GAP;
    }
  }

  const bool letters = keys_ == Keys::LOWER || keys_ == Keys::UPPER;
  const int third_y = first_y + 2 * (h + SPACE), last_y = third_y + h + SPACE;
  auto change = [this](Keys keys) { return [this, keys] { keys_ = keys; }; };
  if (letters) {
    button_({x, third_y, side_w, h}, "Shift", change(keys_ == Keys::UPPER ? Keys::LOWER : Keys::UPPER),
            keys_ == Keys::UPPER);
  } else {
    const bool digits = keys_ == Keys::DIGITS;
    button_({x, third_y, side_w, h}, digits ? "#+=" : "123", change(digits ? Keys::SYMBOLS : Keys::DIGITS));
  }
  const Rect erase{x + w - side_w, third_y, side_w, h};
  button_(erase, "Del", [] {});
  scene_.hits.pop_back();  // repeats while it is held, other than a normal button
  scene_.touch(erase, [this](int) { if (!typed_.empty()) typed_.pop_back(); }, true);

  constexpr int DONE_W = 160;
  button_({x, last_y, side_w, h}, letters ? "123" : "abc", change(letters ? Keys::DIGITS : Keys::LOWER));
  button_({x + side_w + KEY_GAP, last_y, w - side_w - DONE_W - 2 * KEY_GAP, h}, "Space", [this] { key_(' '); });
  button_({x + w - DONE_W, last_y, DONE_W, h}, typing_name_ ? "Next" : "Connect", [this] { typed_done_(); }, true);
}

}  // namespace camper
