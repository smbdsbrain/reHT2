#pragma once
#include <string>
#include <vector>

namespace reht2::model {
struct MenuRow {
    std::string name,value;
    bool enabled=true;
};
struct MenuView {
    // All pointer hit tests and the GLES view use these logical pixels.
    static constexpr int width=960,height=540,first=118,row_height=38;
    static constexpr int nav_left=40,nav_right=302,left=326,right=920;
    static constexpr unsigned visible=9;
    std::vector<MenuRow> nav,rows;
    std::string heading,hint,foot;
    unsigned section=0,cursor=0,offset=0;
    bool splash=false,inside=false,capture=false,adjust=false,recording=false;
};
} // namespace reht2::model
