#pragma once

#include <string>
#include <vector>

// Honest sUNC bookkeeping. The reference list is the 81 functions published on
// docs.sunc.io (80 global names plus game:HttpGet). Nothing here runs the
// official test: it reports which documented names the live global table of the
// attached core actually exposes, so the Environment panel can say how far the
// table is from the list without claiming "sUNC passed".
namespace cae::sunc {

const std::vector<std::string>& names();

struct Coverage {
    int present = 0;
    int total = 0;
    std::vector<std::string> missing;
};

// `available` is the probed list the core sends (names found in its global table).
Coverage coverage(const std::vector<std::string>& available);

// One panel line, e.g. "sUNC: 58 of 81 documented names present · official test
// must run in Roblox (r.sunc.io); not run here".
std::string line(const Coverage& coverage);

} // namespace cae::sunc
