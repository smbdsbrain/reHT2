#pragma once
#include <filesystem>
class Way;
class SchemeValue;

namespace reht2::game {
int import_tables();
std::filesystem::path record_path(const char* alias, const char* schema);
bool load_network(const char* alias, Way& way);
bool load_table(const char* alias, SchemeValue& table);
}
