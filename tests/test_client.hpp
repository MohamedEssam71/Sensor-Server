#pragma once
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cstdint>
#include <stdexcept>
#include <string>

#include "socket.hpp"

// Minimal blocking client, shared by the tests and the benchmark.
class TestClient {
public:
    explicit TestClient(std::uint16_t port) : socket_(::socket(AF_INET, SOCK_STREAM, 0)) {
        const timeval timeout{5, 0};
        ::setsockopt(socket_.fd(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        ::setsockopt(socket_.fd(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::connect(socket_.fd(), reinterpret_cast<sockaddr*>(&a), sizeof a) < 0)
            throw std::runtime_error("connect failed");
    }
    bool send(const std::string& text) {
        return ::send(socket_.fd(), text.data(), text.size(), MSG_NOSIGNAL) ==
               static_cast<ssize_t>(text.size());
    }
    std::string line() {  // empty on close or timeout
        std::size_t end;
        while ((end = buffer_.find('\n')) == std::string::npos) {
            char chunk[256];
            const ssize_t n = ::recv(socket_.fd(), chunk, sizeof chunk, 0);
            if (n <= 0) return "";
            buffer_.append(chunk, static_cast<std::size_t>(n));
        }
        std::string result = buffer_.substr(0, end);
        buffer_.erase(0, end + 1);
        return result;
    }

private:
    Socket socket_;
    std::string buffer_;
};
