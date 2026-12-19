#include "cachex/session.hpp"
using namespace cachex;

void CommandSession::resetTransaction() {
  queue.clear();
  queuedBytes = 0;
  transaction = false;
}

Reply CommandSession::execute(Args args) {
  if (args.empty())
    return Reply::err("empty command");
  const auto command = commandName(args.front());
  const bool finishesBatch = command == "EXEC" || command == "DISCARD";
  if ((command == "MULTI" || finishesBatch) && args.size() != 1)
    return Reply::err("unexpected arguments");

  if (command == "MULTI") {
    if (transaction)
      return Reply::err("already in transaction");
    transaction = true;
    return Reply::ok();
  }

  if (finishesBatch) {
    if (!transaction)
      return Reply::err("MULTI required");
    // Only EXEC hands the queue to the shared engine. DISCARD stays local.
    Reply result = command == "EXEC" ? engine.batch(queue) : Reply::ok();
    resetTransaction();
    return result;
  }
  if (!transaction)
    return engine.execute(std::move(args));

  // Charge overhead per argument so even empty strings consume the budget.
  for (const auto &argument : args)
    queuedBytes += argument.size() + 32;
  if (queue.size() >= 1024 || queuedBytes > 4 * 1024 * 1024) {
    resetTransaction();
    return Reply::err("transaction exceeds limit; discarded");
  }
  queue.push_back(std::move(args));
  return Reply::ok("QUEUED");
}
