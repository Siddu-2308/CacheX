#include "cachex/session.hpp"
#include "cachex/server.hpp"
#include <algorithm>
#include <cctype>
#include <sys/socket.h>
#include <unistd.h>
using namespace cachex;
std::atomic_int cachex::clients{0};
FileDescriptor::~FileDescriptor() {
  if (fd >= 0)
    close(fd);
}
namespace {
// A read may contain part of a request or several pipelined requests.
// Only consume complete fields and leave later bytes in the buffer.
class Reader {
  int fd;
  std::string buffer;
  void fill() {
    char chunk[4096];
    auto n = read(fd, chunk, sizeof chunk);
    if (n <= 0)
      throw std::runtime_error("connection closed");
    buffer.append(chunk, n);
  }

public:
  Reader(int socket, char first) : fd(socket), buffer(1, first) {}
  std::string line() {
    size_t end;
    while ((end = buffer.find("\r\n")) == std::string::npos) {
      if (buffer.size() > 8192)
        throw std::invalid_argument("line too long");
      fill();
    }
    auto bytes = buffer.substr(0, end);
    buffer.erase(0, end + 2);
    return bytes;
  }
  std::string bulk(size_t length) {
    // Bulk payloads can contain CRLF, so trust the checked byte length.
    while (buffer.size() < length + 2)
      fill();
    if (buffer.compare(length, 2, "\r\n"))
      throw std::invalid_argument("invalid bulk terminator");
    auto bytes = buffer.substr(0, length);
    buffer.erase(0, length + 2);
    return bytes;
  }
  Args command(std::string header) {
    if (!header.starts_with('*'))
      throw std::invalid_argument("expected RESP array");
    auto count = number(header.substr(1));
    if (count < 1 || count > 1024)
      throw std::invalid_argument("invalid argument count");
    Args args;
    size_t total = 0;
    while (count--) {
      auto size = line();
      if (!size.starts_with('$'))
        throw std::invalid_argument("expected bulk string");
      auto length = number(size.substr(1));
      if (length < 0 || length > 1048576)
        throw std::invalid_argument("request too large");
      total += length;
      if (total > 1048576)
        throw std::invalid_argument("request too large");
      args.push_back(bulk(length));
    }
    return args;
  }
};
} // namespace
void cachex::writeResponse(int fd, const std::string &bytes) {
  size_t pos = 0;
  while (pos < bytes.size()) {
    auto n = write(fd, bytes.data() + pos, bytes.size() - pos);
    if (n <= 0)
      throw std::runtime_error("send failed");
    pos += n;
  }
}
void cachex::serve(int socket, Engine &engine) {

  CommandSession session(engine);
  ++clients;
  try {
    char first;
    if (read(socket, &first, 1) != 1)
      throw std::runtime_error("disconnected");
    if (first == 'G' || first == 'P') {
      httpSession(socket, first, engine);
      --clients;
      return;
    }
    Reader in(socket, first);
    for (;;) {
      auto args = in.command(in.line());
      auto reply = session.execute(std::move(args));
      writeResponse(socket, reply.resp());
    }
  } catch (const std::invalid_argument &e) {
    try {
      writeResponse(socket, Reply::err(e.what()).resp());
    } catch (const std::runtime_error &) {
    }
  } catch (const std::runtime_error &) {
  }
  --clients;
}
