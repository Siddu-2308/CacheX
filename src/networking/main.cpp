#include "cachex/server.hpp"
#include <arpa/inet.h>
#include <condition_variable>
#include <csignal>
#include <iostream>
#include <poll.h>
#include <thread>
#include <unistd.h>
using namespace cachex;
namespace {
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }
std::string env(const char *name, std::string fallback) {
  auto value = getenv(name);
  return value ? value : fallback;
}
long long setting(const char *name, int fallback, int max, int min = 1) {
  auto settingValue = number(env(name, std::to_string(fallback)));
  if (settingValue < min || settingValue > max)
    throw std::invalid_argument(name);
  return settingValue;
}
} // namespace
int main() try {
  auto port = setting("CACHEX_PORT", 6380, 65535, 0);
  auto timeout = setting("CACHEX_TIMEOUT", 15, 3600);
  auto workers = setting("CACHEX_WORKERS", 8, 256);
  Engine engine(setting("CACHEX_BYTES", 67108864, INT32_MAX),
                env("CACHEX_POLICY", "lru"), env("CACHEX_DATA", "data"));
  FileDescriptor listener(socket(AF_INET, SOCK_STREAM, 0));
  int yes = 1;
  setsockopt(listener.fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  auto host = env("CACHEX_BIND", "127.0.0.1");
  if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1 ||
      bind(listener.fd, (sockaddr *)&addr, sizeof addr) ||
      listen(listener.fd, 64))
    throw std::runtime_error("cannot listen on " + host);
  socklen_t addrLength = sizeof addr;
  if (getsockname(listener.fd, (sockaddr *)&addr, &addrLength))
    throw std::runtime_error("cannot determine listening port");
  port = ntohs(addr.sin_port);
  signal(SIGPIPE, SIG_IGN);
  signal(SIGINT, stop);
  signal(SIGTERM, stop);
  std::mutex queueMutex;
  std::condition_variable_any ready;
  std::queue<int> pending;
  std::set<int> active;
  bool done = false;
  std::vector<std::jthread> pool;
  // This mutex protects socket ownership. Each worker releases it before
  // blocking on a client. Database operations use a separate engine lock.
  auto handleConnections = [&](std::stop_token stopToken) {
    std::unique_lock lock(queueMutex);
    for (;;) {
      ready.wait(lock, stopToken, [&] { return done || !pending.empty(); });
      if (done || stopToken.stop_requested())
        return;
      int fd = pending.front();
      pending.pop();
      active.insert(fd);
      lock.unlock();
      serve(fd, engine);
      lock.lock();
      active.erase(fd);
      close(fd);
    }
  };
  for (int i = 0; i < workers; ++i)
    pool.emplace_back(handleConnections);
  std::cerr << "CacheX listening on " << host << ":" << port << "\n";
  auto lastCheckpoint = std::chrono::steady_clock::now();
  while (!stopping) {
    engine.sweep();
    if (std::chrono::steady_clock::now() - lastCheckpoint >
        std::chrono::minutes(1)) {
      try {
        engine.snapshot();
      } catch (const std::exception &e) {
        std::cerr << "Checkpoint failed: " << e.what() << "\n";
      }
      lastCheckpoint = std::chrono::steady_clock::now();
    }
    pollfd event{listener.fd, POLLIN, 0};
    if (poll(&event, 1, 100) <= 0)
      continue;
    int fd = accept(listener.fd, nullptr, nullptr);
    if (fd < 0)
      continue;
    timeval timeoutValue{timeout, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeoutValue, sizeof timeoutValue);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeoutValue, sizeof timeoutValue);
    std::lock_guard lock(queueMutex);
    if (pending.size() >= 64)
      close(fd);
    else {
      pending.push(fd);
      ready.notify_one();
    }
  }
  {
    std::lock_guard lock(queueMutex);
    // Wake blocked reads before the jthread destructors join the workers.
    done = true;
    while (!pending.empty()) {
      close(pending.front());
      pending.pop();
    }
    for (int fd : active)
      shutdown(fd, SHUT_RDWR);
  }
  ready.notify_all();
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
