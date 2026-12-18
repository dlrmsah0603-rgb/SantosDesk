#pragma once

#include <string>

namespace santos::gta5e {

// Single-player offline safety guard (-nobattleye required).
// Immediately triggers unload if BattlEye or an online session is detected.
class AntiCheatGuard {
public:
    static bool HasNoBattlEyeArg();
    static bool IsBattlEyeModuleOrProcessPresent(std::string& outDetail);
    static bool IsOnlineSessionActive();

    // Returns true if the .asi must immediately abort initialization and unload.
    static bool ShouldAbortAndUnload(std::string& outReason);
};

} // namespace santos::gta5e
