#pragma once
#include <filesystem>
class Way;
class GameModule;
class SchemeValue;

namespace reht2::game {
int import_tables();
bool load_library(GameModule&,FILE*,bool);
std::filesystem::path record_path(const char* alias, const char* schema);
bool load_network(const char* alias, Way& way);
bool load_table(const char* alias, SchemeValue& table);
}
