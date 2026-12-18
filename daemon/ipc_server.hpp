#pragma once

#include "santos/ipc_protocol.hpp"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace santos::daemon {

class IpcServer {
public:
    using MessageHandler    = std::function<void(const IpcEnvelope&)>;
    using DisconnectHandler = std::function<void()>;

    IpcServer() = default;
    ~IpcServer();

    IpcServer(const IpcServer&) = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    void Start(MessageHandler onMessage, DisconnectHandler onDisconnect);
    void Stop();

    bool SendToClient(const IpcEnvelope& env);
    bool HasClient() const noexcept { return activePipe_.load() != INVALID_HANDLE_VALUE; }

private:
    void ServerThreadMain();

    std::atomic<bool>   running_{false};
    std::atomic<HANDLE> activePipe_{INVALID_HANDLE_VALUE};
    std::mutex          writeMutex_;
    MessageHandler      onMessage_;
    DisconnectHandler   onDisconnect_;
    std::thread         worker_;
};

} // namespace santos::daemon
