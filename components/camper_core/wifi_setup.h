// wifi_setup.h - choosing a Wi-Fi network on the panel.
//
// Used by: panel.h (the pages) and camper_wifi, which carries out the actions.
//
// A new network is tried first and only saved once it works. Otherwise the panel goes
// back to the old one, so that a typing mistake does not cut off the camper.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace camper {

struct WifiNetwork {
  std::string name;
  int signal = -100;    // dBm
  bool secured = true;  // needs a password
};

struct WifiLogin {
  std::string name;      // empty: no network
  std::string password;  // empty: open network
};

/// Limits of the Wi-Fi standard.
inline constexpr size_t WIFI_NAME_MAX = 32;
inline constexpr size_t WIFI_PASSWORD_MIN = 8;
inline constexpr size_t WIFI_PASSWORD_MAX = 63;

class WifiSetup {
 public:
  static constexpr uint32_t CONNECT_MS = 45000;      // finding, logging in, getting an address
  static constexpr uint32_t SEARCH_MS = 20000;
  static constexpr uint32_t SEARCH_RETRY_MS = 3000;  // while the radio is busy
  static constexpr size_t MAX_NETWORKS = 20;

  /// Actions of the hardware side. All must be set before tick().
  std::function<bool()> on_search;  // false: not possible at this moment
  std::function<void(const WifiLogin &login)> on_connect;  // leave the current network, use this one
  std::function<void(const WifiLogin &login)> on_save;

  /// The network that was saved before, which the hardware side already uses.
  void begin(WifiLogin saved) { saved_ = std::move(saved); }

  void search(uint32_t now_ms);
  /// Result of a search. Ignored if nobody asked for one: the list must not move while
  /// somebody is choosing.
  void found(std::vector<WifiNetwork> networks);
  /// Try a network. False if the name or password cannot be right, or one is being tried.
  bool connect(WifiLogin login, uint32_t now_ms);
  /// Call from loop(). network: name of the connected network, empty = not connected.
  void tick(uint32_t now_ms, const std::string &network);

  bool searching() const { return searching_; }
  bool trying() const { return trying_; }
  /// True if a network is saved.
  bool configured() const { return !saved_.name.empty(); }
  const std::string &saved_name() const { return saved_.name; }
  const std::string &tried_name() const { return tried_.name; }
  /// The last network that was tried did not work.
  bool failed() const { return failed_; }
  /// Strongest first, every name once.
  const std::vector<WifiNetwork> &networks() const { return networks_; }

 private:
  WifiLogin saved_, tried_;
  std::vector<WifiNetwork> networks_;
  bool searching_ = false, search_started_ = false;
  bool trying_ = false, left_old_ = false, failed_ = false;
  uint32_t search_ms_ = 0, attempt_ms_ = 0, try_ms_ = 0;
};

/// True if this can be a WPA2 password: 8 to 63 characters that every keyboard has.
bool wifi_password_valid(const std::string &password);

}  // namespace camper
