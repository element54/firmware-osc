// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's side of OSRP (https://github.com/element54/osrp), without
// any hardware: the port hands it its connections and the lines that come
// on them, the input edges it sees and the time, and sends what it gives
// back on each connection. The pins, the random source and the flash are
// reached through `Hardware` and `Storage`, so the same code runs on the
// board and in the tests on the host.
//
// Capabilities: `io` always; `persist` (`Features::persist`); `settings`
// with the port's settings (`Features::settings`, osc/settings.hpp);
// `update` with an `Updater` (osc/update.hpp); `bootloader`
// (`Features::bootloader`). With `update`, `bootloader` or a setting marked
// `auth`, the device offers `AUTH hmac` and takes `KEY` over serial links.
//
// Connections and the session (sections 3 and 4.1): the port numbers its
// connections (`ConnId`, any value it likes, unique while open) and says
// what each runs over. The device has at most one session; while it has
// one, a `HELLO` that would begin another is refused (`ERR held`) on every
// connection. Only a valid `HELLO` makes a connection active; `INFO` is
// answered on any. A session outlives a broken connection, so that its
// host can resume it on another; it ends by `BYE`, a restart, or 60 s
// after its host's last line that counts (`kSessionFor`). When a resume
// moves the session to another connection, the device ends the one before
// if it is TCP or Bluetooth LE (`take_ended`: the port closes it); a
// serial link stays open, no longer active.

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "osc/line.hpp"
#include "osc/settings.hpp"
#include "osc/sha256.hpp"
#include "osc/update.hpp"

namespace osc {

/// The TCP port OSRP listens on and announces by mDNS (sections 3 and 3.1).
constexpr uint16_t kTcpPort = 7350;

enum class Level : uint8_t { Low, High };
enum class Pull : uint8_t { None, Up, Down };

/// A pin the device offers; `id` is 1 to 128 (on an ESP32 the GPIO number).
struct PinInfo {
  uint8_t id;
  std::string label;
  bool in;
  bool out;
  bool pullup;
  bool pulldown;
};

/// What the device does with its pins, and its random source.
class Hardware {
 public:
  virtual ~Hardware() = default;
  virtual void make_input(uint8_t pin, Pull pull) = 0;
  /// Makes `pin` an output at `level`.
  virtual void make_output(uint8_t pin, Level level) = 0;
  /// Leaves `pin` floating, as an input without pull.
  virtual void release(uint8_t pin) = 0;
  virtual void write(uint8_t pin, Level level) = 0;
  virtual Level read(uint8_t pin) = 0;
  /// Fills `bytes` from a cryptographic random source (the chip's true
  /// random number generator): session ids and nonces (sections 4.1, 7.1).
  virtual void random(uint8_t* bytes, std::size_t size) = 0;
};

/// Where the device keeps what survives a restart: the configuration and
/// name (`cfg`, `name`, capability `persist`), the settings (`settings`)
/// and the key (`key`).
class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool save(std::string_view key, std::string_view value) = 0;
  /// `false` if nothing is stored under `key`.
  virtual bool load(std::string_view key, std::string& value) = 0;
  virtual bool erase(std::string_view key) = 0;
};

struct Identity {
  /// For people: tokens of at most 16 bytes.
  std::string firmware;
  std::string board;
  /// Fixed, 2–16 upper-case hex digits, an even number of them, e.g. from
  /// the chip's MAC address.
  std::string uid;
  /// Random for every start of the device.
  uint32_t boot;
};

/// Times in microseconds of the device clock since it started.
using Micros = uint64_t;

/// What a connection runs over (section 3). A UART that a radio module
/// bridges counts as `Tcp`: no `KEY` and no secrets over it.
enum class Transport : uint8_t { Serial, Tcp, Ble };

/// A connection, numbered by the port.
using ConnId = uint16_t;

/// What the port does once it has sent the device's output (the response
/// comes first).
enum class Request : uint8_t {
  None,
  /// `RESTART`: start again as after power-up.
  Restart,
  /// `UPDATE APPLY`: start the new image (`Updater::activate` was called).
  Apply,
  /// `BOOTLOADER`: start the maker's bootloader.
  Bootloader,
};

/// What a port offers beyond `io`.
struct Features {
  /// Capability `persist`: `CFG END save=1` and `NAME`.
  bool persist = false;
  /// Events the buffer holds, at least 256 (section 4.4).
  std::size_t buffer = 512;
  /// Capability `settings` while not empty, in the order hosts show them.
  std::vector<Setting> settings;
  /// Told of changes; may be null.
  SettingsPort* settings_port = nullptr;
  /// The settings go back to their defaults at every start
  /// (`CAP settings volatile=1`); none then has `restart`.
  bool settings_volatile = false;
  /// Capability `update`; may be null.
  Updater* updater = nullptr;
  /// Capability `bootloader`.
  bool bootloader = false;
};

/// Whether every word of `words` from `from` on is a `key=value` field.
bool only_fields(const std::vector<std::string>& words, std::size_t from);

class Device {
 public:
  /// The protocol version the device speaks.
  static constexpr const char* kProto = "1.0";
  static constexpr std::size_t kMinBuffer = 256;
  static constexpr Micros kTickEvery = 200'000;
  static constexpr Micros kResendAfter = 1'000'000;
  /// A session expires this long after its host's last line that counts
  /// (section 4.1).
  static constexpr Micros kSessionFor = 60'000'000;
  /// `in_touch` while the host's last line that counts is younger.
  static constexpr Micros kInTouchFor = 2'000'000;
  static constexpr Micros kNonceFor = 60'000'000;
  /// `AUTH` is busy this long after a wrong proof.
  static constexpr Micros kBusyFor = 1'000'000;
  /// `CFG WATCHDOG` in ms: without one, the least and the most it takes
  /// (section 4.3).
  static constexpr uint32_t kDefaultWatchdogMs = 2000;
  static constexpr uint32_t kMinWatchdogMs = 1500;
  static constexpr uint32_t kMaxWatchdogMs = 60000;
  // The watchdog strikes no later than the session expires (section 4.3).
  static_assert(static_cast<Micros>(kMaxWatchdogMs) * 1000 <= kSessionFor,
                "the watchdog strikes before the session expires");
  static_assert(kMinWatchdogMs <= kDefaultWatchdogMs && kDefaultWatchdogMs <= kMaxWatchdogMs,
                "the default watchdog lies within its limits");
  static constexpr uint32_t kMaxDebounce = 1'000'000;
  static constexpr std::size_t kMaxName = 32;
  /// `CFG LINK` lines one configuration takes; beyond it `too_long`. The
  /// specification asks for at least 64 (section 4.3).
  static constexpr std::size_t kMaxLinks = 128;
  static_assert(kMaxLinks >= 64, "a configuration takes at least 64 links");
  /// Bytes of an image hashed in one step of `poll`.
  static constexpr std::size_t kHashStep = 4096;

  Device(Identity identity, std::vector<PinInfo> pins, Hardware& hardware, Storage& storage,
         Features features = {});

  /// At power-up: takes the stored name, key, settings and configuration,
  /// and starts in the safe state (`SAFE power` with an output configured).
  void begin(Micros now);

  /// A connection began: a serial link that came up, a TCP connection
  /// accepted, a Bluetooth LE host subscribed on an encrypted link.
  void opened(ConnId conn, Transport transport, Micros now);
  /// The connection ended at the host's side (or the cable is gone).
  void closed(ConnId conn, Micros now);
  /// A line from `conn`, without its line end.
  void receive(ConnId conn, std::string_view text, Micros now);

  /// An input pin changed to `level` at `at` (not debounced yet).
  void edge(uint8_t pin, Level level, Micros at);
  /// `count` input edges were lost before they reached the core (e.g. the
  /// queue from the interrupt was full): told to the host in a log line,
  /// and every input is read again, so that none keeps an old level
  /// (section 4.4). Call it once the edges queued are handed over, with
  /// the count taken before that: an edge lost later is then told next
  /// time, and no older one still queued undoes the level read.
  void edges_lost(uint32_t count, Micros now);
  /// Debounces, ticks, sends events again and watches the host; call often.
  void poll(Micros now);

  /// A log line (`L level "text"`) on the active connection, if any.
  void log(const char* level, const std::string& text);

  /// Settings changed at the device itself (a button, the setup page),
  /// values as `SET` takes them, an empty one clearing a secret: stored at
  /// once, a `SETTING` event for each that changed. `false`, changing
  /// nothing, if a key or value is not one the device takes, the port
  /// refuses the settings (`SettingsPort::refuse`, its reason in `why`) or
  /// storing fails.
  bool change(const std::vector<std::pair<std::string, std::string>>& changes, Micros now,
              std::string* why = nullptr);
  /// Every setting back to its default (`Setting::initial`), at the device
  /// itself, as `change` with all of them: `true` if done (or nothing to do).
  bool reset_settings(Micros now);
  /// Removes the key, at the device itself (section 7.2: a forgotten key).
  bool clear_key();

  /// What to send on `conn`, lines with their line ends.
  std::string take_output(ConnId conn);
  /// The TCP and Bluetooth LE connections the device ended since the last
  /// call (the session was resumed on another connection): the port closes
  /// them. They are gone for the device already.
  std::vector<ConnId> take_ended();
  /// What the port must do after sending the output.
  Request take_request();

  /// The active connection, if any.
  std::optional<ConnId> active() const { return active_; }
  /// While the device has a session, what the connection that began or
  /// last resumed it runs over, whether it is still open or not: a port
  /// may switch its other radios off meanwhile (osc/radios.hpp).
  std::optional<Transport> holder() const;
  /// The number of that connection, for a port whose numbers say more than
  /// the transport (e.g. TCP over Ethernet or Wi-Fi).
  std::optional<ConnId> holder_conn() const;
  /// The connection over `transport` that has been open longest and is not
  /// active: the one to close when a new one finds no room.
  std::optional<ConnId> oldest_inactive(Transport transport) const;
  /// The connections over `transport` the device has open.
  std::size_t count(Transport transport) const;
  /// With more than `kept` connections over `transport` open (a new one
  /// found no room), the one to close: `oldest_inactive`, so the session's
  /// host finds room to resume.
  std::optional<ConnId> to_close(Transport transport, std::size_t kept) const;
  /// Whether the device has a session (`held=1` in `INFO`).
  bool held() const { return !session_.empty(); }
  /// Whether the session's host is on its active connection and sent its
  /// last line that counts less than `kInTouchFor` ago (osc/keep.hpp).
  bool in_touch(Micros now) const;

  /// `cfg` of the configuration in force: 16 hex digits or `none`.
  const std::string& cfg() const { return config_.cfg; }
  const std::string& name() const { return name_; }
  bool in_safe_state() const { return outputs_safe_; }
  /// Times the watchdog put the outputs in the safe state since `begin`.
  uint32_t watchdog_strikes() const { return watchdog_strikes_; }
  /// Sessions ended by `BYE` since `begin`.
  uint32_t byes() const { return byes_; }
  /// The value of a setting in force (for one with `restart`, the one it
  /// had at start), or null if there is no such setting.
  const std::string* setting(std::string_view key) const;
  bool has_key() const { return has_key_; }

 private:
  /// The host tests reach inside, e.g. to the last event numbers.
  friend struct DeviceTestAccess;

  struct Connection {
    ConnId id;
    Transport transport;
    /// A line with a checksum came: lines without one are dropped.
    bool need_checksum;
    std::string output;
  };
  struct Input {
    uint8_t pin;
    Pull pull;
    uint32_t debounce_us;
    Level reported;
    Level raw;
    bool pending;
    /// A change went back within the debounce time; if it comes again in
    /// time, it began at `first_edge`.
    bool bounced;
    Micros first_edge;
    Micros last_edge;
  };
  struct Output {
    uint8_t pin;
    Level init;
    Level safe;
    /// What the output takes while no link holds it.
    Level wanted;
    /// The links holding it now.
    uint16_t holders;
  };
  struct Link {
    uint8_t input;
    uint8_t output;
    Level when;
    Level set;
    bool latch;
    bool holding;
  };
  struct Config {
    bool present = false;
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::vector<Link> links;
    uint32_t watchdog_ms = kDefaultWatchdogMs;
    std::string cfg = "none";
  };
  struct Event {
    uint32_t seq;
    std::string text;
    /// For a `LOST` event, its count.
    uint32_t lost;
  };
  struct Answer {
    std::vector<Line> data;
    Line final;
    /// The response comes later, from `poll` (an image checked in steps).
    bool deferred = false;
  };
  /// The proof a command carried, and the nonce it used up.
  struct Proof {
    bool given = false;
    bool well_formed = false;
    Digest value{};
    bool nonce_good = false;
    uint8_t nonce[16] = {};
  };
  struct Update {
    bool on = false;
    bool sealed = false;
    uint32_t size = 0;
    uint32_t chunk = 0;
    Digest sha{};
    std::vector<bool> blocks;
    /// `END` or `APPLY` hashing the image in steps, to answer `number` on
    /// `conn` once done.
    bool hashing = false;
    bool applying = false;
    ConnId conn = 0;
    uint32_t number = 0;
    std::vector<std::string> words;
    uint32_t hashed = 0;
    bool read_failed = false;
    Sha256 progress;
  };

  Connection* connection(ConnId conn);
  const Connection* connection(ConnId conn) const;
  void hello(Connection& conn, const Line& line, std::string_view content, Micros now);
  Answer hello_answer() const;
  Answer info_answer() const;
  /// `trial=1|0` from the updater (capability `update`).
  std::string trial_field() const;
  void end_active(Micros now);
  void begin_afresh();
  /// Ends the session at expiry: safe (no `SAFE` of its own), free.
  void expire(Micros now);
  bool expired(Micros now) const;
  void respond(Connection& conn, uint32_t number, Answer answer, bool keep);

  Answer command(const std::vector<std::string>& words, Micros now);
  Answer caps() const;
  Answer pins() const;
  Answer configure(const std::vector<std::string>& words, Micros now);
  Answer start(const std::vector<std::string>& words, Micros now);
  Answer out(const std::vector<std::string>& words);
  Answer release_outputs(const std::vector<std::string>& words, Micros now);
  Answer io() const;
  Answer set_name(const std::vector<std::string>& words);
  Answer list_settings(const std::vector<std::string>& words) const;
  Answer set(const std::vector<std::string>& words, Micros now);
  Answer restart(const std::vector<std::string>& words);
  Answer auth(const std::vector<std::string>& words, Micros now);
  Answer key(const std::vector<std::string>& words, Micros now);
  Answer update(const std::vector<std::string>& words, Micros now);
  Answer bootloader(const std::vector<std::string>& words, Micros now);

  /// Adds the line `words` (after `CFG`) to `config`; an error code if it
  /// does not fit.
  const char* add_line(Config& config, const std::vector<std::string>& words) const;
  /// Checks `config` as a whole; an error code if it does not fit.
  const char* check(const Config& config) const;
  static std::string canonical(const Config& config);
  void apply(Config config, Micros now);

  const PinInfo* pin(uint8_t id) const;
  Input* input(uint8_t pin);
  Output* output(uint8_t pin);
  const Output* output(uint8_t pin) const;
  bool held_output(uint8_t pin) const;
  void set_holding(Link& link, bool holding);
  /// Rebuilds `output_at_` and the outputs' `holders` from the links.
  void index_outputs();
  /// Reports the changes of inputs due before `before` (`inclusive`: at it
  /// too), by the time they were due and then by pin; links switch at
  /// `now`.
  void settle(Micros before, bool inclusive, Micros now);
  /// Takes the level every input reads at `now`, after edges were lost.
  void read_inputs_again(Micros now);
  Level level_of(const Output& output) const;
  void drive(const Output& output);
  void commit(Input& input, Micros now);
  void enter_safe_state(const char* reason, Micros now);

  void push_event(std::string text, Micros now, bool safe = false);
  void buffer_lost(Micros now);
  void send_events(Micros now);
  void acknowledge(uint32_t seq, Micros now);
  void send_active(Kind kind, uint32_t number, std::vector<std::string> fields);

  bool auth_offered() const;
  /// Checks the proof of a protected action on `text`; an error code if it
  /// fails.
  const char* prove(const std::string& text, Micros now);
  bool save_settings(const std::vector<std::string>& values);
  /// What the port says of `values` (every setting, in order): empty if it
  /// takes them (`SettingsPort::refuse`).
  std::string refusal(const std::vector<std::string>& values) const;
  int setting_index(std::string_view key) const;
  void drop_update();
  /// Starts hashing the image for `END` or `APPLY`; answers at once if
  /// one step does it.
  Answer start_hashing(bool applying, Micros now);
  /// Hashes the next step of the image; `true` once all is hashed.
  bool hash_step();
  /// The response to `END` or `APPLY` once the image is hashed.
  Answer finish_hashing(Micros now);
  /// The number of the command being carried out.
  uint32_t current_number_ = 0;

  Identity identity_;
  std::vector<PinInfo> pins_;
  Hardware& hardware_;
  Storage& storage_;
  Features features_;
  std::string name_;

  std::vector<Connection> connections_;
  std::optional<ConnId> active_;
  /// The connection of the command being carried out.
  Connection* current_ = nullptr;
  std::vector<ConnId> ended_;
  Request request_ = Request::None;
  uint32_t conn_count_ = 0;
  /// The session's current id, 16 hex digits; empty for none.
  std::string session_;
  /// The id a resume came with, which resumes too until the first line
  /// that counts after it (section 4.1); empty for none.
  std::string kept_;
  /// What the connection that began or last resumed the session runs over.
  Transport session_transport_ = Transport::Serial;
  ConnId session_conn_ = 0;
  /// The last valid HELLO, without its checksum, while it may be sent again.
  std::string hello_line_;
  bool hello_repeatable_ = false;
  /// The host's last line that counts (section 2): the watchdog and the
  /// session's expiry count from it.
  Micros last_count_ = 0;
  Micros last_tick_ = 0;

  /// The last command of the active connection, to answer it again.
  bool has_last_ = false;
  uint32_t last_number_ = 0;
  std::vector<std::string> last_words_;
  std::vector<std::string> last_lines_;

  Config config_;
  /// Where each pin's output is in `config_.outputs`, −1 for none.
  std::array<int16_t, 129> output_at_;
  std::optional<Config> collecting_;
  /// The error of the first configuration line refused while collecting,
  /// which spoils the collection.
  const char* spoiled_ = nullptr;
  /// The outputs' part of the safe state.
  bool outputs_safe_ = false;
  uint32_t watchdog_strikes_ = 0;
  uint32_t byes_ = 0;

  std::deque<Event> buffer_;
  /// Events start going out with `START`.
  bool events_on_ = false;
  uint32_t last_seq_ = 0;
  uint32_t acked_ = 0;
  uint32_t sent_upto_ = 0;
  uint32_t highest_sent_ = 0;
  /// Events dropped and not yet reported in a `LOST` event.
  uint32_t lost_ = 0;
  Micros resend_since_ = 0;
  /// While a command is carried out: events wait until its response is out.
  bool answering_ = false;

  /// Each setting's value stored, and in force.
  std::vector<std::string> stored_;
  std::vector<std::string> in_force_;
  std::optional<std::vector<std::pair<std::size_t, std::string>>> changes_;
  const char* set_spoiled_ = nullptr;

  bool has_key_ = false;
  uint8_t key_[32] = {};
  bool has_nonce_ = false;
  uint8_t nonce_[16] = {};
  ConnId nonce_conn_ = 0;
  Micros nonce_at_ = 0;
  bool failed_ = false;
  Micros failed_at_ = 0;
  Proof proof_;

  Update update_;
};

}  // namespace osc
