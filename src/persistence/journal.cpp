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
void writeNumber(std::string &out, uint64_t n) {
  for (int i = 0; i < 8; ++i) {
    out.push_back(static_cast<char>(n));
    n >>= 8;
  }
}
struct Decoder {
  std::string_view data;
  uint64_t readNumber() {
    if (data.size() < 8)
      throw std::runtime_error("truncated database record");
    uint64_t n = 0;
    for (int i = 7; i >= 0; --i)
      n = n * 256 + static_cast<unsigned char>(data[i]);
    data.remove_prefix(8);
    return n;
  }
  std::string readString() {
    auto n = readNumber();
    if (n > data.size())
      throw std::runtime_error("bad string length");
    std::string s(data.substr(0, n));
    data.remove_prefix(n);
    return s;
  }
};
void writeString(std::string &out, const std::string &s) {
  writeNumber(out, s.size());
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
  writeNumber(data, instant.time_since_epoch().count());
  writeNumber(data, commands.size());
  for (auto &a : commands) {
    writeNumber(data, a.size());
    for (auto &arg : a)
      writeString(data, arg);
  }
  std::string header;
  writeNumber(header, data.size());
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
  writeNumber(data, limit);
  writeString(data, policy);
  writeNumber(data, lseek(logfd, 0, SEEK_END));
  writeNumber(data, values.size());
  for (auto i = arrival.rbegin(); i != arrival.rend(); ++i) {
    const auto &e = values.at(*i);
    writeString(data, *i);
    writeNumber(data, e.frequency);
    writeNumber(data, e.deadline.time_since_epoch().count());
    writeNumber(data, e.value.index());
    std::visit(
        [&](const auto &v) {
          using T = std::decay_t<decltype(v)>;
          if constexpr (std::is_same_v<T, std::string>)
            writeString(data, v);
          else if constexpr (std::is_same_v<T, Hash>) {
            writeNumber(data, v.size());
            for (auto &[k, s] : v) {
              writeString(data, k);
              writeString(data, s);
            }
          } else if constexpr (std::is_same_v<T, Ranked>) {
            writeNumber(data, v.order.size());
            for (auto &[score, m] : v.order) {
              writeNumber(data, score);
              writeString(data, m);
            }
          } else {
            writeNumber(data, v.size());
            for (auto &s : v)
              writeString(data, s);
          }
        },
        e.value);
  }
  for (auto i = recent.rbegin(); i != recent.rend(); ++i)
    writeString(data, *i);
  // Publish only a synced, complete image. Sync the directory too so the
  // renamed file survives a crash on filesystems that honor fsync.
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
    // The checkpoint already contains the journal prefix. Replaying it twice
    // would duplicate non-idempotent operations such as INCR.
    const auto offset = loadSnapshot();
    replayJournal(path, offset);
  } catch (...) {
    if (logfd >= 0)
      close(logfd);
    logfd = -1;
    throw;
  }
}

// Rebuild entries in arrival order, then restore access order separately.
uint64_t Engine::loadSnapshot() {
  std::ifstream snap(directory + "/snapshot", std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(snap)), {});
  if (!bytes.starts_with("CX01"))
    throw std::runtime_error("invalid snapshot");
  Decoder decoder{std::string_view(bytes).substr(4)};
  if (decoder.readNumber() != limit || decoder.readString() != policy)
    throw std::runtime_error(
        "capacity or policy differs from database configuration");
  auto offset = decoder.readNumber(), count = decoder.readNumber();
  for (uint64_t i = 0; i < count; ++i) {
    auto key = decoder.readString();
    auto frequency = decoder.readNumber(), deadline = decoder.readNumber(),
         type = decoder.readNumber();
    auto apply = [&](Args args) {
      if (run(args).kind == Reply::error)
        throw std::runtime_error("invalid snapshot entry");
    };
    if (type == 0)
      apply({"SET", key, decoder.readString()});
    else
      for (auto n = decoder.readNumber(); n; --n) {
        if (type == 1)
          apply({"RPUSH", key, decoder.readString()});
        else if (type == 2)
          apply({"HSET", key, decoder.readString(), decoder.readString()});
        else if (type == 3)
          apply({"SADD", key, decoder.readString()});
        else if (type == 4)
          apply({"ZADD", key,
                 std::to_string(static_cast<int64_t>(decoder.readNumber())),
                 decoder.readString()});
        else
          throw std::runtime_error("invalid type");
      }
    auto &entry = values.at(key);
    entry.frequency = frequency;
    if (deadline) {
      entry.deadline = Clock::time_point(Clock::duration(deadline));
      deadlines.emplace(entry.deadline, key);
    }
  }
  for (uint64_t i = 0; i < count; ++i) {
    auto &entry = values.at(decoder.readString());
    recent.splice(recent.begin(), recent, entry.recent);
  }
  if (!decoder.data.empty() ||
      offset > fs::file_size(directory + "/append.aof"))
    throw std::runtime_error("snapshot offset invalid");
  return offset;
}

void Engine::replayJournal(const std::string &path, uint64_t offset) {
  std::ifstream input(path, std::ios::binary);
  input.seekg(offset);
  if (!input)
    throw std::runtime_error("cannot read journal");
  // Only a complete frame is replayable. An interrupted tail is discarded.
  for (;;) {
    char head[8];
    if (!input.read(head, 8))
      break;
    Decoder header{{head, 8}};
    auto length = header.readNumber();
    if (length > fs::file_size(path) - offset - 8)
      break;
    std::string frame(length, '\0');
    if (!input.read(frame.data(), length))
      break;
    Decoder record{frame};
    // Replay at the original time so EXPIRE does not restart its countdown.
    // run() bypasses journaling, which would otherwise append during replay.
    instant = Clock::time_point(Clock::duration(record.readNumber()));
    expire();
    for (auto n = record.readNumber(); n; --n) {
      Args args;
      for (auto m = record.readNumber(); m; --m)
        args.push_back(record.readString());
      run(args);
    }
    if (!record.data.empty())
      throw std::runtime_error("invalid journal frame");
    offset += 8 + length;
  }
  if (input.bad())
    throw std::runtime_error("journal read failed");
  hits = misses = operations = 0;
  if (ftruncate(logfd, offset))
    throw std::runtime_error("cannot repair journal");
}
