#pragma once

#include "santos/ipc_protocol.hpp"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace santos::core {

class IpcClient {
public:
    using PushHandler = std::function<void(const IpcEnvelope&)>;

    IpcClient() = default;
    ~IpcClient();

    IpcClient(const IpcClient&) = delete;
    IpcClient& operator=(const IpcClient&) = delete;

    bool Connect(const char* adapterId, PushHandler onPush);
    void Disconnect();
    bool IsConnected() const noexcept { return connected_.load(); }

    bool SendFireAndForget(IpcMessageType type, const nlohmann::json& payload);
    bool SendAndWait(IpcMessageType type,
                     const nlohmann::json& payload,
                     IpcEnvelope& outResponse,
                     uint32_t timeoutMs = 4000);

private:
    void ReaderThreadMain();

    std::atomic<bool>   connected_{false};
    std::atomic<bool>   stopping_{false};
    std::atomic<uint64_t> nextSeq_{1};
    HANDLE              pipe_ = INVALID_HANDLE_VALUE;
    std::mutex          writeMutex_;
    std::thread         reader_;

    PushHandler onPush_;

    std::mutex                                     pendingMutex_;
    std::condition_variable                        pendingCv_;
    std::unordered_map<uint64_t, IpcEnvelope>      pendingResponses_;
};

} // namespace santos::core
