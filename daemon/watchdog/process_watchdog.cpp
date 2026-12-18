#include "watchdog/process_watchdog.hpp"
#include "santos/logger.hpp"

namespace santos::daemon {

ProcessWatchdog::ProcessWatchdog() {
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    updateEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

ProcessWatchdog::~ProcessWatchdog() {
    Stop();
    if (targetHandle_) {
        CloseHandle(targetHandle_);
        targetHandle_ = nullptr;
    }
    if (stopEvent_) {
        CloseHandle(stopEvent_);
        stopEvent_ = nullptr;
    }
    if (updateEvent_) {
        CloseHandle(updateEvent_);
        updateEvent_ = nullptr;
    }
}

void ProcessWatchdog::Start(RecoveryCallback onRecovery) {
    if (running_.exchange(true)) return;
    onRecovery_ = std::move(onRecovery);
    ResetEvent(stopEvent_);
    worker_ = std::thread(&ProcessWatchdog::ThreadMain, this);
}

void ProcessWatchdog::Stop() {
    if (!running_.exchange(false)) return;
    if (stopEvent_) SetEvent(stopEvent_);
    if (worker_.joinable()) worker_.join();
}

void ProcessWatchdog::RegisterTarget(DWORD pid, const std::string& processName) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (targetHandle_) {
        CloseHandle(targetHandle_);
        targetHandle_ = nullptr;
    }

    targetPid_ = pid;
    targetName_ = processName;

    if (pid != 0) {
        targetHandle_ = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (targetHandle_) {
            SANTOS_LOG_INFO("[Watchdog] Monitoring target PID=%lu (%s)",
                            static_cast<unsigned long>(pid), processName.c_str());
        } else {
            SANTOS_LOG_WARN("[Watchdog] Failed to open PID=%lu (%s), err=%lu",
                            static_cast<unsigned long>(pid), processName.c_str(), GetLastError());
        }
    }
    SetEvent(updateEvent_);
}

void ProcessWatchdog::ClearTarget() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (targetHandle_) {
        CloseHandle(targetHandle_);
        targetHandle_ = nullptr;
    }
    targetPid_ = 0;
    targetName_.clear();
    SetEvent(updateEvent_);
}

void ProcessWatchdog::NotifyClientDisconnected() {
    std::string reason;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (targetPid_ == 0 && !targetHandle_) {
            return;
        }
        reason = "IPC client disconnected unexpectedly (" + targetName_ + ")";
        if (targetHandle_) {
            CloseHandle(targetHandle_);
            targetHandle_ = nullptr;
        }
        targetPid_ = 0;
        targetName_.clear();
        SetEvent(updateEvent_);
    }

    SANTOS_LOG_WARN("[Watchdog] %s -> triggering safety recovery", reason.c_str());
    ClipCursor(nullptr);
    if (onRecovery_) {
        onRecovery_(reason);
    }
}

void ProcessWatchdog::ThreadMain() {
    while (running_.load()) {
        HANDLE localTarget = nullptr;
        DWORD localPid = 0;
        std::string localName;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (targetHandle_) {
                DuplicateHandle(GetCurrentProcess(), targetHandle_,
                                GetCurrentProcess(), &localTarget,
                                0, FALSE, DUPLICATE_SAME_ACCESS);
                localPid = targetPid_;
                localName = targetName_;
            }
        }

        if (localTarget) {
            HANDLE handles[3] = {stopEvent_, updateEvent_, localTarget};
            const DWORD res = WaitForMultipleObjects(3, handles, FALSE, INFINITE);
            CloseHandle(localTarget);

            if (res == WAIT_OBJECT_0) {
                break;
            }
            if (res == WAIT_OBJECT_0 + 2) {
                // Target process exited or crashed
                std::string reason = "Target process exited/crashed: " + localName +
                                     " (PID=" + std::to_string(localPid) + ")";
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (targetPid_ == localPid) {
                        if (targetHandle_) {
                            CloseHandle(targetHandle_);
                            targetHandle_ = nullptr;
                        }
                        targetPid_ = 0;
                        targetName_.clear();
                    }
                }
                SANTOS_LOG_WARN("[Watchdog] %s -> restoring ClipCursor and unmounting VDD", reason.c_str());
                ClipCursor(nullptr);
                if (onRecovery_) {
                    onRecovery_(reason);
                }
            }
        } else {
            HANDLE handles[2] = {stopEvent_, updateEvent_};
            const DWORD res = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
            if (res == WAIT_OBJECT_0) {
                break;
            }
        }
    }
}

} // namespace santos::daemon
