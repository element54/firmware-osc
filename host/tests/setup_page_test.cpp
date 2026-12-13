// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Wi-Fi setup page and the mDNS announcement the ports with Wi-Fi
// share (osc/setup_page.hpp).

#include <string>

#include "check.hpp"
#include "osc/device.hpp"
#include "osc/setup_page.hpp"

namespace {

const osc::Identity kMe{"0.4.0", "esp32c3", "7C1F0A93D2E4", 1};

bool has(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

}  // namespace

TEST(setup_page_escapes_what_people_typed) {
  CHECK_EQ(osc::setup::escape("a<b>&\"c\""), std::string("a&lt;b&gt;&amp;&quot;c&quot;"));
  CHECK_EQ(osc::setup::escape("plain"), std::string("plain"));
}

TEST(setup_form_shows_the_network_and_the_password_limits) {
  const std::string html = osc::setup::form_page(kMe, "Track <1>");
  CHECK(has(html, "<!DOCTYPE html>"));
  CHECK(has(html, "value=\"Track &lt;1&gt;\""));
  CHECK(has(html, "name=\"ssid\" maxlength=\"32\" required"));
  CHECK(has(html, "type=\"password\" minlength=\"8\" maxlength=\"63\""));
  CHECK(has(html, "uid 7C1F0A93D2E4 &middot; esp32c3 &middot; 0.4.0"));
}

TEST(setup_page_says_saved_or_why_not) {
  CHECK(has(osc::setup::saved_page(kMe, "a&b"), "joins <b>a&amp;b</b>"));
  CHECK(has(osc::setup::refused_page(kMe, "no <network>"), "Not saved: no &lt;network&gt;."));
}

TEST(setup_form_refuses_a_network_the_settings_would_not_take) {
  CHECK(osc::setup::refuse_network("Track", "").empty());
  CHECK(osc::setup::refuse_network("Track", "12345678").empty());
  CHECK(osc::setup::refuse_network(std::string(32, 's'), std::string(63, 'p')).empty());
  CHECK(!osc::setup::refuse_network("", "12345678").empty());
  CHECK(!osc::setup::refuse_network(std::string(33, 's'), "").empty());
  CHECK(!osc::setup::refuse_network("Track", "1234567").empty());
  CHECK(!osc::setup::refuse_network("Track", std::string(64, 'p')).empty());
}

TEST(setup_form_values_are_url_decoded) {
  const std::string body = "ssid=My+Track%21&password=p%26ss%3dw%C3%B6rd&x=%zz%4";
  CHECK_EQ(osc::setup::form_value(body, "ssid"), std::string("My Track!"));
  CHECK_EQ(osc::setup::form_value(body, "password"), std::string("p&ss=w\xc3\xb6rd"));
  // A broken escape stays as it is.
  CHECK_EQ(osc::setup::form_value(body, "x"), std::string("%zz%4"));
  CHECK_EQ(osc::setup::form_value(body, "missing"), std::string());
  CHECK_EQ(osc::setup::form_value("ssid=", "ssid"), std::string());
}

TEST(mdns_txt_records_name_the_device) {
  const auto without = osc::setup::txt_records(kMe, "");
  CHECK_EQ(without.size(), std::size_t(4));
  CHECK_EQ(std::string(without[0].key), std::string("proto"));
  CHECK_EQ(without[0].value, std::string(osc::Device::kProto));
  CHECK_EQ(std::string(without[1].key), std::string("uid"));
  CHECK_EQ(without[1].value, std::string("7C1F0A93D2E4"));
  CHECK_EQ(std::string(without[2].key), std::string("board"));
  CHECK_EQ(without[2].value, std::string("esp32c3"));
  CHECK_EQ(std::string(without[3].key), std::string("fw"));
  CHECK_EQ(without[3].value, std::string("0.4.0"));
  const auto with = osc::setup::txt_records(kMe, "Basement");
  CHECK_EQ(with.size(), std::size_t(5));
  CHECK_EQ(std::string(with[4].key), std::string("name"));
  CHECK_EQ(with[4].value, std::string("Basement"));
}
