#include "cachex/server.hpp"
#include <filesystem>
#include <iostream>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
using namespace cachex;
int main() {
  auto descriptors = []() {
    auto files = std::filesystem::directory_iterator("/proc/self/fd");
    return std::distance(files, std::filesystem::directory_iterator{});
  };
  auto baseline = descriptors();
  Engine engine;
  for (int round = 0; round < 100; ++round) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair))
      return 1;
    std::jthread worker([&] {
      FileDescriptor fd(pair[1]);
      serve(pair[1], engine);
    });
    FileDescriptor client(pair[0]);
    std::string request = "*1\r\n$5\r\nMULTI\r\n*2\r\n$4\r\nINCR\r\n$"
                          "1\r\nx\r\n*1\r\n$4\r\nEXEC\r\n";
    for (char ch : request)
      if (write(client.fd, &ch, 1) != 1)
        return 2;
    std::string want = "+OK\r\n+QUEUED\r\n*1\r\n:" + std::to_string(round + 1) +
                       "\r\n",
                received(want.size(), ' ');
    size_t pos = 0;
    while (pos < want.size()) {
      auto got = read(client.fd, received.data() + pos, want.size() - pos);
      if (got <= 0)
        return 3;
      pos += got;
    }
    if (received != want)
      return 3;
    std::string invalid = "*1\r\n$-4\r\n";
    writeResponse(client.fd, invalid);
    char buf[128];
    auto n = read(client.fd, buf, sizeof buf);
    if (n < 4 || std::string_view(buf, n).substr(0, 4) != "-ERR")
      return 4;
  }
  auto http = [&](std::string target, std::string body, std::string headers) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair))
      throw std::runtime_error("socketpair");
    std::jthread worker([&] {
      FileDescriptor fd(pair[1]);
      serve(pair[1], engine);
    });
    FileDescriptor client(pair[0]);
    std::string request =
        "POST " + target + " HTTP/1.1\r\nHost: localhost\r\n" + headers +
        "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    writeResponse(client.fd, request);
    std::string response;
    char chunk[1024];
    ssize_t n;
    while ((n = read(client.fd, chunk, sizeof chunk)) > 0)
      response.append(chunk, n);
    return response;
  };
  const std::string header = "X-CacheX: console\r\n";
  if (!http("/api/command", R"(["GET","x"])", header).ends_with("\"100\""))
    return 5;
  if (!http("/api/batch", R"([["SET","a","4"],["INCR","a"]])", header)
           .ends_with(R"(["OK",5])"))
    return 6;
  if (!http("/api/command", R"(["DEL","x"])", "").starts_with("HTTP/1.1 403"))
    return 7;
  return descriptors() != baseline || clients.load() != 0;
}
