#pragma once
#include "FS.h"
namespace fs { class LittleFSFS : public FS { public: bool begin(bool = false) { return true; } }; }
extern fs::LittleFSFS LittleFS;
