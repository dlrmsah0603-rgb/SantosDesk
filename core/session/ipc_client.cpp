#include "santos/core/ipc_client.hpp"
#include "santos/logger.hpp"

#include <filesystem>

namespace santos::core {

IpcClient::~IpcClient() {
    Disconnect();
}

bool IpcClient::Connect(const char* adapterId, PushHandler onPush) {
    Disconnect();

    onPush_ = std::move(onPush);
    HANDLE hPipe = CreateFileW(
        kIpcPipeName,
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED,
        nullptr);

    if (hPipe == INVALID_HANDLE_VALUE) {
        return false;
    }

    pipe_ = hPipe;
    stopping_.store(false);
    connected_.store(true);

    reader_ = std::thread(&IpcClient::ReaderThreadMain, this);

    // Register current process with Daemon watchdog
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::string procName = std::filesystem::path(exePath).filename().string();

    SendFireAndForget(IpcMessageType::RegisterClient, {
        {"pid", static_cast<uint32_t>(GetCurrentProcessId())},
        {"processName", procName},
        {"adapterId", adapterId ? adapterId : "unknown"}
    });

    SANTOS_LOG_INFO("[IPC Client] Connected to SantosDesk.Daemon (PID=%lu)", GetCurrentProcessId());
    return true;
}

void IpcClient::Disconnect() {
    stopping_.store(true);
    connected_.store(false);

    HANDLE pipe = INVALID_HANDLE_VALUE;
    {
        std::lock_guard<std::mutex> lock(writeMutex_);
        pipe = pipe_;
        pipe_ = INVALID_HANDLE_VALUE;
    }
    if (pipe != INVALID_HANDLE_VALUE) {
        CancelIoEx(pipe, nullptr);
        CloseHandle(pipe);
    }

    if (reader_.joinable()) {
        reader_.join();
    }

    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        pendingResponses_.clear();
    }
    pendingCv_.notify_all();
}

bool IpcClient::SendFireAndForget(IpcMessageType type, const nlohmann::json& payload) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    if (pipe_ == INVALID_HANDLE_VALUE || !connected_.load()) {
        return false;
    }
    IpcEnvelope env{};
    env.type = type;
    env.seq = nextSeq_.fetch_add(1);
    env.payload = payload;
    return WriteFramedMessage(pipe_, env);
}

bool IpcClient::SendAndWait(IpcMessageType type,
                            const nlohmann::json& payload,
                            IpcEnvelope& outResponse,
                            uint32_t timeoutMs) {
    const uint64_t seq = nextSeq_.fetch_add(1);
    {
        std::lock_guard<std::mutex> lock(writeMutex_);
        if (pipe_ == INVALID_HANDLE_VALUE || !connected_.load()) {
            return false;
        }
        IpcEnvelope env{};
        env.type = type;
        env.seq = seq;
        env.payload = payload;
        if (!WriteFramedMessage(pipe_, env)) {
            return false;
        }
    }

    std::unique_lock<std::mutex> lock(pendingMutex_);
    const bool ready = pendingCv_.wait_for(
        lock, std::chrono::milliseconds(timeoutMs),
        [&]() {
            return pendingResponses_.find(seq) != pendingResponses_.end() || !connected_.load();
        });
    if (!ready) {
        return false;
    }
    auto it = pendingResponses_.find(seq);
    if (it == pendingResponses_.end()) {
        return false;
    }
    outResponse = std::move(it->second);
    pendingResponses_.erase(it);
    return true;
}

void IpcClient::ReaderThreadMain() {
    while (!stopping_.load() && connected_.load()) {
        IpcEnvelope env{};
        if (!ReadFramedMessage(pipe_, env)) {
            break;
        }

        if (env.type == IpcMessageType::MountDisplayResponse ||
            env.type == IpcMessageType::UnmountDisplayResponse ||
            env.type == IpcMessageType::Heartbeat) {
            {
                std::lock_guard<std::mutex> lock(pendingMutex_);
                pendingResponses_[env.seq] = std::move(env);
            }
            pendingCv_.notify_all();
        } else if (onPush_) {
            onPush_(env);
        }
    }

    connected_.store(false);
    pendingCv_.notify_all();
}

} // namespace santos::core
