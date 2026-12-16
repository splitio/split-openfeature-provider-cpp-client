#include "mock_server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>

namespace split::client_side::test {
namespace {

void Close(int socket) {
    if (socket >= 0) ::close(socket);
}

bool ReadRequest(int socket, Request& request) {
    std::string data;
    char buffer[4096];
    const std::string header_end = "\r\n\r\n";
    std::size_t headers = std::string::npos;
    while ((headers = data.find(header_end)) == std::string::npos) {
        const ssize_t count = ::recv(socket, buffer, sizeof(buffer), 0);
        if (count <= 0) return false;
        data.append(buffer, static_cast<std::size_t>(count));
        if (data.size() > 1024 * 1024) return false;
    }
    const std::size_t first_space = data.find(' ');
    const std::size_t second_space = data.find(' ', first_space + 1);
    if (first_space == std::string::npos || second_space == std::string::npos) return false;
    request.method = data.substr(0, first_space);
    request.target = data.substr(first_space + 1, second_space - first_space - 1);

    std::size_t content_length = 0;
    const std::string length_header = "Content-Length: ";
    const std::size_t length_position = data.find(length_header);
    if (length_position != std::string::npos && length_position < headers) {
        const std::size_t start = length_position + length_header.size();
        content_length = std::stoul(data.substr(start, data.find("\r\n", start) - start));
    }
    const std::size_t body_start = headers + header_end.size();
    while (data.size() < body_start + content_length) {
        const ssize_t count = ::recv(socket, buffer, sizeof(buffer), 0);
        if (count <= 0) return false;
        data.append(buffer, static_cast<std::size_t>(count));
    }
    request.body = data.substr(body_start, content_length);
    return true;
}

void SendResponse(int socket, const Response& response) {
    const std::string reason = response.status == 200 ? "OK" : "Not Found";
    const std::string headers =
        "HTTP/1.1 " + std::to_string(response.status) + " " + reason +
        "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(response.body.size()) +
        "\r\nConnection: close\r\n\r\n";
    const std::string message = headers + response.body;
    std::size_t sent = 0;
    while (sent < message.size()) {
        const ssize_t count = ::send(socket, message.data() + sent, message.size() - sent, MSG_NOSIGNAL);
        if (count <= 0) return;
        sent += static_cast<std::size_t>(count);
    }
}

}  // namespace

MockServer::MockServer(Handler handler) : handler_(std::move(handler)) {
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listener_ < 0) throw std::runtime_error("socket failed");
    int reuse = 1;
    ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    if (::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        ::listen(listener_, 16) != 0) {
        Close(listener_);
        throw std::runtime_error("listen failed");
    }
    socklen_t size = sizeof(address);
    if (::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size) != 0) {
        Close(listener_);
        throw std::runtime_error("getsockname failed");
    }
    port_ = ntohs(address.sin_port);
    thread_ = std::thread(&MockServer::Run, this);
}

MockServer::~MockServer() { Stop(); }

std::string MockServer::Url() const { return "http://127.0.0.1:" + std::to_string(port_); }

std::vector<Request> MockServer::Requests() {
    std::lock_guard<std::mutex> lock(mutex_);
    return requests_;
}

void MockServer::Run() {
    while (!stopping_) {
        fd_set readers;
        FD_ZERO(&readers);
        FD_SET(listener_, &readers);
        timeval timeout{0, 100000};
        const int selected = ::select(listener_ + 1, &readers, nullptr, nullptr, &timeout);
        if (selected <= 0) continue;
        const int socket = ::accept(listener_, nullptr, nullptr);
        if (socket < 0) continue;
        Request request;
        if (ReadRequest(socket, request)) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                requests_.push_back(request);
            }
            Response response = handler_(request);
            if (response.delay.count() > 0) std::this_thread::sleep_for(response.delay);
            SendResponse(socket, response);
        }
        Close(socket);
    }
}

void MockServer::Stop() {
    if (stopping_.exchange(true)) return;
    if (listener_ >= 0) ::shutdown(listener_, SHUT_RDWR);
    if (thread_.joinable()) thread_.join();
    Close(listener_);
    listener_ = -1;
}

}  // namespace split::client_side::test
