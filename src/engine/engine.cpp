#include "cachex/engine.hpp"
#include <algorithm>
#include <climits>
#include <fnmatch.h>
#include <string_view>
using namespace cachex;
std::string Reply::resp() const {
  switch (kind) {
  case nil:
    return "$-1\r\n";
  case bulk:
    return "$" + std::to_string(value.size()) + "\r\n" + value + "\r\n";
  case status:
    return "+" + value + "\r\n";
  case error:
    return "-ERR " + value + "\r\n";
  case integer:
    return ":" + value + "\r\n";
  case array: {
    std::string out = "*" + std::to_string(items.size()) + "\r\n";
    for (auto &item : items)
      out += item.resp();
    return out;
  }
  }
  throw std::logic_error("invalid reply");
}

Engine::Engine(size_t bytes, std::string eviction, std::string path)
    : limit(bytes), policy(std::move(eviction)), directory(std::move(path)) {
  if (policy != "lru" && policy != "lfu" && policy != "fifo" &&
      policy != "noeviction")
    throw std::invalid_argument("unknown eviction policy");
  if (!directory.empty())
    restore();
}
void Engine::remove(const std::string &key) {
  auto it = values.find(key);
  if (it == values.end())
    return;
  used -= it->second.bytes;
  recent.erase(it->second.recent);
  arrival.erase(it->second.arrival);
  values.erase(it);
}
void Engine::touch(Entry &entry) {
  // splice relinks a node in O(1) and keeps its iterator valid. FIFO stays
  // unchanged.
  recent.splice(recent.begin(), recent, entry.recent);
  ++entry.frequency;
}
void Engine::expire() {
  // Each due record costs O(log H) to pop from a heap of H records.
  auto now = instant;
  // Bound the stale records left by repeated deadline renewals.
  if (deadlines.size() > 2 * values.size() + 256) {
    decltype(deadlines) live;
    for (auto &[k, e] : values)
      if (e.deadline != Clock::time_point{})
        live.emplace(e.deadline, k);
    deadlines.swap(live);
  }
  while (!deadlines.empty() && deadlines.top().first <= now) {
    auto [time, key] = deadlines.top();
    deadlines.pop();
    auto it = values.find(key);
    // Renewal and PERSIST invalidate old heap records.
    if (it != values.end() && it->second.deadline == time)
      remove(key);
  }
}
std::vector<std::string> Engine::activity() {
  std::shared_lock lock(mutex);
  return {log.rbegin(), log.rend()};
}
void Engine::sweep() {
  std::lock_guard lock(mutex);
  instant = Clock::now();
  expire();
}
Reply Engine::execute(Args args) { return process({std::move(args)}, true); }
Reply Engine::batch(const std::vector<Args> &commands) {
  return process(commands, false);
}
// One lock and timestamp prevent other clients from observing a partial EXEC.
Reply Engine::process(const std::vector<Args> &commands, bool single) {
  std::lock_guard lock(mutex);
  instant = Clock::now();
  expire();
  if (single && commands.front() == Args{"INFO"})
    return run(commands.front());
  operations += commands.size();
  for (const auto &args : commands)
    recordActivity(args);
  // Even reads can change eviction order. Sync the whole batch before applying
  // it.
  if (logfd >= 0)
    journal(commands);
  if (single)
    return run(commands.front());
  std::vector<Reply> replies;
  replies.reserve(commands.size());
  for (auto &command : commands)
    replies.push_back(run(command));
  return Reply::list(std::move(replies));
}
void Engine::recordActivity(const Args &args) {
  // The dashboard needs command names only. Never put key contents in this log.

  if (args.empty())
    return;
  auto name = args[0].substr(0, 16);
  if (!std::all_of(name.begin(), name.end(),
                   [](unsigned char c) { return std::isalpha(c); }))
    name = "invalid";
  log.push_back(std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                   instant.time_since_epoch())
                                   .count()) +
                "  " + name);
  if (log.size() > 100)
    log.pop_front();
}

// Charge the same fixed allowances on admission and recovery. These are
// estimates of resident storage, independent of the platform's allocator.
static size_t estimatedEntryBytes(const std::string &key, const Value &value) {
  size_t bytes = 96 + key.size();
  // get_if returns a pointer only when this variant holds the requested type.
  if (const auto *text = std::get_if<std::string>(&value)) {
    bytes += text->size();
  } else if (const auto *fields = std::get_if<Hash>(&value)) {
    for (const auto &[field, contents] : *fields)
      bytes += 48 + field.size() + contents.size();
  } else if (const auto *ranked = std::get_if<Ranked>(&value)) {
    // Both the score lookup and the ordered index store the member name.
    for (const auto &[member, score] : ranked->scores)
      bytes += 96 + 2 * member.size();
  } else if (const auto *list = std::get_if<List>(&value)) {
    for (const auto &item : *list)
      bytes += 32 + item.size();
  } else {
    for (const auto &member : std::get<Set>(value))
      bytes += 32 + member.size();
  }
  return bytes;
}
Reply Engine::listKeys(bool scan, const std::string &argument) const {
  long long cursor = scan ? number(argument) : 0;
  if (cursor < 0)
    return Reply::err("negative cursor");
  if (scan && static_cast<unsigned long long>(cursor) >= values.size())
    return Reply::list({Reply::str("0"), Reply::list({})});

  // process() holds the engine lock. Borrow key bytes until we build the
  // owning replies so a short SCAN page doesn't copy every stored key.
  std::vector<std::string_view> keys;
  if (scan)
    keys.reserve(values.size());
  for (const auto &[name, entry] : values)
    if (scan || !fnmatch(argument.c_str(), name.c_str(), 0))
      keys.emplace_back(name);

  const size_t start = static_cast<size_t>(cursor);
  const size_t count =
      scan ? std::min<size_t>(32, keys.size() - start) : keys.size();
  auto first = keys.begin() + start;
  auto last = first + count;
  if (scan) {
    // The cursor is a sorted offset. Partition away earlier keys, then
    // order only the next page, leaving the remaining suffix unordered.
    if (start)
      std::nth_element(keys.begin(), first, keys.end());
    std::partial_sort(first, last, keys.end());
  } else {
    std::sort(first, last);
  }
  std::vector<Reply> page;
  page.reserve(count);
  for (auto name = first; name != last; ++name)
    page.push_back(Reply::str(std::string(*name)));
  if (!scan)
    return Reply::list(std::move(page));
  const size_t next = start + count;
  std::vector<Reply> result;
  result.push_back(Reply::str(std::to_string(next < keys.size() ? next : 0)));
  result.push_back(Reply::list(std::move(page)));
  return Reply::list(std::move(result));
}

Reply Engine::multiKey(const std::string &command, const Args &args) {
  long long count = 0;
  std::vector<Reply> result;
  for (size_t i = 1; i < args.size(); ++i) {
    auto match = values.find(args[i]);
    if (match == values.end()) {
      if (command == "MGET")
        result
            .emplace_back(); // Keep the output aligned with the requested keys.
      continue;
    }
    ++count;
    if (command == "DEL")
      remove(args[i]);
    else if (command == "MGET") {
      touch(match->second);
      auto *text = std::get_if<std::string>(&match->second.value);
      result.push_back(text ? Reply::str(*text) : Reply{});
    }
  }
  return command == "MGET" ? Reply::list(std::move(result)) : Reply::num(count);
}

Reply Engine::range(const Args &args, bool ranked) {
  long long first = number(args[2]);
  long long last = number(args[3]);
  auto match = values.find(args[1]);
  if (match == values.end())
    return Reply::list({});
  auto &entry = match->second;
  const long long length = ranked ? std::get<Ranked>(entry.value).order.size()
                                  : std::get<List>(entry.value).size();
  // Endpoints are inclusive. For length 3, -1 means index 2.
  if (first < 0)
    first += length;
  if (last < 0)
    last += length;
  first = std::max(0LL, first);
  last = std::min(length - 1, last);
  std::vector<Reply> result;
  if (ranked) {
    // The score tree has no random access. Walk up to the last requested rank.
    long long index = 0;
    for (const auto &[score, member] : std::get<Ranked>(entry.value).order) {
      if (index > last)
        break;
      if (index >= first)
        result.push_back(Reply::str(member));
      ++index;
    }
  } else {
    // A deque supports O(1) indexing, so skip directly to the first item.
    const auto &list = std::get<List>(entry.value);
    for (long long i = first; i <= last; ++i)
      result.push_back(Reply::str(list[i]));
  }
  touch(entry);
  return Reply::list(std::move(result));
}

Reply Engine::run(const Args &args) try {
  if (args.empty())
    return Reply::err("empty command");
  const auto command = commandName(args.front());
  auto argumentCount = args.size();
  if (command == "PING" && argumentCount == 1)
    return Reply::ok("PONG");
  if (command == "INFO" && argumentCount == 1)
    return Reply::list(
        {Reply::num(values.size()), Reply::num(used), Reply::num(limit),
         Reply::str(policy), Reply::num(hits), Reply::num(misses),
         Reply::num(operations),
         Reply::num(std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - started)
                        .count())});
  if (argumentCount < 2)
    return Reply::err("missing key or argument");
  const auto &key = args[1];
  if ((command == "KEYS" || command == "SCAN") && argumentCount == 2)
    return listKeys(command == "SCAN", key);
  if (command == "DEL" || command == "EXISTS" || command == "MGET")
    return multiKey(command, args);
  if ((command == "LRANGE" || command == "ZRANGE") && argumentCount == 4)
    return range(args, command == "ZRANGE");
  auto match = values.find(key);
  bool found = match != values.end();
  if (command == "TYPE" && argumentCount == 2) {
    static const char *types[] = {"string", "list", "hash", "set", "zset"};
    return Reply::ok(found ? types[match->second.value.index()] : "none");
  }
  if ((command == "TTL" && argumentCount == 2) ||
      (command == "PERSIST" && argumentCount == 2) ||
      (command == "EXPIRE" && argumentCount == 3))
    return updateDeadline(command, args, found ? &match->second : nullptr);
  return valueCommand(command, args, found ? &match->second : nullptr);
} catch (const std::bad_variant_access &) {
  return Reply::err("wrong value type");
} catch (const std::invalid_argument &e) {
  return Reply::err(e.what());
}

Reply Engine::updateDeadline(const std::string &command, const Args &args,
                             Entry *entry) {
  const auto &key = args[1];
  if (command == "TTL") {
    if (!entry)
      return Reply::num(-2);
    auto deadline = entry->deadline;
    return Reply::num(
        deadline == Clock::time_point{}
            ? -1
            : std::chrono::ceil<std::chrono::seconds>(deadline - instant)
                  .count());
  }
  if (command == "EXPIRE") {
    auto seconds = number(args[2]);
    if (seconds > INT_MAX)
      return Reply::err("expiration too large");
    if (!entry)
      return Reply::num(0);
    if (seconds <= 0)
      remove(key);
    else {
      entry->deadline = instant + std::chrono::seconds(seconds);
      deadlines.emplace(entry->deadline, key);
    }
    return Reply::num(1);
  }
  // PERSIST leaves stale heap records for expire() to skip.
  if (!entry || entry->deadline == Clock::time_point{})
    return Reply::num(0);
  entry->deadline = {};
  return Reply::num(1);
}

Reply Engine::valueCommand(const std::string &command, const Args &args,
                           Entry *entry) {
  const auto &key = args[1];
  const auto argumentCount = args.size();
  // Stage changes in key order so MSET duplicates collapse and replay is
  // deterministic.
  Writes writes;
  Reply result = Reply::ok();
  bool replace = command == "SET" || command == "MSET";
  if (replace && argumentCount >= 3 && argumentCount % 2 == 1 &&
      (command == "MSET" || argumentCount == 3)) {
    for (size_t i = 1; i < argumentCount; i += 2)
      writes[args[i]] = args[i + 1];
  } else if (command == "GET" && argumentCount == 2) {
    if (!entry) {
      ++misses;
      return {};
    }
    ++hits;
    auto &text = std::get<std::string>(entry->value);
    touch(*entry);
    return Reply::str(text);
  } else if ((command == "INCR" || command == "DECR") && argumentCount == 2) {
    auto counter = entry ? number(std::get<std::string>(entry->value)) : 0;
    if ((command == "INCR" && counter == LLONG_MAX) ||
        (command == "DECR" && counter == LLONG_MIN))
      return Reply::err("integer overflow");
    counter += command == "INCR" ? 1 : -1;
    writes[key] = std::to_string(counter);
    result = Reply::num(counter);
  } else {
    return collectionCommand(command, args, entry);
  }
  return commit(writes, replace, std::move(result));
}

Reply Engine::collectionCommand(const std::string &command, const Args &args,
                                Entry *entry) {
  const auto &key = args[1];
  const auto argumentCount = args.size();
  // Copy before updating. If admission fails, the original collection survives.
  // This costs O(M) additional elements for a collection of size M.
  Writes writes;
  Reply result;
  if ((command == "LPUSH" || command == "RPUSH") && argumentCount >= 3) {
    List data = entry ? std::get<List>(entry->value) : List{};
    for (size_t i = 2; i < argumentCount; ++i)
      if (command == "LPUSH")
        data.push_front(args[i]);
      else
        data.push_back(args[i]);
    result = Reply::num(data.size());
    writes[key] = std::move(data);
  } else if (command == "HSET" && argumentCount == 4) {
    Hash data = entry ? std::get<Hash>(entry->value) : Hash{};
    result = Reply::num(!data.contains(args[2]));
    data[args[2]] = args[3];
    writes[key] = std::move(data);
  } else if (command == "HGET" && argumentCount == 3) {
    if (!entry)
      return {};
    auto &data = std::get<Hash>(entry->value);
    touch(*entry);
    auto field = data.find(args[2]);
    return field == data.end() ? Reply{} : Reply::str(field->second);
  } else if (command == "SADD" && argumentCount >= 3) {
    Set data = entry ? std::get<Set>(entry->value) : Set{};
    auto previousSize = data.size();
    data.insert(args.begin() + 2, args.end());
    result = Reply::num(data.size() - previousSize);
    writes[key] = std::move(data);
  } else if (command == "ZADD" && argumentCount == 4) {
    auto score = number(args[2]);
    Ranked data = entry ? std::get<Ranked>(entry->value) : Ranked{};
    auto &member = args[3];
    // Remove the old pair first so a score change cannot duplicate a member.
    auto previous = data.scores.find(member);
    result = Reply::num(previous == data.scores.end());
    if (previous != data.scores.end())
      data.order.erase({previous->second, member});
    data.scores[member] = score;
    data.order.emplace(score, member);
    writes[key] = std::move(data);
  } else if ((command == "SMEMBERS" || command == "HGETALL") &&
             argumentCount == 2) {
    std::vector<Reply> out;
    if (entry) {
      if (command == "SMEMBERS")
        for (auto &text : std::get<Set>(entry->value))
          out.push_back(Reply::str(text));
      else
        for (auto &[field, value] : std::get<Hash>(entry->value)) {
          out.push_back(Reply::str(field));
          out.push_back(Reply::str(value));
        }
      touch(*entry);
    }
    return Reply::list(std::move(out));
  } else
    return Reply::err("unknown command or wrong argument count");

  return commit(writes, false, std::move(result));
}

// Walk oldest first. LFU scans all N entries and retains the oldest on ties.
// FIFO and LRU stop at the first eligible key. Destinations are protected.
std::string Engine::chooseVictim(const Writes &writes) const {
  auto &order = policy == "fifo" ? arrival : recent;
  std::string victim;
  size_t frequency = SIZE_MAX;
  for (auto pos = order.rbegin(); pos != order.rend(); ++pos) {
    if (writes.contains(*pos))
      continue;
    if (policy != "lfu") {
      victim = *pos;
      break;
    }
    if (values.at(*pos).frequency < frequency) {
      frequency = values.at(*pos).frequency;
      victim = *pos;
    }
  }
  return victim;
}

Reply Engine::commit(Writes &writes, bool clearDeadline, Reply result) {
  // Validate the entire write set before evicting or replacing any resident
  // key.
  size_t requiredBytes = 0, replacedBytes = 0;
  for (auto &[key, value] : writes) {
    requiredBytes += estimatedEntryBytes(key, value);
    auto current = values.find(key);
    if (current != values.end())
      replacedBytes += current->second.bytes;
  }
  if (requiredBytes > limit ||
      (policy == "noeviction" && used - replacedBytes > limit - requiredBytes))
    return Reply::err("memory limit exceeded");
  while (used - replacedBytes > limit - requiredBytes) {
    remove(chooseVictim(writes));
  }
  for (auto &[key, value] : writes) {
    auto bytes = estimatedEntryBytes(key, value);
    auto existing = values.find(key);
    if (existing == values.end()) {
      recent.push_front(key);
      arrival.push_front(key);
      values.emplace(key, Entry{std::move(value), recent.begin(),
                                arrival.begin(), bytes, 1});
    } else {
      auto &entry = existing->second;
      used -= entry.bytes;
      entry.bytes = bytes;
      entry.value = std::move(value);
      touch(entry);
      if (clearDeadline)
        entry.deadline = {};
    }
    used += bytes;
  }
  return result;
}
