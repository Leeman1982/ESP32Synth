#pragma once
#include <stdint.h>
#include <stddef.h>
namespace fs { class File { public: explicit operator bool() const { return false; } size_t read(uint8_t*, size_t) { return 0; }
  size_t write(const uint8_t*, size_t n) { return n; } void close() {} };
class FS { public: File open(const char*, const char* = "r") { return File(); } bool remove(const char*) { return true; } }; }
using fs::File;
