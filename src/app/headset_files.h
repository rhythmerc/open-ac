#pragma once
// open-ac's files on a Quest on the cable, for a check from the command line (docs/HEADSET_TRANSFER.md):
//
//   open-ac --headset-files                          what is there: its room, the app, the base files, cars and tracks
//   open-ac --headset-files --send-car <folder>      one car sent (--send-track <folder>, --send-base <install folder>)
//
// Through KDE's own MTP service (openac/transfer/kmtp_device.h): a desktop without it finds no headset yet.

namespace openac::app {

int headset_files(int argc, char** argv);

} // namespace openac::app
