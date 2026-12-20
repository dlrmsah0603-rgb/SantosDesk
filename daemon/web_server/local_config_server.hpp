#pragma once

#include "santos/types.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace santos::daemon {

class LocalConfigServer {
public:
    using ConfigChangedCallback = std::function<void(const RuntimeConfig&)>;
    using ActionCallback        = std::function<void(const std::string& action)>;

    LocalConfigServer();
    ~LocalConfigServer();

    LocalConfigServer(const LocalConfigServer&) = delete;
    LocalConfigServer& operator=(const LocalConfigServer&) = delete;

    bool Start(uint32_t port,
               const RuntimeConfig& initialConfig,
               ConfigChangedCallback onConfigChanged,
               ActionCallback onAction);
    void Stop();

    void UpdateTelemetry(const SessionTelemetry& telemetry);
    void UpdateVddStatus(bool installed, bool mounted);
    void UpdateConfig(const RuntimeConfig& config);
    void UpdateDisplays(const std::vector<DisplayTargetInfo>& displays);
    RuntimeConfig GetConfig() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace santos::daemon
