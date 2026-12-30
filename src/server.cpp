#include "server.hpp"

#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <string>
#include <system_error>

#include "protocol.hpp"

namespace {

constexpr double kAlertTemperature = 90.0;
constexpr std::size_t kMaxLine = 256;

[[noreturn]] void fail(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

// The timeout lets threads notice a stop request. EINTR counts as "not ready".
bool readable(int fd) {
    pollfd p{fd, POLLIN, 0};
    return ::poll(&p, 1, 100) > 0;
}

// False if the peer is gone or has stopped reading (send timeout).
bool sendAll(int fd, const std::string& text) {
    std::size_t sent = 0;
    while (sent < text.size()) {
        const ssize_t n = ::send(fd, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

}  // namespace

Server::Server(ServerConfig config) : config_(config) {
    if (config_.workers < 1) throw std::invalid_argument("workers must be >= 1");

    listener_ = Socket(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0));
    if (!listener_.valid()) fail("socket");
    const int yes = 1;
    if (::setsockopt(listener_.fd(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes) < 0)
        fail("setsockopt");

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(config_.port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    auto* raw = reinterpret_cast<sockaddr*>(&address);
    socklen_t length = sizeof address;
    if (::bind(listener_.fd(), raw, length) < 0) fail("bind");
    if (::listen(listener_.fd(), SOMAXCONN) < 0) fail("listen");
    if (::getsockname(listener_.fd(), raw, &length) < 0) fail("getsockname");
    port_ = ntohs(address.sin_port);

    try {
        for (int i = 0; i < config_.workers; ++i) workers_.emplace_back([this] { alertLoop(); });
        acceptor_ = std::jthread([this](std::stop_token token) { acceptLoop(token); });
    } catch (...) {
        alerts_.close();  // otherwise joining the workers would hang
        throw;
    }
}

Server::~Server() { stop(); }

// Order: stop accepting, stop producers, drain the queue, stop workers.
void Server::stop() {
    acceptor_.request_stop();
    if (acceptor_.joinable()) acceptor_.join();
    for (auto& c : clients_) c.thread.request_stop();
    clients_.clear();  // jthread joins
    alerts_.close();
    workers_.clear();
}

void Server::acceptLoop(std::stop_token token) {
    while (!token.stop_requested()) {
        clients_.remove_if([](const Client& c) { return c.done.load(); });
        if (!readable(listener_.fd())) continue;

        Socket client(::accept(listener_.fd(), nullptr, nullptr));
        if (!client.valid()) {
            // Out of descriptors: back off instead of spinning.
            if (errno == EMFILE || errno == ENFILE)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if (clients_.size() >= config_.maxClients) continue;  // destructor closes it

        const timeval timeout{1, 0};
        const int yes = 1;
        if (::setsockopt(client.fd(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) < 0)
            continue;
        ::setsockopt(client.fd(), IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);

        Client& c = clients_.emplace_back();
        try {
            c.thread = std::jthread(
                [this, &c](std::stop_token t, Socket s) {
                    serve(t, std::move(s));
                    c.done = true;
                },
                std::move(client));
        } catch (const std::system_error& e) {
            std::fprintf(stderr, "cannot start client thread: %s\n", e.what());
            clients_.pop_back();
        }
    }
}

void Server::serve(std::stop_token token, Socket client) {
    std::string buffer;
    char chunk[512];
    while (!token.stop_requested()) {
        if (!readable(client.fd())) continue;
        const ssize_t n = ::recv(client.fd(), chunk, sizeof chunk, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n <= 0) return;
        buffer.append(chunk, static_cast<std::size_t>(n));

        // TCP is a byte stream: one recv may hold half a line or many lines.
        std::size_t end;
        while (!token.stop_requested() && (end = buffer.find('\n')) != std::string::npos) {
            if (end > kMaxLine) return;
            const auto command = parseCommand(buffer.substr(0, end));
            buffer.erase(0, end + 1);

            std::string answer;
            if (!command) {
                answer = "ERROR\n";
            } else if (command->type == CommandType::Data) {
                const Reading r{command->machine, command->temperature, ++sequence_};
                store_.update(r);  // immediately visible to the next GET
                if (r.temperature > kAlertTemperature) alerts_.push(r);
            } else if (const auto value = store_.latest(command->machine)) {
                answer = "OK " + std::to_string(*value) + "\n";
            } else {
                answer = "NOT_FOUND\n";
            }
            if (!answer.empty() && !sendAll(client.fd(), answer)) return;
        }
        if (buffer.size() > kMaxLine) return;  // drop misbehaving clients
    }
}

void Server::alertLoop() {
    while (const auto r = alerts_.pop()) {
        std::printf("ALERT machine %d: %.1f\n", r->machine, r->temperature);
        std::fflush(stdout);
    }
}
