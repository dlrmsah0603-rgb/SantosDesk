#pragma once

#include "vdd/ivirtual_display_driver.hpp"

#include <windows.h>
#include <string>

namespace santos::daemon {

// Controller for MikeTheTech Virtual-Display-Driver (MttVDD / IDD).
// Also probes common IddSampleDriver display devices cleanly.
class MttVddController final : public IVirtualDisplayDriver {
public:
    MttVddController();
    ~MttVddController() override = default;

    const char* GetDriverName() const noexcept override { return "MttVDD (Virtual-Display-Driver)"; }
    bool        IsDriverInstalled() const override;
    bool        IsMounted() const override;

    bool Mount(uint32_t width, uint32_t height, uint32_t refreshHz, std::string& outError) override;
    bool Unmount(std::string& outError) override;

private:
    bool FindVddDeviceInstance(std::wstring& outInstanceId, bool& outIsEnabled) const;
    bool WriteModeConfigIfPresent(uint32_t width, uint32_t height, uint32_t refreshHz) const;

    mutable bool cachedInstalled_ = false;
    bool         mountedByUs_     = false;
};

} // namespace santos::daemon
