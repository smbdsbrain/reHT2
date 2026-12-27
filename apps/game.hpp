#pragma once
#include <string>
#include <filesystem>
#include <vector>

namespace reht2::game {
int start(int argc, char** argv);
const std::filesystem::path& vehicle_table_path();
int load_vehicle_table();
// Return a native read path for a mounted resource, empty for profile files.
bool reserved_resource(const char* path);
std::string installed(const char* path);
std::vector<std::string> installed_names(const char* directory);
}
