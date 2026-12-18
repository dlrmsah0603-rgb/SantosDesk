#include "ipc_server.hpp"
#include "santos/logger.hpp"

namespace santos::daemon {

IpcServer::~IpcServer() {
    Stop();
}

void IpcServer::Start(MessageHandler onMessage, DisconnectHandler onDisconnect) {
    if (running_.exchange(true)) return;
    onMessage_ = std::move(onMessage);
    onDisconnect_ = std::move(onDisconnect);
    worker_ = std::thread(&IpcServer::ServerThreadMain, this);
}

void IpcServer::Stop() {
    if (!running_.exchange(false)) return;

    // Wake blocking ConnectNamedPipe cleanly by touching the pipe once
    HANDLE dummy = CreateFileW(kIpcPipeName, GENERIC_READ | GENERIC_WRITE, 0,
                               nullptr, OPEN_EXISTING, 0, nullptr);
    if (dummy != INVALID_HANDLE_VALUE) {
        CloseHandle(dummy);
    }

    HANDLE pipe = activePipe_.exchange(INVALID_HANDLE_VALUE);
    if (pipe != INVALID_HANDLE_VALUE) {
        CancelIoEx(pipe, nullptr);
        CloseHandle(pipe);
    }

    if (worker_.joinable()) {
        worker_.join();
    }
}

bool IpcServer::SendToClient(const IpcEnvelope& env) {
    std::lock_guard<std::mutex> lock(writeMutex_);
    HANDLE pipe = activePipe_.load();
    if (pipe == INVALID_HANDLE_VALUE) {
        return false;
    }
    return WriteFramedMessage(pipe, env);
}

void IpcServer::ServerThreadMain() {
    SANTOS_LOG_INFO("[IPC] Server listening on \\\\.\\pipe\\SantosDesk_IPC");

    while (running_.load()) {
        HANDLE pipe = CreateNamedPipeW(
            kIpcPipeName,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            1,
            kIpcMaxFrameBytes,
            kIpcMaxFrameBytes,
            0,
            nullptr);

        if (pipe == INVALID_HANDLE_VALUE) {
            SANTOS_LOG_ERR("[IPC] CreateNamedPipeW failed, err=%lu", GetLastError());
            Sleep(500);
            continue;
        }

        const BOOL connected = ConnectNamedPipe(pipe, nullptr)
            ? TRUE
            : (GetLastError() == ERROR_PIPE_CONNECTED);

        if (!running_.load()) {
            CloseHandle(pipe);
            break;
        }

        if (!connected) {
            CloseHandle(pipe);
            continue;
        }

        SANTOS_LOG_INFO("[IPC] Client connected");
        activePipe_.store(pipe);

        while (running_.load()) {
            IpcEnvelope env{};
            if (!ReadFramedMessage(pipe, env)) {
                break;
            }
            if (onMessage_) {
                onMessage_(env);
            }
        }

        {
            std::lock_guard<std::mutex> lock(writeMutex_);
            if (activePipe_.load() == pipe) {
                activePipe_.store(INVALID_HANDLE_VALUE);
                DisconnectNamedPipe(pipe);
                CloseHandle(pipe);
            }
        }

        SANTOS_LOG_INFO("[IPC] Client disconnected");
        if (onDisconnect_) {
            onDisconnect_();
        }
    }
}

} // namespace santos::daemon
