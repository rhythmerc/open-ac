#pragma once
// Two machines linked as multiplayer will link them (docs/MULTIPLAYER.md, milestone 0): the engine's net::Node, its
// reliable and unreliable channels and the session clock, between two processes or two machines:
//
//   open-ac --net-check host [--port <n>] [--seconds <s>]          waits for guests (any number), answers them
//   open-ac --net-check connect <address[:port]> [--seconds <s>]   links to a host, its clock synced to the host's
//       [--secret <text>]                                         both sides' (a lobby's secret; "net-check")
//       [--loss <0..1>] [--latency <ms>] [--jitter <ms>]           a worse network, simulated on what this side sends
//
// Each side sends a car's state (70 bytes, unreliable, stamped with the session time) 30 times a second and a numbered
// reliable message 5 times a second; every 2 s it prints each link's round trip, loss, the clock and what came: the
// states' age (now less their stamp: the one-way time, when the clocks agree) and whether the reliable ones came in
// order. The guest exits after --seconds (10 by default) with 0 if its link held and every reliable message came in
// order; the host runs until --seconds (0: until stopped).
//
// Not a drive: no window.

namespace openac::app {

int net_check_cli(int argc, char** argv);

} // namespace openac::app
