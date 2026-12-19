#include "cachex/session.hpp"
#include <iomanip>
#include <iostream>
#include <sstream>
int main() {
  // The CLI owns a fresh database. It never opens a network connection.
  cachex::Engine engine;
  cachex::CommandSession session(engine);
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream input(line);
    cachex::Args args;
    for (std::string arg; input >> std::quoted(arg);)
      args.push_back(arg);
    std::cout << session.execute(std::move(args)).resp() << std::flush;
  }
}
