#include "cachex/engine.hpp"
#include <algorithm>
#include <cctype>
#include <climits>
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
#include <fnmatch.h>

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
  recent.splice(recent.begin(), recent, entry.recent);
  ++entry.frequency;
}
void Engine::expire() {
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
Reply Engine::process(const std::vector<Args> &commands, bool single) {
  std::lock_guard lock(mutex);
  instant = Clock::now();
  expire();
  if (single && commands.front() == Args{"INFO"})
    return run(commands.front());
  operations += commands.size();
  for (const auto &args : commands) {
    if (args.empty())
      continue;
    auto name = args[0].substr(0, 16);
    if (!std::all_of(name.begin(), name.end(),
                     [](unsigned char c) { return std::isalpha(c); }))
      name = "invalid";
    log.push_back(
        std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                           instant.time_since_epoch())
                           .count()) +
        "  " + name);
    if (log.size() > 100)
      log.pop_front();
  }
  if (logfd >= 0)
    journal(commands);
  if (single)
    return run(commands.front());
  std::vector<Reply> replies;
  for (auto &command : commands)
    replies.push_back(run(command));
  return Reply::list(std::move(replies));
}
static size_t weight(const std::string &key, const Value &v) {
  size_t bytes = 96 + key.size();
  std::visit(
      [&](const auto &data) {
        using T = std::decay_t<decltype(data)>;
        if constexpr (std::is_same_v<T, std::string>)
          bytes += data.size();
        else if constexpr (std::is_same_v<T, Hash>)
          for (auto &[k, s] : data)
            bytes += 48 + k.size() + s.size();
        else if constexpr (std::is_same_v<T, Ranked>)
          for (auto &[k, n] : data.scores)
            bytes += 96 + 2 * k.size();
        else
          for (auto &s : data)
            bytes += 32 + s.size();
      },
      v);
  return bytes;
}
Reply Engine::run(const Args &a) try {
  if (a.empty())
    return Reply::err("empty command");
  auto c = a[0];
  for (auto &ch : c)
    ch = std::toupper(static_cast<unsigned char>(ch));
  auto n = a.size();
  if (c == "PING" && n == 1)
    return Reply::ok("PONG");
  if (c == "INFO" && n == 1)
    return Reply::list(
        {Reply::num(values.size()), Reply::num(used), Reply::num(limit),
         Reply::str(policy), Reply::num(hits), Reply::num(misses),
         Reply::num(operations),
         Reply::num(std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::steady_clock::now() - started)
                        .count())});
  if (n < 2)
    return Reply::err("missing key or argument");
  const auto &key = a[1];
  auto it = values.find(key);
  bool found = it != values.end();
  if ((c == "KEYS" || c == "SCAN") && n == 2) {
    long long cursor = c == "SCAN" ? number(key) : 0;
    if (cursor < 0)
      return Reply::err("negative cursor");
    const bool scan = c == "SCAN";
    if (scan && static_cast<unsigned long long>(cursor) >= values.size())
      return Reply::list({Reply::str("0"), Reply::list({})});

    // process() holds the engine lock. Borrow key bytes until we build the
    // owning replies so a short SCAN page doesn't copy every stored key.
    std::vector<std::string_view> keys;
    if (scan)
      keys.reserve(values.size());
    for (const auto &[k, entry] : values)
      if (scan || !fnmatch(key.c_str(), k.c_str(), 0))
        keys.emplace_back(k);

    const size_t start = static_cast<size_t>(cursor);
    const size_t count = scan ? std::min<size_t>(32, keys.size() - start)
                              : keys.size();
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
    for (auto k = first; k != last; ++k)
      page.push_back(Reply::str(std::string(*k)));
    if (!scan)
      return Reply::list(std::move(page));
    const size_t next = start + count;
    std::vector<Reply> result;
    result.push_back(Reply::str(std::to_string(next < keys.size() ? next : 0)));
    result.push_back(Reply::list(std::move(page)));
    return Reply::list(std::move(result));
  }
  if (c == "DEL" || c == "EXISTS" || c == "MGET") {
    long long count = 0;
    std::vector<Reply> result;
    for (size_t i = 1; i < n; ++i) {
      auto match = values.find(a[i]);
      if (match != values.end()) {
        ++count;
        if (c == "DEL")
          remove(a[i]);
        else if (c == "MGET")
          touch(match->second);
      }
      if (c == "MGET")
        result.push_back(match != values.end() &&
                                 match->second.value.index() == 0
                             ? Reply::str(std::get<0>(match->second.value))
                             : Reply{});
    }
    return c == "MGET" ? Reply::list(result) : Reply::num(count);
  }
  if (c == "TYPE" && n == 2) {
    static const char *types[] = {"string", "list", "hash", "set", "zset"};
    return Reply::ok(found ? types[it->second.value.index()] : "none");
  }
  if (c == "TTL" && n == 2) {
    if (!found)
      return Reply::num(-2);
    auto t = it->second.deadline;
    return Reply::num(
        t == Clock::time_point{}
            ? -1
            : std::chrono::ceil<std::chrono::seconds>(t - instant).count());
  }
  if (c == "EXPIRE" && n == 3) {
    auto seconds = number(a[2]);
    if (seconds > INT_MAX)
      return Reply::err("expiration too large");
    if (!found)
      return Reply::num(0);
    if (seconds <= 0)
      remove(key);
    else {
      it->second.deadline = instant + std::chrono::seconds(seconds);
      deadlines.emplace(it->second.deadline, key);
    }
    return Reply::num(1);
  }
  if (c == "PERSIST" && n == 2) {
    if (!found || it->second.deadline == Clock::time_point{})
      return Reply::num(0);
    it->second.deadline = {};
    return Reply::num(1);
  }
  std::map<std::string, Value> writes;
  Reply result = Reply::ok();
  bool replace = c == "SET" || c == "MSET";
  if (replace && n >= 3 && n % 2 == 1 && (c == "MSET" || n == 3)) {
    for (size_t i = 1; i < n; i += 2)
      writes[a[i]] = a[i + 1];
  } else if (c == "GET" && n == 2) {
    if (!found) {
      ++misses;
      return {};
    }
    ++hits;
    auto &s = std::get<std::string>(it->second.value);
    touch(it->second);
    return Reply::str(s);
  } else if ((c == "INCR" || c == "DECR") && n == 2) {
    auto x = found ? number(std::get<std::string>(it->second.value)) : 0;
    if ((c == "INCR" && x == LLONG_MAX) || (c == "DECR" && x == LLONG_MIN))
      return Reply::err("integer overflow");
    x += c == "INCR" ? 1 : -1;
    writes[key] = std::to_string(x);
    result = Reply::num(x);
  } else if ((c == "LPUSH" || c == "RPUSH") && n >= 3) {
    List data = found ? std::get<List>(it->second.value) : List{};
    for (size_t i = 2; i < n; ++i)
      if (c == "LPUSH")
        data.push_front(a[i]);
      else
        data.push_back(a[i]);
    result = Reply::num(data.size());
    writes[key] = std::move(data);
  } else if (c == "HSET" && n == 4) {
    Hash data = found ? std::get<Hash>(it->second.value) : Hash{};
    result = Reply::num(!data.contains(a[2]));
    data[a[2]] = a[3];
    writes[key] = std::move(data);
  } else if (c == "HGET" && n == 3) {
    if (!found)
      return {};
    auto &data = std::get<Hash>(it->second.value);
    touch(it->second);
    return data.contains(a[2]) ? Reply::str(data.at(a[2])) : Reply{};
  } else if (c == "SADD" && n >= 3) {
    Set data = found ? std::get<Set>(it->second.value) : Set{};
    auto old = data.size();
    data.insert(a.begin() + 2, a.end());
    result = Reply::num(data.size() - old);
    writes[key] = std::move(data);
  } else if (c == "ZADD" && n == 4) {
    auto score = number(a[2]);
    Ranked data = found ? std::get<Ranked>(it->second.value) : Ranked{};
    auto &member = a[3];
    result = Reply::num(!data.scores.contains(member));
    if (data.scores.contains(member))
      data.order.erase({data.scores.at(member), member});
    data.scores[member] = score;
    data.order.emplace(score, member);
    writes[key] = std::move(data);
  } else if ((c == "SMEMBERS" || c == "HGETALL") && n == 2) {
    std::vector<Reply> out;
    if (found) {
      if (c == "SMEMBERS")
        for (auto &s : std::get<Set>(it->second.value))
          out.push_back(Reply::str(s));
      else
        for (auto &[k, v] : std::get<Hash>(it->second.value)) {
          out.push_back(Reply::str(k));
          out.push_back(Reply::str(v));
        }
      touch(it->second);
    }
    return Reply::list(out);
  } else if ((c == "LRANGE" || c == "ZRANGE") && n == 4) {
    long long first = number(a[2]), last = number(a[3]);
    std::vector<Reply> out;
    if (found) {
      auto collect = [&](const auto &seq, auto member) {
        long long len = seq.size(), i = 0;
        if (first < 0)
          first += len;
        if (last < 0)
          last += len;
        for (auto &item : seq) {
          if (i > last)
            break;
          if (i >= first)
            out.push_back(Reply::str(member(item)));
          ++i;
        }
      };
      if (c == "LRANGE")
        collect(std::get<List>(it->second.value), [](auto &s) { return s; });
      else
        collect(std::get<Ranked>(it->second.value).order,
                [](auto &p) { return p.second; });
      touch(it->second);
    }
    return Reply::list(out);
  } else
    return Reply::err("unknown command or wrong argument count");

  // Validate the entire write set before evicting or replacing any resident
  // key.
  size_t required = 0, replaced = 0;
  for (auto &[k, v] : writes) {
    required += weight(k, v);
    if (values.contains(k))
      replaced += values.at(k).bytes;
  }
  if (required > limit ||
      (policy == "noeviction" && used - replaced > limit - required))
    return Reply::err("memory limit exceeded");
  while (used - replaced > limit - required) {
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
    remove(victim);
  }
  for (auto &[k, v] : writes) {
    auto bytes = weight(k, v);
    auto existing = values.find(k);
    if (existing == values.end()) {
      recent.push_front(k);
      arrival.push_front(k);
      values.emplace(
          k, Entry{std::move(v), recent.begin(), arrival.begin(), bytes, 1});
    } else {
      auto &e = existing->second;
      used -= e.bytes;
      e.bytes = bytes;
      e.value = std::move(v);
      touch(e);
      if (replace)
        e.deadline = {};
    }
    used += bytes;
  }
  return result;
} catch (const std::bad_variant_access &) {
  return Reply::err("wrong value type");
} catch (const std::invalid_argument &e) {
  return Reply::err(e.what());
}
