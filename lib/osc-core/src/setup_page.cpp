// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/setup_page.hpp"

#include "osc/settings.hpp"
#include "text.hpp"

namespace osc {
namespace setup {

namespace {

std::string page(const Identity& me, const std::string& body) {
  return "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
         "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
         "<title>OSC setup</title><style>body{font-family:sans-serif;max-width:28em;"
         "margin:2em auto;padding:0 1em}label{display:block;margin:1em 0 .3em}"
         "input{width:100%;padding:.5em;box-sizing:border-box}button{margin-top:1.5em;"
         "padding:.6em 1.2em}small{color:#666}</style></head><body><h1>OSC</h1>" +
         body + "<p><small>uid " + escape(me.uid) + " &middot; " + escape(me.board) +
         " &middot; " + escape(me.firmware) + "</small></p></body></html>";
}

}  // namespace

std::string escape(std::string_view text) {
  std::string out;
  for (char c : text) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default: out += c;
    }
  }
  return out;
}

std::string form_page(const Identity& me, const std::string& ssid) {
  return page(me,
              "<p>Choose the Wi-Fi network this track controller joins.</p>"
              "<form method=\"post\" action=\"/\"><label for=\"s\">Network (SSID)</label>"
              "<input id=\"s\" name=\"ssid\" maxlength=\"32\" required value=\"" +
                  escape(ssid) +
                  "\"><label for=\"p\">Password</label>"
                  "<input id=\"p\" name=\"password\" type=\"password\" minlength=\"8\" "
                  "maxlength=\"63\">"
                  "<small>Empty for an open network, else 8 to 63 characters.</small>"
                  "<button type=\"submit\">Save and connect</button></form>");
}

std::string saved_page(const Identity& me, const std::string& ssid) {
  return page(me, "<p>Saved. The controller restarts and joins <b>" + escape(ssid) +
                      "</b>. If it cannot, this network comes back in a minute.</p>");
}

std::string refused_page(const Identity& me, const std::string& why) {
  return page(me, "<p>Not saved: " + escape(why) + ".</p>");
}

std::string refuse_network(const std::string& ssid, const std::string& password) {
  if (ssid.empty()) return "no network given";
  if (ssid.size() > 32) return "a network name has at most 32 bytes";
  return refuse_radio_settings({{kWifiPassword, password}});
}

std::string form_value(std::string_view body, std::string_view key) {
  std::size_t start = 0;
  while (start <= body.size()) {
    std::size_t end = body.find('&', start);
    if (end == std::string_view::npos) end = body.size();
    const std::string_view pair = body.substr(start, end - start);
    const std::size_t eq = pair.find('=');
    if (eq != std::string_view::npos && pair.substr(0, eq) == key) {
      std::string value;
      for (std::size_t i = eq + 1; i < pair.size(); ++i) {
        uint8_t byte = 0;
        if (pair[i] == '+') {
          value += ' ';
        } else if (pair[i] == '%' && i + 2 < pair.size() &&
                   text::parse_hex(pair.substr(i + 1, 2), &byte, 1)) {
          value += static_cast<char>(byte);
          i += 2;
        } else {
          value += pair[i];
        }
      }
      return value;
    }
    start = end + 1;
  }
  return {};
}

std::vector<TxtRecord> txt_records(const Identity& me, const std::string& name) {
  std::vector<TxtRecord> records = {
      {"proto", Device::kProto}, {"uid", me.uid}, {"board", me.board}, {"fw", me.firmware}};
  if (!name.empty()) records.push_back({"name", name});
  return records;
}

}  // namespace setup
}  // namespace osc
