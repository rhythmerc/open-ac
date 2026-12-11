#pragma once
// Assetto Corsa's files from Steam, for a check from the command line (docs/STEAM.md):
//
//   open-ac --steam login [--qr-png <file>]     a QR code to scan with the Steam phone app; the login it gives kept
//   open-ac --steam list                        the game's depots, which the account owns, and the cars and tracks in each
//   open-ac --steam fetch <path> --out <folder> [--compare <install folder>]
//                                               the depot files under <path> (content/cars/<car>, ...) downloaded,
//                                               each checked against its manifest's SHA-1, and compared with an install
//   open-ac --steam logout                      the kept login forgotten
//
// --app <id>: another app than Assetto Corsa (244210).

namespace openac::app {

int steam_cli(int argc, char** argv);

} // namespace openac::app
