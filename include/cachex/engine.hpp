#pragma once
#include <cctype>
#include <charconv>
#include <chrono>
#include <deque>
#include <list>
#include <map>
#include <mutex>
#include <queue>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace cachex {
using Args = std::vector<std::string>;
// Normalize only the verb. Keys and payloads are case sensitive.
inline std::string commandName(std::string name) {
  for (char &letter : name)
    letter = std::toupper(static_cast<unsigned char>(letter));
  return name;
}

// A missing key (nil) and a stored empty string (bulk) have different wire
// replies.
struct Reply {
  enum Kind { nil, bulk, status, error, integer, array } kind = nil;
  std::string value;
  std::vector<Reply> items;
  static Reply str(std::string v) { return {bulk, std::move(v), {}}; }
  static Reply ok(std::string v = "OK") { return {status, std::move(v), {}}; }
  static Reply err(std::string v) { return {error, std::move(v), {}}; }
  static Reply num(long long n) { return {integer, std::to_string(n), {}}; }
  static Reply list(std::vector<Reply> v) { return {array, {}, std::move(v)}; }
  std::string resp() const;
};
inline long long number(const std::string &s) {
  // Reject trailing junk such as "12ms" even if the prefix parses.
  long long n;
  auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
  if (ec != std::errc{} || end != s.data() + s.size())
    throw std::invalid_argument("expected integer");
  return n;
}
using List = std::deque<std::string>;
using Hash = std::unordered_map<std::string, std::string>;
using Set = std::set<std::string>;
struct Ranked {
  std::map<std::string, long long> scores;
  std::set<std::pair<long long, std::string>> order;
};
// The snapshot format stores this index. Keep the alternatives in this order.
using Value = std::variant<std::string, List, Hash, Set, Ranked>;
class Engine {
  using Clock = std::chrono::system_clock;
  using Deadline = std::pair<Clock::time_point, std::string>;
  struct Entry {
    Value value;
    std::list<std::string>::iterator recent, arrival;
    size_t bytes, frequency;
    Clock::time_point deadline{};
  };
  // Each entry points directly to its two list nodes. The front is newest.
  std::shared_mutex mutex;
  std::deque<std::string> log;
  std::unordered_map<std::string, Entry> values;
  std::list<std::string> recent, arrival;
  // greater makes the earliest (time, key) pair the top of the heap.
  std::priority_queue<Deadline, std::vector<Deadline>, std::greater<>>
      deadlines;
  size_t hits = 0, misses = 0, operations = 0;
  std::chrono::steady_clock::time_point started =
      std::chrono::steady_clock::now();
  size_t used = 0, limit;
  std::string policy, directory;
  int logfd = -1;
  Clock::time_point instant;
  void restore();
  void journal(const std::vector<Args> &commands);
  void checkpoint();
  Reply process(const std::vector<Args> &commands, bool single);
  void remove(const std::string &key);
  void expire();
  void touch(Entry &entry);
  // Private command helpers run under the engine lock or during startup.
  using Writes = std::map<std::string, Value>;
  void recordActivity(const Args &args);
  Reply listKeys(bool scan, const std::string &argument) const;
  Reply multiKey(const std::string &command, const Args &args);
  // A null entry means the key is absent. Never retain it across a commit.
  Reply updateDeadline(const std::string &command, const Args &args,
                       Entry *entry);
  Reply collectionCommand(const std::string &command, const Args &args,
                          Entry *entry);
  Reply valueCommand(const std::string &command, const Args &args,
                     Entry *entry);
  Reply range(const Args &args, bool ranked);
  Reply commit(Writes &writes, bool clearDeadline, Reply result);
  std::string chooseVictim(const Writes &writes) const;
  uint64_t loadSnapshot();
  void replayJournal(const std::string &path, uint64_t offset);
  Reply run(const Args &args);

public:
  explicit Engine(size_t bytes = 64 * 1024 * 1024, std::string eviction = "lru",
                  std::string directory = "");
  ~Engine();
  void snapshot();
  std::vector<std::string> activity();
  Reply execute(Args args);
  Reply batch(const std::vector<Args> &commands);
  void sweep();
};
} // namespace cachex
