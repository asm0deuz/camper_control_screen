// camper_sim.h - simulated camper for looking at the pages without hardware.
//
// Used by: screen-sim.yaml (./test.sh --screenshots). It walks through all pages,
// saves a picture of each one and stops. See __init__.py.
#pragma once

#ifdef USE_HOST

#include <deque>
#include <map>
#include <string>
#include <vector>

#include "esphome/components/camper_core/alarms.h"
#include "esphome/components/camper_core/io_server.h"
#include "esphome/components/camper_core/screen_model.h"
#include "esphome/components/camper_ui/ui.h"
#include "esphome/components/lvgl/lvgl_esphome.h"
#include "esphome/components/sdl/sdl_esphome.h"
#include "esphome/core/component.h"

namespace camper {

/// Settings storage that only lasts as long as the program.
class MemoryStorage : public Storage {
 public:
  std::optional<int32_t> load(uint32_t key) override {
    const auto it = values_.find(key);
    return it == values_.end() ? std::nullopt : std::optional<int32_t>(it->second);
  }
  void save(uint32_t key, int32_t value) override { values_[key] = value; }

 private:
  std::map<uint32_t, int32_t> values_;
};

class CamperSim : public esphome::Component {
 public:
  void set_lvgl(esphome::lvgl::LvglComponent *lvgl) { lvgl_ = lvgl; }
  void set_display(esphome::sdl::Sdl *display) { display_ = display; }
  float get_setup_priority() const override { return esphome::setup_priority::LATE; }
  void setup() override;
  void loop() override;

 private:
  /// One picture: prepare the page, wait until it has settled, save it.
  struct Step {
    std::string name;
    std::function<void()> prepare;
  };
  ValueProbe *add_(ProbeInfo info, std::vector<Channel> channels, std::vector<double> values);
  void fill_history_();
  void exchange_(uint32_t now);
  /// Click the button whose text contains `text`, the way a finger would.
  void press_(const std::string &text);

  MemoryStorage storage_;
  ProbeRegistry registry_{storage_};
  Settings settings_{storage_};
  HistoryStore history_;
  PumpOutput pump_{[](bool) {}};
  IoServer server_{registry_, settings_, history_, pump_};
  ScreenModel model_;
  Ui *ui_ = nullptr;

  struct Simulated {
    ValueProbe *probe;
    std::vector<double> values;
  };
  std::vector<Simulated> probes_;
  std::deque<Step> steps_;
  uint32_t step_ms_ = 0;
  bool prepared_ = false, silent_ = false;
  esphome::lvgl::LvglComponent *lvgl_ = nullptr;
  esphome::sdl::Sdl *display_ = nullptr;
};

}  // namespace camper

#endif  // USE_HOST
