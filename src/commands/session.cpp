#include "cachex/session.hpp"
#include <cctype>
using namespace cachex;
Reply CommandSession::execute(Args a) {
  if (a.empty())
    return Reply::err("empty command");
  auto c = a.front();
  for (auto &ch : c)
    ch = std::toupper(static_cast<unsigned char>(ch));
  Reply r;
  if (c == "MULTI" || c == "EXEC" || c == "DISCARD") {
    if (a.size() != 1)
      r = Reply::err("unexpected arguments");
    else if (c == "MULTI") {
      r = transaction ? Reply::err("already in transaction") : Reply::ok();
      transaction = true;
    } else if (!transaction)
      r = Reply::err("MULTI required");
    else {
      r = c == "EXEC" ? engine.batch(queue) : Reply::ok();
      queue.clear();
      queuedBytes = 0;
      transaction = false;
    }
  } else if (transaction) {
    for (auto &arg : a)
      queuedBytes += arg.size() + 32;
    if (queue.size() >= 1024 || queuedBytes > 4 * 1024 * 1024) {
      queue.clear();
      queuedBytes = 0;
      transaction = false;
      return Reply::err("transaction exceeds limit; discarded");
    }
    queue.push_back(std::move(a));
    r = Reply::ok("QUEUED");
  } else
    r = engine.execute(std::move(a));
  return r;
}
