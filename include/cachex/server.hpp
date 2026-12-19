#pragma once
#include "engine.hpp"
#include <atomic>
namespace cachex {
// Own one socket. Scope exit closes it even if parsing throws.
struct FileDescriptor {
  int fd;
  explicit FileDescriptor(int descriptor) : fd(descriptor) {}
  ~FileDescriptor();
  FileDescriptor(const FileDescriptor &) = delete;
  FileDescriptor &operator=(const FileDescriptor &) = delete;
};
extern std::atomic_int clients;
void writeResponse(int fd, const std::string &bytes);
void httpSession(int fd, char first, Engine &engine);
void serve(int fd, Engine &engine);
} // namespace cachex
