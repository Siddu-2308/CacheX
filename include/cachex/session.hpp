#pragma once
#include "engine.hpp"

namespace cachex {
// A session owns only its pending batch. The engine owns all shared state.
class CommandSession {
  Engine &engine;
  std::vector<Args> queue;
  size_t queuedBytes = 0;
  bool transaction = false;
  void resetTransaction();

public:
  explicit CommandSession(Engine &database) : engine(database) {}
  Reply execute(Args args);
};
} // namespace cachex
