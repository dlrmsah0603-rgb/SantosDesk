#pragma once

#include <cstdint>
#include <string>

namespace santos::daemon {

class IVirtualDisplayDriver {
public:
    virtual ~IVirtualDisplayDriver() = default;

    virtual const char* GetDriverName() const noexcept = 0;
    virtual bool        IsDriverInstalled() const = 0;
    virtual bool        IsMounted() const = 0;

    // Configures target mode/EDID and enables the virtual display adapter.
    virtual bool Mount(uint32_t width, uint32_t height, uint32_t refreshHz, std::string& outError) = 0;

    // Disables/unmounts the virtual display adapter.
    virtual bool Unmount(std::string& outError) = 0;
};

} // namespace santos::daemon
