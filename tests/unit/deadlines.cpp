#include "cachex/session.hpp"
#include <thread>
using namespace cachex;
int main() {
  Engine db;
  CommandSession session(db);
  db.execute(
      {"MSET", "renew", "v", "expire", "v", "clear", "v", "persist", "v"});
  for (auto key : {"renew", "expire", "clear", "persist"})
    db.execute({"EXPIRE", key, "1"});
  db.execute({"EXPIRE", "renew", "10"});
  db.execute({"SET", "clear", "new"});
  db.execute({"PERSIST", "persist"});
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  db.sweep();
  if (db.execute({"TTL", "expire"}).value != "-2" ||
      db.execute({"EXISTS", "renew", "clear", "persist"}).value != "3")
    return 1;
  session.execute({"MULTI"});
  session.execute({"DEL", "clear"});
  session.execute({"DISCARD"});
  if (db.execute({"GET", "clear"}).value != "new")
    return 2;
  session.execute({"MULTI"});
  session.execute({"INCR", "clear"});
  session.execute({"SET", "next", "ok"});
  auto result = session.execute({"EXEC"});
  if (result.items.size() != 2 || result.items[0].kind != Reply::error ||
      db.execute({"GET", "next"}).value != "ok")
    return 3;
  // The failed multi-key write must neither replace the old value nor evict it.
  Engine tiny(110);
  tiny.execute({"SET", "x", "old"});
  if (tiny.execute({"MSET", "x", "new", "y", "new"}).kind != Reply::error ||
      tiny.execute({"GET", "x"}).value != "old")
    return 4;
  for (auto cmd : {Args{"SET", "x"}, Args{"EXPIRE", "x", "nan"},
                   Args{"SCAN", "-1"}, Args{"ZADD", "z", "1.3", "m"}})
    if (db.execute(cmd).kind != Reply::error)
      return 5;
  return 0;
}
