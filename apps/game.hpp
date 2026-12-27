#pragma once
#include <string>
#include <vector>

namespace reht2::game {
int start(int argc, char** argv);
// Return a native read path for a mounted resource, empty for profile files.
std::string installed(const char* path);
std::vector<std::string> installed_names(const char* directory);
}
