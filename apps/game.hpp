#pragma once
#include <string>

namespace reht2::game {
int start(int argc, char** argv);
// Return a native read path for a mounted resource, empty for profile files.
std::string installed(const char* path);
}
