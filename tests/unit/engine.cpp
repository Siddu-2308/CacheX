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
static void checkScanPages() {
  cachex::Engine db;
  CHECK(db.execute({"SCAN", "0"}).items.at(1).items.empty());
  for (int i = 164; i >= 100; --i)
    db.execute({"SET", "key" + std::to_string(i), "v"});

  // Two full pages and a one-key tail must preserve lexical order.
  for (int offset : {0, 32, 64}) {
    auto reply = db.execute({"SCAN", std::to_string(offset)});
    CHECK(reply.items.at(0).value ==
          std::to_string(offset == 64 ? 0 : offset + 32));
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

static void checkRangeBoundaries() {
  cachex::Engine db;
  db.execute({"RPUSH", "list", "a", "b", "c"});
  db.execute({"ZADD", "rank", "1", "b"});
  db.execute({"ZADD", "rank", "1", "a"});
  db.execute({"ZADD", "rank", "0", "c"});
  CHECK(db.execute({"ZADD", "rank", "2", "c"}).value == "0");
  for (auto command : {"LRANGE", "ZRANGE"}) {
    std::string key = std::string(command) == "LRANGE" ? "list" : "rank";
    auto tail = db.execute({command, key, "-2", "99"}).items;
    CHECK(tail.size() == 2 && tail.front().value == "b" &&
          tail.back().value == "c");
    CHECK(db.execute({command, key, "-99", "0"}).items.at(0).value == "a");
    CHECK(db.execute({command, key, "0", "-4"}).items.empty());
    CHECK(db.execute({command, key, "2", "1"}).items.empty());
  }
  CHECK(db.execute({"LRANGE", "rank", "0", "-1"}).kind == cachex::Reply::error);
}

static void checkMultiKeyCommands() {
  cachex::Engine db;
  db.execute({"mset", "A", "first", "A", "last", "a", ""});
  db.execute({"SADD", "set", "member"});
  auto items = db.execute({"MGET", "absent", "A", "set", "a"}).items;
  CHECK(items.size() == 4);
  CHECK(items[0].kind == cachex::Reply::nil && items[1].value == "last");
  CHECK(items[2].kind == cachex::Reply::nil &&
        items[3].kind == cachex::Reply::bulk);
  CHECK(db.execute({"EXISTS", "A", "A"}).value == "2");
  CHECK(db.execute({"DEL", "A", "A"}).value == "1");
}

static void checkEstimatedBytes() {
  cachex::Engine db;
  auto usedBytes = [&] { return db.execute({"INFO"}).items.at(1).value; };
  db.execute({"SET", "k", "abc"});
  CHECK(usedBytes() == "100"); // 96 fixed + one key byte + three value bytes.
  db.execute({"DEL", "k"});
  db.execute({"HSET", "k", "ab", "xyz"});
  CHECK(usedBytes() == "150");
  db.execute({"DEL", "k"});
  db.execute({"ZADD", "k", "2", "abc"});
  CHECK(usedBytes() == "199"); // Both sorted-set indexes store "abc".
  db.execute({"DEL", "k"});
  for (const auto *command : {"RPUSH", "SADD"}) {
    db.execute({command, "k", "abc", "de"});
    CHECK(usedBytes() == "166");
    db.execute({"DEL", "k"});
    CHECK(usedBytes() == "0");
  }
}

int main() {
  checkEstimatedBytes();
  checkRangeBoundaries();
  checkMultiKeyCommands();
  checkScanPages();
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
