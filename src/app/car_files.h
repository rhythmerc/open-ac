#pragma once
// A car's folder (content/cars/<name>): which of its models is which, and its skins' pictures.

#include "openac/base/types.h"
#include "openac/formats/ac/car_lods.h"

#include <map>
#include <string>
#include <vector>

namespace openac::app {

// A path's last name, without any '/' at its end.
std::string base_name(std::string path);

// The car's detail levels with their files' paths, nearest first: as its data's lods.ini has them (those whose file is
// there), else its one model at any distance. Empty without a model.
std::vector<ac::CarLod> car_levels(const std::string& folder, const std::map<std::string, std::string>* data);
// The nearest level's model; "" without one.
std::string car_model_file(const std::string& folder, const std::map<std::string, std::string>* data);

// A skin folder's pictures by lower-case file name. `skin` empty: the first by name, in `chosen`.
std::map<std::string, Bytes> skin_pictures(const std::string& car, std::string skin, std::string& chosen);

} // namespace openac::app
