#pragma once
#include <filesystem>
#include <cstdio>
#include <vector>
class Texture;
class Font;
class TerrainTile;
class Way;
class GameModule;
class SchemeValue;

namespace reht2::game {
struct Layer {
    std::string kind, id;
    std::vector<std::pair<std::string,std::string>> items;
};
struct Section {
    std::string id;
    std::vector<std::pair<std::string,std::string>> entries;
};
bool load_layers(const char*,std::vector<Layer>&);
std::filesystem::path settings_profile(const char*);
void write_setting(const char*,const char*,const char*,const char*);
bool load_settings(const char*,std::vector<Section>&);
bool load_strings(std::vector<std::string>&);
bool load_heights(TerrainTile&,FILE*);
bool load_font(FILE*,Font&,Texture*&);
int import_tables();
bool load_library(GameModule&,FILE*,bool);
std::filesystem::path record_path(const char* alias, const char* schema);
bool load_network(const char* alias, Way& way);
bool load_table(const char* alias, SchemeValue& table);
}
