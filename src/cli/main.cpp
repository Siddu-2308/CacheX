#include "cachex/session.hpp"
#include <iomanip>
#include <iostream>
#include <sstream>
int main() {
  cachex::Engine engine;
  cachex::CommandSession session(engine);
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream input(line);
    cachex::Args args;
    for (std::string arg; input >> std::quoted(arg);)
      args.push_back(arg);
    std::cout << session.execute(args).resp() << std::flush;
  }
}
