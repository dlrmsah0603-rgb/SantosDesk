#pragma once

#include "santos/types.hpp"

#include <string>
#include <vector>

namespace santos::daemon {

class MonitorEnumerator {
public:
    static std::vector<DisplayTargetInfo> EnumerateOutputs();

    // Priority:
    //   0. Explicitly selected monitor (if preferredMonitorName is non-empty and connected)
    //   1. Virtual monitor (if preferVirtual || requireVirtual)
    //   2. Non-primary physical monitor (secondary display, unless requireVirtual)
    //   3. Primary monitor (only if allowFallback == true && !requireVirtual)
    static bool ResolveTargetDisplay(bool preferVirtual,
                                     bool allowFallback,
                                     bool requireVirtual,
                                     DisplayTargetInfo& outTarget,
                                     std::string& outError,
                                     const std::string& preferredMonitorName = {});
};

} // namespace santos::daemon
