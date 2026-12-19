#include "cachex/engine.hpp"
#include <cstdlib>
#include <iostream>
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      std::cerr << "failed line " << __LINE__ << '\n';                         \
      std::exit(1);                                                            \
    }                                                                          \
  } while (false)
static void check_scan_pages() {
  cachex::Engine db;
  CHECK(db.execute({"SCAN", "0"}).items.at(1).items.empty());
  for (int i = 164; i >= 100; --i)
    db.execute({"SET", "key" + std::to_string(i), "v"});

  // Two full pages and a one-key tail must preserve lexical order.
  for (int offset : {0, 32, 64}) {
    auto reply = db.execute({"SCAN", std::to_string(offset)});
    CHECK(reply.items.at(0).value == std::to_string(offset == 64 ? 0 : offset + 32));
    const auto &page = reply.items.at(1).items;
    CHECK(page.size() == (offset == 64 ? 1u : 32u));
    for (size_t i = 0; i < page.size(); ++i)
      CHECK(page[i].value == "key" + std::to_string(100 + offset + i));
  }
  CHECK(db.execute({"SCAN", "65"}).items.at(1).items.empty());
  auto matches = db.execute({"KEYS", "key16?"});
  CHECK(matches.items.size() == 5);
  CHECK(matches.items.front().value == "key160");
  CHECK(matches.items.back().value == "key164");
}

int main() {
  check_scan_pages();
  cachex::Engine e;
  CHECK(e.execute({"SET", "name", "CacheX"}).value == "OK");
  CHECK(e.execute({"GET", "name"}).value == "CacheX");
  CHECK(e.execute({"SET"}).kind == cachex::Reply::error);
  CHECK(e.execute({"MSET", "a", "1", "b", "2"}).kind == cachex::Reply::status);
  CHECK(e.execute({"INCR", "a"}).value == "2");
  CHECK(e.execute({"EXPIRE", "a", "2"}).value == "1");
  CHECK(e.execute({"SET", "a", "3"}).kind == cachex::Reply::status);
  CHECK(e.execute({"TTL", "a"}).value == "-1");
  CHECK(e.execute({"LPUSH", "l", "a", "b"}).value == "2");
  CHECK(e.execute({"LRANGE", "l", "0", "-1"}).items.front().value == "b");
  CHECK(e.execute({"SADD", "s", "x", "x"}).value == "1");
  CHECK(e.execute({"HSET", "h", "k", "v"}).value == "1");
  CHECK(e.execute({"HGET", "h", "k"}).value == "v");
  CHECK(e.execute({"ZADD", "z", "2", "b"}).value == "1");
  CHECK(e.execute({"ZADD", "z", "1", "a"}).value == "1");
  CHECK(e.execute({"ZRANGE", "z", "0", "-1"}).items.front().value == "a");
  for (std::string p : {"lru", "lfu", "fifo", "noeviction"}) {
    cachex::Engine small(196, p);
    small.execute({"SET", "a", "1"});
    small.execute({"SET", "b", "2"});
    small.execute({"GET", "a"});
    auto reply = small.execute({"SET", "c", "3"});
    CHECK((reply.kind == cachex::Reply::error) == (p == "noeviction"));
    if (p != "noeviction")
      CHECK(small.execute({"EXISTS", p == "fifo" ? "a" : "b"}).value == "0");
  }
}
