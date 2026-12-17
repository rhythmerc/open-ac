#pragma once
// What the PC's side of sending to the headset saw and did, kept in a file for a player to send back when sending does
// not work (docs/HEADSET_TRANSFER.md "When it does not work"): headset-log.txt in the user data folder
// (%APPDATA%\open-ac on Windows), each line with its time. Kept small: past 1 MB it starts again, the old one kept
// beside it as headset-log.old.txt.

#include <string>

namespace openac::transfer {

// A line in the file (and on stderr). From any thread.
void log_line(const std::string& line);

// The file's path; "" with no user data folder.
std::string log_file();

} // namespace openac::transfer
