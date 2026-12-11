// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP on TCP port 7350, on core 0. The device keeps two connections at
// once (section 3 of the specification); a third is taken too, and core 1
// then closes the oldest one that is not active (osc::Device::
// oldest_inactive). Each connection has a number of its own
// (channels.hpp): lines go to the device on core 1 with it, its output
// comes back with it, and so do the connections it ends.

#pragma once

#include "osc/device.hpp"

namespace osc {

void start_tcp();

/// Accepts, reads and sends; call often.
void tcp_step();

/// Closes the connection `conn`, if it is still open.
void tcp_close(osc::ConnId conn);

/// Closes every connection.
void tcp_close_all();

}  // namespace osc
