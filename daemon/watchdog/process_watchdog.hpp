#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace santos::daemon {

class ProcessWatchdog {
public:
    using RecoveryCallback = std::function<void(const std::string& reason)>;

    ProcessWatchdog();
    ~ProcessWatchdog();

    ProcessWatchdog(const ProcessWatchdog&) = delete;
    ProcessWatchdog& operator=(const ProcessWatchdog&) = delete;

    void Start(RecoveryCallback onRecovery);
    void Stop();

    void RegisterTarget(DWORD pid, const std::string& processName);
    void ClearTarget();
    void NotifyClientDisconnected();

private:
    void ThreadMain();

    std::mutex       mutex_;
    std::atomic<bool> running_{false};
    HANDLE           stopEvent_    = nullptr;
    HANDLE           updateEvent_  = nullptr;
    HANDLE           targetHandle_ = nullptr;
    DWORD            targetPid_    = 0;
    std::string      targetName_;
    RecoveryCallback onRecovery_;
    std::thread      worker_;
};

} // namespace santos::daemon
