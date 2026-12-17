#include "cachex/engine.hpp"
#include <algorithm>
#include <barrier>
#include <iostream>
#include <thread>
using namespace cachex;
int main(int argc, char **argv) {
  int workers = argc > 1 ? std::stoi(argv[1]) : 4;
  if (workers < 1 || workers > 64)
    return 1;
  constexpr int perWorker = 25000, keys = 1024;
  Engine db;
  for (int i = 0; i < keys; ++i)
    db.execute({"SET", std::to_string(i), "value"});
  using Clock = std::chrono::steady_clock;
  std::vector<std::vector<double>> timings(workers);
  std::barrier gate(workers + 1);
  std::vector<std::jthread> threads;
  for (int w = 0; w < workers; ++w)
    threads.emplace_back([&, w] {
      auto &samples = timings[w];
      samples.reserve(perWorker);
      gate.arrive_and_wait();
      for (int i = 0; i < perWorker; ++i) {
        auto key = std::to_string((i * 37 + w * 13) % keys);
        Args args = i % 5 ? Args{"GET", key} : Args{"SET", key, "value"};
        auto begin = Clock::now();
        db.execute(std::move(args));
        samples.push_back(
            std::chrono::duration<double, std::micro>(Clock::now() - begin)
                .count());
      }
    });
  auto start = Clock::now();
  gate.arrive_and_wait();
  threads.clear();
  auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
  std::vector<double> all;
  for (auto &v : timings)
    all.insert(all.end(), v.begin(), v.end());
  std::sort(all.begin(), all.end());
  std::cout << workers << " | " << all.size() << " | "
            << size_t(all.size() / seconds);
  for (auto p : {50, 95, 99})
    std::cout << " | " << all[(all.size() * p + 99) / 100 - 1];
  std::cout << "\n";
}
