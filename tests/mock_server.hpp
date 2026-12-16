#ifndef SPLIT_OPENFEATURE_CLIENT_MOCK_SERVER_HPP_
#define SPLIT_OPENFEATURE_CLIENT_MOCK_SERVER_HPP_

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace split::client_side::test {

struct Request {
    std::string method;
    std::string target;
    std::string body;
};

struct Response {
    int status = 200;
    std::string body;
    std::chrono::milliseconds delay{0};
};

using Handler = std::function<Response(const Request&)>;

class MockServer {
   public:
    explicit MockServer(Handler handler);
    ~MockServer();

    MockServer(const MockServer&) = delete;
    MockServer& operator=(const MockServer&) = delete;

    std::string Url() const;
    std::vector<Request> Requests();

   private:
    void Run();
    void Stop();

    Handler handler_;
    int listener_ = -1;
    int port_ = 0;
    std::atomic<bool> stopping_{false};
    std::thread thread_;
    std::mutex mutex_;
    std::vector<Request> requests_;
};

}  // namespace split::client_side::test

#endif
