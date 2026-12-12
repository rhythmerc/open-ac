#include "openac/formats/csp/model_replacements.h"

#include <cctype>

namespace openac::csp {

std::vector<ModelReplacement> read_model_replacements(const Ini& ini, std::vector<std::string>& notes) {
    std::vector<ModelReplacement> out;
    int moved = 0, many = 0;
    for (const Section* s : ini.starting("MODEL_REPLACEMENT_")) {
        if (s->number("ACTIVE").value_or(1) == 0) continue;
        ModelReplacement r;
        r.file = s->get("FILE").value_or("");
        r.hide = s->list("HIDE");
        r.insert = s->get("INSERT").value_or("");
        r.after = s->get("INSERT_AFTER").value_or(s->get("INSERT_IN").value_or(""));
        for (const char* k : {"OFFSET", "ROTATION", "SCALE"}) moved += s->get(k).has_value();
        for (const char* k : {"MULTIPLE", "MERGE", "SKINS"}) many += s->get(k).has_value();
        if (!r.insert.empty() || !r.hide.empty()) out.push_back(std::move(r));
    }
    if (moved > 0) notes.push_back("model replacements: OFFSET, ROTATION and SCALE not read (" + std::to_string(moved) + ")");
    if (many > 0) notes.push_back("model replacements: MULTIPLE, MERGE and SKINS not read (" + std::to_string(many) + ")");
    return out;
}

bool hideable(std::string_view node) {
    if (node.empty() || std::isdigit(static_cast<unsigned char>(node[0]))) return false;
    std::string up(node);
    for (char& c : up) c = char(std::toupper(static_cast<unsigned char>(c)));
    return up.rfind("AC_", 0) != 0 && up.find("WALL") == std::string::npos;
}

} // namespace openac::csp
