// SPDX-License-Identifier: MIT
//
// The device's side of OSRP (https://github.com/element54/osrp), without
// any hardware: the port hands it its connections and the lines that come
// on them, the input edges it sees and the time, and sends what it gives
// back on each connection. The pins, the flash and the firmware slot are
// reached through `Hardware`, `Storage` and `Updater`, so the same code
// runs on the board and in the tests on the host.
//
// Capabilities: `io` always; `settings` with the port's settings
// (`Features::settings`, osc/settings.hpp); `update` with an `Updater`
// (osc/update.hpp), over serial links only.
//
// Two modes (section 1). In host operation a host's configuration is in
// force (`CFG END`): the device reports its inputs and switches its outputs
// as the host commands, but for chaos inputs, which switch the outputs off
// in the device. Without one the device runs its own operation: every
// `CFG END` also stores that configuration, and the own operation uses the
// stored one: its outputs without `chaos=0` are the track power (on means
// away from `off`), those with `chaos=0` stay off, and each activation of
// a chaos input (its reported level changing to its chaos level) switches
// the track power off when it is on and on when it is off. At power-up the
// track power is on, unless a chaos input stands at its level then; after
// any other start, a `BYE` and an action that ends host operation it stays
// off until the next activation. Never set up, the own operation drives
// nothing.
//
// Connections (section 3): the port numbers its connections (`ConnId`, any
// value it likes, unique while open) and says what each runs over. The
// newest valid `HELLO` makes its connection the active one; the one active
// before ends (a TCP or Bluetooth LE connection is closed: `take_ended`, a
// serial link stays open, no longer active). The end of the active
// connection changes nothing but that no connection is active then; an
// action at the device (`act`, or the activation of a chaos input of the
// configuration) while host operation has no active connection ends it.

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "osc/keep.hpp"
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

/// What the device does with its pins.
class Hardware {
 public:
  virtual ~Hardware() = default;
  virtual void make_input(uint8_t pin, Pull pull) = 0;
  /// Makes `pin` an output at `level`.
  virtual void make_output(uint8_t pin, Level level) = 0;
  /// Releases `pin`, as the port documents (an input without pull).
  virtual void release(uint8_t pin) = 0;
  virtual void write(uint8_t pin, Level level) = 0;
  virtual Level read(uint8_t pin) = 0;
};

/// Where the device keeps what survives a restart: the name (`name`), the
/// settings (`settings`) and the configuration of its own operation
/// (`own`, the latest configuration a host put in force).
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
  /// From a true random source, new at every start of the device.
  uint32_t boot;
};

/// Times in microseconds of the device clock since it started.
using Micros = uint64_t;

/// What a connection runs over (section 3). A UART that a radio module
/// bridges counts as `Tcp`: no firmware update over it.
enum class Transport : uint8_t { Serial, Tcp, Ble };

/// A connection, numbered by the port.
using ConnId = uint16_t;

/// How the device started (section 4.6).
enum class Start : uint8_t {
  /// Switched on (or a start the chip cannot tell from it).
  PowerUp,
  /// `RESTART`, `UPDATE APPLY`, a crash, a watchdog, a brownout: the own
  /// operation keeps the track power off until someone acts at the device.
  Other,
};

/// What the port does once it has sent the device's output (the response
/// comes first).
enum class Request : uint8_t {
  None,
  /// `RESTART`: start again.
  Restart,
  /// `UPDATE APPLY`: start the new image (`Updater::activate` was called).
  Apply,
};

/// What a port offers beyond `io`.
struct Features {
  /// The port can store a name (`NAME`); else `NAME` is `unsupported`.
  bool name = true;
  /// Events the buffer holds, at least 64 (section 4.4).
  std::size_t buffer = 512;
  /// Capability `settings` while not empty, in the order hosts show them.
  std::vector<Setting> settings;
  /// Told of changes; may be null.
  SettingsPort* settings_port = nullptr;
  /// Capability `update`; may be null.
  Updater* updater = nullptr;
  /// Writing flash may miss input edges (interrupts off meanwhile): the
  /// device reads its inputs again after its own flash work (section 4.6).
  bool flash_misses_edges = false;
};

class Device {
 public:
  /// The protocol version the device speaks.
  static constexpr const char* kProto = "1.0";
  static constexpr std::size_t kMinBuffer = 64;
  /// Ticks at least every 250 ms (section 4.6); some margin for the port's
  /// rounds.
  static constexpr Micros kTickEvery = 200'000;
  /// A command not done this long after it was read sends `WAIT`
  /// (section 2: the first line within 1 s).
  static constexpr Micros kWaitAfter = 500'000;
  static constexpr Micros kFirstLineWithin = 1'000'000;
  static constexpr uint32_t kMaxDebounce = 1'000'000;
  static constexpr std::size_t kMaxName = 32;
  /// Bytes of an image hashed in one step of `poll`.
  static constexpr std::size_t kHashStep = 4096;

  Device(Identity identity, std::vector<PinInfo> pins, Hardware& hardware, Storage& storage,
         Features features = {});

  /// At the start: takes the stored name, settings and the configuration
  /// of the own operation, and starts that.
  void begin(Micros now, Start start = Start::PowerUp);

  /// A connection began: a serial link that came up, a TCP connection
  /// accepted, a Bluetooth LE host subscribed on an encrypted link.
  void opened(ConnId conn, Transport transport, Micros now);
  /// The connection ended at the host's side (or the cable is gone).
  void closed(ConnId conn, Micros now);
  /// A line from `conn`, without its `\n`.
  void receive(ConnId conn, std::string_view text, Micros now);

  /// An input pin changed to `level` at `at` (not debounced yet).
  void edge(uint8_t pin, Level level, Micros at);
  /// `count` input edges were lost before they reached the core (e.g. the
  /// queue from the interrupt was full): told in a debug line, and every
  /// input is read again, so that none keeps an old level (section 4.4).
  /// Call it once the edges queued are handed over, with the count taken
  /// before that: an edge lost later is then told next time, and no older
  /// one still queued undoes the level read.
  void edges_lost(uint32_t count, Micros now);
  /// Someone acted at the device (e.g. a short press on the board's
  /// button). Ends host operation while no connection is active; switches
  /// nothing on (section 4.6).
  void act(Micros now);
  /// Debounces, reports, ticks and finishes long commands; call often.
  void poll(Micros now);

  /// Debug output as a plain text line on the active connection, if any
  /// (section 3): not OSRP, so a host drops it. Never with a secret.
  void log(const char* level, const std::string& text);

  /// Settings changed at the device itself (a button, the setup page),
  /// values as `SET` takes them, an empty one clearing a secret: stored at
  /// once. `false`, changing nothing, if a key or value is not one the
  /// device takes, the port refuses the settings (`SettingsPort::refuse`,
  /// its reason in `why`) or storing fails.
  bool change(const std::vector<std::pair<std::string, std::string>>& changes, Micros now,
              std::string* why = nullptr);
  /// Every setting back to its default (`Setting::initial`), at the device
  /// itself, as `change` with all of them: `true` if done (or nothing to do).
  bool reset_settings(Micros now);

  /// The port's own rule keeps the firmware on trial (section 8): only
  /// after a valid `HELLO` since the start; buffers `KEPT`. `false` if
  /// there is nothing to keep, no `HELLO` came yet or keeping failed
  /// (`Updater::keep`; then no `KEPT` and no second try until the next
  /// start).
  bool keep_firmware(Micros now);

  /// For the host's tests and simulator: from now on, the flash work of
  /// `NAME`, `SET`, `UPDATE BEGIN` and `UPDATE DATA` takes `duration`, a
  /// pause in which the device sees no edges, sends no ticks, takes `A`
  /// lines, answers a refused `HELLO` at once, a valid one at the end, and
  /// drops other commands (section 4.6). On a board flash work just blocks.
  void simulate_flash_work(Micros duration) { flash_work_ = duration; }

  /// What to send on `conn`, lines with their line ends.
  std::string take_output(ConnId conn);
  /// The TCP and Bluetooth LE connections the device ended since the last
  /// call (a `HELLO` on another connection took over): the port closes
  /// them. They are gone for the device already.
  std::vector<ConnId> take_ended();
  /// What the port must do after sending the output.
  Request take_request();

  /// The active connection, if any.
  std::optional<ConnId> active() const { return active_; }
  /// What the active connection runs over, if any: a port may switch its
  /// other radios off meanwhile (osc/radios.hpp).
  std::optional<Transport> active_transport() const;
  /// The connection over `transport` that has been open longest and is not
  /// active: the one to close when a new one finds no room.
  std::optional<ConnId> oldest_inactive(Transport transport) const;
  /// The connections over `transport` the device has open.
  std::size_t count(Transport transport) const;
  /// With more than `kept` connections over `transport` open (a new one
  /// found no room), the one to close: `oldest_inactive`.
  std::optional<ConnId> to_close(Transport transport, std::size_t kept) const;

  /// `cfg`: the id of the host's configuration in force, or `none`.
  const std::string& cfg() const { return config_.id; }
  /// Whether a host's configuration is in force.
  bool host_operation() const { return host_; }
  /// Whether the own operation has the track power on.
  bool own_power() const { return !host_ && own_on_; }
  const std::string& name() const { return name_; }
  /// The value of a setting in force (for one with `restart`, the one it
  /// had at start), or null if there is no such setting.
  const std::string* setting(std::string_view key) const;

 private:
  /// The host tests reach inside, e.g. to the last event numbers.
  friend struct DeviceTestAccess;

  struct Connection {
    ConnId id;
    Transport transport;
    std::string output;
  };
  struct Input {
    uint8_t pin;
    Pull pull;
    uint32_t debounce_us;
    bool chaos;
    /// The level at which it is a chaos input.
    Level chaos_level;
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
    Level off;
    /// `chaos=0`: chaos inputs leave it alone; the own operation keeps it
    /// off.
    bool lamp;
    /// The level it has.
    Level level;
  };
  struct Config {
    std::vector<Input> inputs;
    std::vector<Output> outputs;
    std::string id = "none";
  };
  struct Event {
    uint32_t seq;
    std::string text;
  };
  struct Answer {
    std::vector<Line> data;
    Line final;
    /// Not done yet: `work_` answers later.
    bool later = false;
  };
  /// A command still being carried out after it was read: an image hashed
  /// for `UPDATE END` in steps of `poll`, or flash work the tests simulate.
  struct Work {
    bool on = false;
    ConnId conn = 0;
    uint32_t number = 0;
    Micros read_at = 0;
    /// `WAIT` sent.
    bool waited = false;
    /// Simulated flash work until `until`, then `answer`.
    bool flash = false;
    Micros until = 0;
    Answer answer;
    /// A valid `HELLO` came meanwhile: the rest of the response is not
    /// sent.
    bool cut = false;
  };
  /// A valid `HELLO` waiting for the command under way.
  struct Hello {
    ConnId conn;
    uint32_t number;
  };
  struct Update {
    bool on = false;
    /// `END` answered `OK`.
    bool sealed = false;
    uint32_t size = 0;
    uint32_t chunk = 0;
    /// Where the next block begins.
    uint32_t next = 0;
    Digest sha{};
    bool hashing = false;
    uint32_t hashed = 0;
    bool read_failed = false;
    Sha256 progress;
  };

  /// `OK` with `fields`, and `ERR <code>`.
  static Answer ok(std::vector<std::string> fields = {});
  static Answer err(const char* code);

  Connection* connection(ConnId conn);
  const Connection* connection(ConnId conn) const;
  /// No connection is active any more.
  void end_active();
  /// What a valid HELLO, BYE and the end of the connection drop: the
  /// configuration collected and an update under way.
  void drop_pending();
  void hello(ConnId conn, const Line& line, Micros now);
  /// Answers a valid HELLO: its connection becomes the active one.
  void greet(ConnId conn, uint32_t number, Micros now);
  Answer hello_answer() const;
  void finish_work(Micros now);
  void send(ConnId conn, uint32_t number, Answer answer);
  void send_wait(ConnId conn, uint32_t number);

  Answer command(ConnId conn, const Line& line, Micros now);
  Answer caps(const Line& line) const;
  Answer pins(const Line& line) const;
  Answer configure(const Line& line, Micros now);
  Answer start(const Line& line, Micros now);
  Answer out(const Line& line);
  Answer io(const Line& line) const;
  Answer bye(const Line& line, Micros now);
  Answer restart(const Line& line);
  Answer set_name(const Line& line);
  Answer list_settings(const Line& line) const;
  Answer set(const Line& line, Micros now);
  Answer update(ConnId conn, const Line& line, Micros now);

  /// Adds the configuration line whose `IN` or `OUT` is field `from` of
  /// `line` to `config`; an error code if it does not fit.
  const char* add_line(Config& config, const Line& line, std::size_t from) const;
  /// The configuration as stored for the own operation.
  static std::string stored_form(const Config& config);
  /// Reads a stored configuration; `false` if it no longer fits.
  bool read_stored(const std::string& text, Config& config) const;
  /// Puts `config` in force over the one before (section 4.3).
  void apply(Config config, Micros now);
  /// Ends host operation: outputs off, the own operation with its stored
  /// configuration and the track power off.
  void end_host_operation(Micros now);
  /// Drives the own operation's outputs as `own_on_` says.
  void drive_own();
  /// A chaos input of the configuration stands at its level.
  bool chaos_standing() const;
  /// Switches every output but lamps (`chaos=0`) off.
  void chaos_off();

  const PinInfo* pin(uint8_t id) const;
  Input* input(uint8_t pin);
  Output* output(uint8_t pin);
  const Output* output(uint8_t pin) const;
  void index_outputs();
  void drive(Output& output, Level level);
  /// Reports the changes of inputs due before `before` (`inclusive`: at it
  /// too), by the time they were due and then by pin.
  void settle(Micros before, bool inclusive, Micros now);
  /// Takes the level every input reads at `now`, as after missed edges.
  void read_inputs_again(Micros now);
  void commit(Input& input, Micros now);
  /// After commits: ends host operation if an action asked for it.
  void after_commits(Micros now);
  /// A pause for flash work is under way (simulated).
  bool pausing() const { return work_.on && work_.flash; }

  void push_event(std::string text, Micros now);
  void buffer_lost(Micros now);
  void send_events();
  void acknowledge(uint32_t seq, Micros now);
  /// A valid line from the host on the active connection: keeps a firmware
  /// on trial once its time has come (section 8), before the line is
  /// carried out.
  void watch_trial(ConnId conn, Micros now);
  /// `Updater::keep`, then `KEPT`; `false`, logged once, if it failed.
  bool keep(Micros now);

  /// Stores `value` under `key`; flash work.
  bool save(std::string_view key, std::string_view value);
  bool save_settings(const std::vector<std::string>& values);
  /// What the port says of `values` (every setting, in order): empty if it
  /// takes them (`SettingsPort::refuse`).
  std::string refusal(const std::vector<std::string>& values) const;
  int setting_index(std::string_view key) const;
  void drop_update();
  /// Hashes the next step of the image; `true` once all is hashed.
  bool hash_step();
  /// The response to `END` once the image is hashed.
  Answer finish_hashing();

  Identity identity_;
  std::vector<PinInfo> pins_;
  Hardware& hardware_;
  Storage& storage_;
  Features features_;
  std::string name_;

  std::vector<Connection> connections_;
  std::optional<ConnId> active_;
  std::vector<ConnId> ended_;
  Request request_ = Request::None;
  Micros last_tick_ = 0;
  /// When a valid HELLO made the active connection active (section 8).
  KeepRule keep_rule_;
  /// `Updater::keep` failed: not tried again until the next start.
  bool keep_failed_ = false;
  /// A valid HELLO came since the start.
  bool greeted_ = false;

  Work work_;
  std::vector<Hello> waiting_;
  /// Simulated flash work (`simulate_flash_work`), 0 for none.
  Micros flash_work_ = 0;
  /// The command being carried out wrote flash.
  bool wrote_flash_ = false;
  /// Flash written since the inputs were last read (with
  /// `Features::flash_misses_edges`): read again at the next round.
  bool flashed_ = false;
  /// While a command is carried out: events wait until its response is out.
  bool answering_ = false;
  /// An action asked to end host operation, once the commits are done.
  bool ending_ = false;

  /// The configuration in force: the host's in host operation, else the
  /// own operation's.
  Config config_;
  bool host_ = false;
  bool own_on_ = false;
  /// The own operation's configuration as stored, empty for none.
  std::string stored_;
  /// Where each pin's output is in `config_.outputs`, −1 for none.
  std::array<int16_t, 129> output_at_;
  std::optional<Config> collecting_;
  /// The error of the first configuration line refused while collecting,
  /// which spoils the collection.
  const char* spoiled_ = nullptr;

  std::deque<Event> buffer_;
  /// Events go out on the active connection from `START` on.
  bool events_on_ = false;
  uint32_t last_seq_ = 0;
  uint32_t acked_ = 0;
  uint32_t sent_upto_ = 0;
  /// Events dropped and not yet reported in a `LOST` event.
  uint32_t lost_ = 0;

  /// Each setting's value stored, and in force.
  std::vector<std::string> values_;
  std::vector<std::string> in_force_;

  Update update_;
};

}  // namespace osc
