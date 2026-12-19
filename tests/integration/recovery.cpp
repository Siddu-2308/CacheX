#include "cachex/engine.hpp"
#include <filesystem>
#include <fstream>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
using namespace cachex;
int main() {
  char path[] = "/tmp/cachex-test-XXXXXX";
  if (!mkdtemp(path))
    return 1;
  auto pid = fork();
  if (pid == 0) {
    Engine e(10000, "lru", path);
    e.execute({"ZADD", "rank", "-3", "a"});
    // Checkpoint every type, including a payload with an embedded NUL.
    e.execute({"SET", "binary", std::string("a\0b", 3)});
    e.execute({"RPUSH", "queue", "first", "last"});
    e.execute({"HSET", "user", "name", "Ada"});
    e.execute({"SADD", "tags", "one", "two"});
    e.snapshot();
    e.batch({{"SET", "n", "4"}, {"INCR", "n"}});
    _exit(0);
  }
  int status;
  waitpid(pid, &status, 0);
  if (status)
    return 1;
  std::ofstream(std::string(path) + "/append.aof", std::ios::app) << "torn";
  {
    Engine e(10000, "lru", path);
    if (e.execute({"GET", "binary"}).value != std::string("a\0b", 3) ||
        e.execute({"LRANGE", "queue", "-1", "-1"}).items.at(0).value !=
            "last" ||
        e.execute({"HGET", "user", "name"}).value != "Ada" ||
        e.execute({"SMEMBERS", "tags"}).items.size() != 2)
      return 3;
    if (e.execute({"GET", "n"}).value != "5" ||
        e.execute({"ZRANGE", "rank", "0", "-1"}).items.at(0).value != "a")
      return 2;
  }
  std::filesystem::remove_all(path);
  Engine shared;
  {
    std::vector<std::jthread> pool;
    for (int i = 0; i < 8; ++i)
      pool.emplace_back([&] {
        for (int j = 0; j < 1000; ++j)
          shared.execute({"INCR", "n"});
      });
  }
  return shared.execute({"GET", "n"}).value != "8000";
}
