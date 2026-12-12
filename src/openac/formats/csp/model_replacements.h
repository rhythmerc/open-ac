#pragma once
// Custom Shaders Patch's model replacements (`[MODEL_REPLACEMENT_...]`, docs/formats/csp.md "Model replacements"): a
// track's model with meshes and nodes hidden, and models inserted beside it (light poles, signs: docs/CSP_CONFIGS.md,
// a track's extras). From CSP's wiki page "General – Model replacements".

#include "openac/formats/csp/csp_ini.h"

#include <string>
#include <string_view>
#include <vector>

namespace openac::csp {

struct ModelReplacement {
    std::string file;              // the model it works with ("" : any)
    std::vector<std::string> hide; // meshes or nodes to hide (patterns: name_matches)
    std::string insert;            // a model to insert, beside the config ("" : none)
    std::string after;             // INSERT_AFTER (or INSERT_IN): the node it goes in beside
};

// The file's replacements (ACTIVE=0 ones left out), with a note for each part not read.
std::vector<ModelReplacement> read_model_replacements(const Ini& ini, std::vector<std::string>& notes);

// Whether HIDE may hide a node of this name: never one whose name starts with "AC_" or a digit or holds "WALL" (CSP's
// wiki: so that it cannot be used to cheat).
bool hideable(std::string_view node);

} // namespace openac::csp
