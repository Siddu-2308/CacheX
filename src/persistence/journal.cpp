#include "cachex/engine.hpp"
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/file.h>
#include <unistd.h>
using namespace cachex;
namespace fs = std::filesystem;
namespace {
// Little-endian lengths allow spaces, NUL and newlines in keys and values.
void put(std::string &out, uint64_t n) {
  for (int i = 0; i < 8; ++i) {
    out.push_back(static_cast<char>(n));
    n >>= 8;
  }
}
struct Decoder {
  std::string_view data;
  uint64_t num() {
    if (data.size() < 8)
      throw std::runtime_error("truncated database record");
    uint64_t n = 0;
    for (int i = 7; i >= 0; --i)
      n = n * 256 + static_cast<unsigned char>(data[i]);
    data.remove_prefix(8);
    return n;
  }
  std::string str() {
    auto n = num();
    if (n > data.size())
      throw std::runtime_error("bad string length");
    std::string s(data.substr(0, n));
    data.remove_prefix(n);
    return s;
  }
};
void str(std::string &out, const std::string &s) {
  put(out, s.size());
  out += s;
}
void writeAll(int fd, std::string_view bytes) {
  while (!bytes.empty()) {
    auto n = write(fd, bytes.data(), bytes.size());
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      throw std::runtime_error("database write failed");
    bytes.remove_prefix(n);
  }
}
void syncFile(int fd) {
  if (fsync(fd))
    throw std::runtime_error("database sync failed");
}
} // namespace
Engine::~Engine() {
  if (logfd >= 0)
    close(logfd);
}
void Engine::journal(const std::vector<Args> &commands) {
  std::string data;
  put(data, instant.time_since_epoch().count());
  put(data, commands.size());
  for (auto &a : commands) {
    put(data, a.size());
    for (auto &arg : a)
      str(data, arg);
  }
  std::string header;
  put(header, data.size());
  // After a failed append the file may contain a partial frame. Fail closed.
  try {
    writeAll(logfd, header);
    writeAll(logfd, data);
    syncFile(logfd);
  } catch (...) {
    std::terminate();
  }
}
void Engine::snapshot() {
  std::lock_guard lock(mutex);
  if (logfd < 0)
    throw std::runtime_error("persistence disabled");
  checkpoint();
}
void Engine::checkpoint() {
  std::string data = "CX01";
  put(data, limit);
  str(data, policy);
  put(data, lseek(logfd, 0, SEEK_END));
  put(data, values.size());
  for (auto i = arrival.rbegin(); i != arrival.rend(); ++i) {
    const auto &e = values.at(*i);
    str(data, *i);
    put(data, e.frequency);
    put(data, e.deadline.time_since_epoch().count());
    put(data, e.value.index());
    std::visit(
        [&](const auto &v) {
          using T = std::decay_t<decltype(v)>;
          if constexpr (std::is_same_v<T, std::string>)
            str(data, v);
          else if constexpr (std::is_same_v<T, Hash>) {
            put(data, v.size());
            for (auto &[k, s] : v) {
              str(data, k);
              str(data, s);
            }
          } else if constexpr (std::is_same_v<T, Ranked>) {
            put(data, v.order.size());
            for (auto &[score, m] : v.order) {
              put(data, score);
              str(data, m);
            }
          } else {
            put(data, v.size());
            for (auto &s : v)
              str(data, s);
          }
        },
        e.value);
  }
  for (auto i = recent.rbegin(); i != recent.rend(); ++i)
    str(data, *i);
  auto tmp = directory + "/snapshot.tmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  try {
    writeAll(fd, data);
    syncFile(fd);
  } catch (...) {
    close(fd);
    throw;
  }
  close(fd);
  fs::rename(tmp, directory + "/snapshot");
  int dir = open(directory.c_str(), O_DIRECTORY);
  int rc = fsync(dir);
  close(dir);
  if (rc)
    throw std::runtime_error("directory sync failed");
}
void Engine::restore() {
  fs::create_directories(directory);
  auto path = directory + "/append.aof";
  logfd = open(path.c_str(), O_CREAT | O_RDWR | O_APPEND, 0600);
  try {
    if (logfd < 0 || flock(logfd, LOCK_EX | LOCK_NB))
      throw std::runtime_error("database directory unavailable");
    if (lseek(logfd, 0, SEEK_END) == 0 && !fs::exists(directory + "/snapshot"))
      checkpoint();
    std::ifstream snap(directory + "/snapshot", std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(snap)), {});
    if (!bytes.starts_with("CX01"))
      throw std::runtime_error("invalid snapshot");
    Decoder d{std::string_view(bytes).substr(4)};
    if (d.num() != limit || d.str() != policy)
      throw std::runtime_error(
          "capacity or policy differs from database configuration");
    auto offset = d.num(), count = d.num();
    for (uint64_t i = 0; i < count; ++i) {
      auto key = d.str();
      auto frequency = d.num(), deadline = d.num(), type = d.num();
      auto apply = [&](Args a) {
        if (run(a).kind == Reply::error)
          throw std::runtime_error("invalid snapshot entry");
      };
      if (type == 0)
        apply({"SET", key, d.str()});
      else
        for (auto n = d.num(); n; --n) {
          if (type == 1)
            apply({"RPUSH", key, d.str()});
          else if (type == 2)
            apply({"HSET", key, d.str(), d.str()});
          else if (type == 3)
            apply({"SADD", key, d.str()});
          else if (type == 4)
            apply({"ZADD", key, std::to_string(static_cast<int64_t>(d.num())),
                   d.str()});
          else
            throw std::runtime_error("invalid type");
        }
      auto &e = values.at(key);
      e.frequency = frequency;
      if (deadline) {
        e.deadline = Clock::time_point(Clock::duration(deadline));
        deadlines.emplace(e.deadline, key);
      }
    }
    for (uint64_t i = 0; i < count; ++i) {
      auto &e = values.at(d.str());
      recent.splice(recent.begin(), recent, e.recent);
    }
    if (!d.data.empty() || offset > fs::file_size(path))
      throw std::runtime_error("snapshot offset invalid");
    std::ifstream log(path, std::ios::binary);
    log.seekg(offset);
    if (!log) throw std::runtime_error("cannot read journal");
    // Only a complete frame is replayable. An interrupted tail is discarded.
    for (;;) {
      char head[8];
      if (!log.read(head, 8))
        break;
      Decoder h{{head, 8}};
      auto len = h.num();
      if (len > fs::file_size(path) - offset - 8)
        break;
      std::string frame(len, '\0');
      if (!log.read(frame.data(), len))
        break;
      Decoder r{frame};
      instant = Clock::time_point(Clock::duration(r.num()));
      expire();
      for (auto n = r.num(); n; --n) {
        Args a;
        for (auto m = r.num(); m; --m)
          a.push_back(r.str());
        run(a);
      }
      if (!r.data.empty())
        throw std::runtime_error("invalid journal frame");
      offset += 8 + len;
    }
    if(log.bad()) throw std::runtime_error("journal read failed");
    hits = misses = operations = 0;
    if (ftruncate(logfd, offset))
      throw std::runtime_error("cannot repair journal");
  } catch (...) {
    if (logfd >= 0)
      close(logfd);
    logfd = -1;
    throw;
  }
}
