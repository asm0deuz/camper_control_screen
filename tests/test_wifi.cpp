// Tests of wifi_setup.h: searching, trying, saving and going back.
#include <gtest/gtest.h>

#include "wifi_setup.h"

using namespace camper;

struct WifiTest : testing::Test {
  WifiTest() {
    wifi.on_search = [this] {
      searches++;
      return radio_free;
    };
    wifi.on_connect = [this](const WifiLogin &l) { used.push_back(l.name + "/" + l.password); };
    wifi.on_save = [this](const WifiLogin &l) { saved.push_back(l.name + "/" + l.password); };
    wifi.begin({"old", "old-password"});
  }
  void run(uint32_t ms, const std::string &network) {
    for (const uint32_t end = now + ms; now != end; now += 100) wifi.tick(now, network);
  }
  WifiSetup wifi;
  uint32_t now = 0u - 5000;  // the millisecond counter wraps during the tests
  bool radio_free = true;
  int searches = 0;
  std::vector<std::string> used, saved;
};

TEST_F(WifiTest, SavesANetworkThatWorks) {
  EXPECT_TRUE(wifi.connect({"new", "password"}, now));
  EXPECT_TRUE(wifi.trying());
  run(1000, "old");
  run(5000, "");
  EXPECT_TRUE(saved.empty());
  run(1000, "new");
  EXPECT_FALSE(wifi.trying());
  EXPECT_FALSE(wifi.failed());
  EXPECT_EQ(wifi.saved_name(), "new");
  EXPECT_EQ(used, (std::vector<std::string>{"new/password"}));
  EXPECT_EQ(saved, (std::vector<std::string>{"new/password"}));
}
TEST_F(WifiTest, GoesBackToTheOldNetwork) {
  wifi.connect({"new", "wrong-password"}, now);
  EXPECT_FALSE(wifi.connect({"other", "password"}, now));  // one at a time
  run(WifiSetup::CONNECT_MS + 200, "");
  EXPECT_TRUE(wifi.failed());
  EXPECT_EQ(wifi.tried_name(), "new");
  EXPECT_EQ(wifi.saved_name(), "old");
  EXPECT_EQ(used.back(), "old/old-password");
  EXPECT_TRUE(saved.empty());
}
TEST_F(WifiTest, TheOldConnectionSaysNothingAboutANewPassword) {
  wifi.connect({"old", "new-password"}, now);
  run(1000, "old");
  EXPECT_TRUE(wifi.trying());
  run(1000, "");
  run(1000, "old");
  EXPECT_EQ(saved, (std::vector<std::string>{"old/new-password"}));
}
TEST_F(WifiTest, RefusesWhatCannotBeRight) {
  EXPECT_FALSE(wifi.connect({"", "password"}, now));
  EXPECT_FALSE(wifi.connect({std::string(33, 'x'), "password"}, now));
  EXPECT_FALSE(wifi.connect({"new", "1234567"}, now));
  EXPECT_FALSE(wifi.connect({"new", std::string(64, 'x')}, now));
  EXPECT_FALSE(wifi.connect({"new", "passw\xC3\xB6rd"}, now));
  EXPECT_TRUE(used.empty());
  EXPECT_TRUE(wifi.connect({"open", ""}, now));
}
TEST_F(WifiTest, ListsEveryNameOnceStrongestFirst) {
  wifi.found({{"nobody asked", -40, true}});
  EXPECT_TRUE(wifi.networks().empty());
  wifi.search(now);
  run(200, "old");
  std::vector<WifiNetwork> all{{"a", -80, true}, {"b", -60, false}, {"a", -50, true}, {"", -30, true}};
  for (int i = 0; i < 30; i++) all.push_back({"n" + std::to_string(i), -90, true});
  wifi.found(all);
  EXPECT_FALSE(wifi.searching());
  ASSERT_EQ(wifi.networks().size(), WifiSetup::MAX_NETWORKS);
  EXPECT_EQ(wifi.networks()[0].name, "a");
  EXPECT_EQ(wifi.networks()[0].signal, -50);
  EXPECT_EQ(wifi.networks()[1].name, "b");
}
TEST_F(WifiTest, SearchWaitsForTheRadioAndEnds) {
  radio_free = false;
  wifi.search(now);
  run(7000, "old");
  EXPECT_EQ(searches, 3);
  radio_free = true;
  run(20000, "old");
  EXPECT_EQ(searches, 4);
  EXPECT_FALSE(wifi.searching());  // no answer
  wifi.connect({"new", "password"}, now);
  wifi.search(now);  // would disturb the attempt
  EXPECT_FALSE(wifi.searching());
}
