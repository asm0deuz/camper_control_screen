// wifi_setup.cpp - see wifi_setup.h.
#include "wifi_setup.h"

#include <algorithm>

namespace camper {

bool wifi_password_valid(const std::string &password) {
  return password.size() >= WIFI_PASSWORD_MIN && password.size() <= WIFI_PASSWORD_MAX &&
         std::all_of(password.begin(), password.end(), [](char c) { return c >= ' ' && c <= '~'; });
}

void WifiSetup::search(uint32_t now_ms) {
  if (trying_ || searching_) return;  // a search would disturb the connection being made
  searching_ = true;
  search_started_ = false;
  search_ms_ = now_ms;
  attempt_ms_ = now_ms - SEARCH_RETRY_MS;
}

void WifiSetup::found(std::vector<WifiNetwork> networks) {
  if (!searching_ || !search_started_) return;
  searching_ = false;
  std::stable_sort(networks.begin(), networks.end(),
                   [](const WifiNetwork &a, const WifiNetwork &b) { return a.signal > b.signal; });
  networks_.clear();
  for (auto &n : networks) {
    // Large networks have several access points with one name. Hidden ones have none.
    const bool known = std::any_of(networks_.begin(), networks_.end(), [&n](const WifiNetwork &o) { return o.name == n.name; });
    if (n.name.empty() || known || networks_.size() >= MAX_NETWORKS) continue;
    networks_.push_back(std::move(n));
  }
}

bool WifiSetup::connect(WifiLogin login, uint32_t now_ms) {
  if (trying_ || login.name.empty() || login.name.size() > WIFI_NAME_MAX) return false;
  if (!login.password.empty() && !wifi_password_valid(login.password)) return false;
  tried_ = std::move(login);
  searching_ = false;
  trying_ = true;
  left_old_ = false;
  failed_ = false;
  try_ms_ = now_ms;
  on_connect(tried_);
  return true;
}

void WifiSetup::tick(uint32_t now_ms, const std::string &network) {
  if (searching_) {
    if (now_ms - search_ms_ >= SEARCH_MS) {
      searching_ = false;
      networks_.clear();
    } else if (!search_started_ && now_ms - attempt_ms_ >= SEARCH_RETRY_MS) {
      attempt_ms_ = now_ms;
      search_started_ = on_search();
    }
  }
  if (!trying_) return;
  // With a new password for the same network, the old connection must end first: it says
  // nothing about the new password.
  if (network.empty()) left_old_ = true;
  if (network == tried_.name && left_old_) {
    trying_ = false;
    saved_ = std::move(tried_);
    tried_ = {};
    on_save(saved_);
  } else if (now_ms - try_ms_ >= CONNECT_MS) {
    trying_ = false;
    failed_ = true;
    tried_.password.clear();
    on_connect(saved_);
  }
}

}  // namespace camper
