#pragma once

#include "santos/types.hpp"

#include <string>
#include <vector>

namespace santos::daemon {

class MonitorEnumerator {
public:
    static std::vector<DisplayTargetInfo> EnumerateOutputs();

    // Priority:
    //   1. Virtual monitor (if preferVirtual)
    //   2. Non-primary physical monitor (secondary display)
    //   3. Primary monitor (only if allowFallback == true)
    static bool ResolveTargetDisplay(bool preferVirtual,
                                     bool allowFallback,
                                     DisplayTargetInfo& outTarget,
                                     std::string& outError);
};

} // namespace santos::daemon
