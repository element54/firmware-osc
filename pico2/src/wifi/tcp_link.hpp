// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP on TCP port 7350, on core 0: one connection at a time, a new one
// replaces the old. Lines go to the device on core 1, its output comes
// back through the channels (channels.hpp).

#pragma once

namespace osc {

void start_tcp();

/// Accepts, reads and sends; call often.
void tcp_step();

}  // namespace osc
