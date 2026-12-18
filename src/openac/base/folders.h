#pragma once
// Whole folders removed and put in place, on the disk or in a picked folder on the headset (base/file.h's paths).

#include <string>

namespace openac {

// A folder and everything in it.
void remove_tree(const std::string& path);

// `part` renamed to `final_folder`; one already there renamed out of the way first and removed after (a rename never
// overwrites a folder). False, and `error`, with what was there back where it was.
bool put_in_place(const std::string& part, const std::string& final_folder, std::string& error);

} // namespace openac
