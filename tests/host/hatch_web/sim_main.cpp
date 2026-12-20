// A pretend Hatch behind the real request code, for the page: one request per line on stdin (a JSON object with
// post, path, query, body), one reply per line on stdout (status, body). tests/hatch_web_sim.py puts a small web
// server in front of it. Paths under /__sim/ change the pretend Hatch itself (Home Assistant connected, no time, ...).
// A line with "action" is one of Home Assistant's two actions instead ("hatch_request" with "body", "hatch_items"
// with "offset"): its reply line is the action's own reply, as Home Assistant would get it. The Hatch app's tests
// (outside this repository) use the pretend Hatch that way.
#include "fake_device.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>

using namespace esphome::hatch_web;

int main() {
  FakeDevice dev;
  Api api{dev};
  bool window = false;   // the bottom button's window for requests over the Hatch's own network
  std::string line;
  while (std::getline(std::cin, line)) {
    JsonDocument in, out;
    if (deserializeJson(in, line) != DeserializationError::Ok) continue;
    const std::string path = in["path"] | "", action = in["action"] | "";
    if (!action.empty()) {
      if (action == "hatch_request") api.ha_request(in["body"] | "", out.to<JsonObject>());
      else if (action == "hatch_items") api.ha_items(in["offset"] | 0L, out.to<JsonObject>());
      else out["error"] = "no such action";
      std::string text;
      serializeJson(out, text);
      std::cout << text << std::endl;
      continue;
    }
    Reply r;
    if (path.rfind("/__sim/", 0) == 0) {
      const std::string what = path.substr(7), query = in["query"] | "";
      const bool on = internal::query_value(query, "on") != "0";
      if (what == "ha") dev.ha = on;
      else if (what == "time") dev.time_valid = on;
      // Home Assistant reports its timezone: /__sim/hazone?zone=berlin (sydney, newfoundland, kathmandu, central).
      else if (what == "hazone") dev.report(FakeDevice::named_zone(internal::query_value(query, "zone")));
      else if (what == "fail") dev.fail_save = on;
      else if (what == "busy") dev.card_busy = on;
      else if (what == "lag") dev.sound_lag_ms = std::atol(internal::query_value(query, "ms").c_str());
      else if (what == "first_login") { dev.first_login = on; dev.setup_network = on; }
      // A new Hatch on its own Wi-Fi, with networks around it (for looking at the set-up screen).
      else if (what == "setup") {
        dev.setup_network = on; dev.wifi_kept = !on;
        dev.seen = on ? std::vector<WifiSeen>{{"Maple House", -48, true}, {"Maple House Guest", -52, true}, {"NETGEAR-5G", -71, true}, {"CoffeeShop", -84, false}} : std::vector<WifiSeen>{};
      }
      // A Hatch that has a home Wi-Fi, reached over its own network (it lost its Wi-Fi, or travel mode's page):
      // "own" puts the page there, "window" presses the bottom button.
      else if (what == "own") { dev.setup_network = on; dev.wifi_kept = true; window = false; }
      else if (what == "window") window = on;
      // A Hatch without a card (the 1st generation): its own sounds, as hatch-gen1.yaml names them.
      else if (what == "nocard") {
        dev.has_sd = !on;
        dev.own = !on ? std::vector<OwnSound>{} : std::vector<OwnSound>{
            {"White Noise", "hatch-noise://white", 0}, {"Pink Noise", "hatch-stock://2", 0}, {"Brown Noise", "hatch-noise://brown", 0},
            {"Ocean", "hatch-stock://4", 0}, {"Heartbeat", "hatch-stock://0", 0}, {"Water", "hatch-stock://1", 0},
            {"Dryer", "hatch-stock://3", 0}, {"Wind", "hatch-stock://5", 0}, {"Rain", "hatch-stock://6", 0},
            {"Birds", "hatch-stock://8", 0}, {"Crickets", "hatch-stock://9", 0}, {"Brahms Lullaby", "hatch-stock://10", 3},
            {"Twinkle Twinkle", "hatch-stock://12", 3}, {"Rock-a-bye Baby", "hatch-stock://13", 3}};
      }
      else if (what == "tick") { if (dev.sound_now.state == Playing::PLAYING && dev.sound_now.position >= 0) dev.sound_now.position += 30; }
      else if (what == "log") {
        JsonDocument d;
        auto a = d["log"].to<JsonArray>();
        for (const auto &l : dev.log) a.add(l);
        dev.log.clear();
        serializeJson(d, r.body);
      }
      if (r.body.empty()) r.body = "{\"ok\":true}";
    } else {
      // "upload": 1 the file is about to come ("bytes" long), 2 it is all there, 3 it was given up (hatch_web_sim.py
      // takes the bytes themselves, as the Hatch's web server does).
      r = api.handle(Request{in["post"] | false, path, in["query"] | "", in["body"] | "", dev.setup_network,
                             static_cast<UploadStep>(in["upload"] | 0), in["bytes"] | 0ull, window});
    }
    out["status"] = r.status;
    out["body"] = r.body;
    std::string text;
    serializeJson(out, text);
    std::cout << text << std::endl;
  }
  return 0;
}
