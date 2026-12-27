
#include "launcher.hpp"
#include "platform/sdl/SdlVideo.h"

#include "ui/DisplayOptions.h"
#include "ui/EmbeddedFonts.h"
#include "third_party/imgui/imgui.h"
#include "third_party/imgui/imgui_impl_sdl3.h"
#include "third_party/imgui/misc/freetype/imgui_freetype.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace reht2::launcher {
namespace {
constexpr int W=996, H=680;
constexpr float split=340, left=378, right=958, bottom=596;
constexpr ImU32 bg=0xff211914, rail=0xff1a1310, panel=0xff30261f, line=0xff41342b;
constexpr ImU32 white=0xfff8f6f3, muted=0xffb7a89c, dim=0xff948477;
constexpr ImU32 gold=0xff53baff, dark=0xff1c1813, green=0xffb5d766, error=0xff8181fa;
using Color=ImU32;

struct Canvas {
    float scale;
    ImFont *body, *small, *bold, *heading, *logo;
    ImDrawList* draw = nullptr;
    float offset = 0;

    ImVec2 pt(float x, float y) const { return {x*scale, y*scale+offset}; }
    void box(float x,float y,float w,float h,Color c,float radius=0) const {
        draw->AddRectFilled(pt(x,y),pt(x+w,y+h),c,radius*scale);
    }
    void border(float x,float y,float w,float h,Color c,float radius=0,float thick=1) const {
        draw->AddRect(pt(x,y),pt(x+w,y+h),c,radius*scale,0,thick*scale);
    }
    void stroke(float x,float y,float u,float v,Color c,float thick=1) const {
        draw->AddLine(pt(x,y),pt(u,v),c,thick*scale);
    }
    void disk(float x,float y,float r,Color c) const {
        draw->AddCircleFilled(pt(x,y),r*scale,c,36);
    }
    void ring(float x,float y,float r,Color c,float width=1.6f) const {
        draw->AddCircle(pt(x,y),r*scale,c,32,width*scale);
    }
    void tri(float x,float y,float u,float v,float a,float b,Color c) const {
        draw->AddTriangleFilled(pt(x,y),pt(u,v),pt(a,b),c);
    }
    void quad(float x,float y,float u,float v,float a,float b,float p,float q,Color c) const {
        draw->AddQuadFilled(pt(x,y),pt(u,v),pt(a,b),pt(p,q),c);
    }
    float width(const std::string& str, ImFont* f) const {
        return f->CalcTextSizeA(f->FontSize*ImGui::GetIO().FontGlobalScale,FLT_MAX,0,str.c_str()).x / scale;
    }
    void text(float x, float cy, const std::string& str, Color c, ImFont* f, float limit=0) const {
        const float h = f->FontSize*ImGui::GetIO().FontGlobalScale;
        if (limit) draw->PushClipRect(pt(x,cy-24),pt(x+limit,cy+24),true);
        draw->AddText(f,h,pt(x,cy-h/(2*scale)),c,str.c_str());
        if (limit) draw->PopClipRect();
    }
    void center(float x,float y,const std::string& str,Color c,ImFont* f) const {
        text(x-width(str,f)*.5f,y,str,c,f);
    }
    bool hit(const char* id,float x,float y,float w,float h) const {
        ImGui::SetCursorScreenPos(pt(x,y));
        return ImGui::InvisibleButton(id,{w*scale,h*scale},ImGuiButtonFlags_EnableNav);
    }
    bool hover() const { return ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible); }
    void tip(const std::string& message) const {
        if (!message.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal|ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12*scale,9*scale});
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(340*scale);
            ImGui::TextUnformatted(message.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
            ImGui::PopStyleVar();
        }
    }
};

// A small vector landscape. It is also available on the very first launch, without any sets.
void panorama(const Canvas& c) {
    constexpr Color sky=0xff453226, sunset=0xff638ed4, sea=0xff635039, ridge=0xff59523f, night=0xff2e2119;
    constexpr Color orange=0xff2663e7, shade=0xff214ab2, trim=0xff9ed5ff, glass=0xff523b24;
    c.draw->PushClipRect(c.pt(0,0),c.pt(split,210),true);
    c.draw->AddRectFilledMultiColor(c.pt(0,0),c.pt(split,146),sky,0xff695335,sunset,0xff74774a);
    c.disk(251,77,39,0xff8ad9ff);
    for (int i=0;i<5;++i) c.box(206+i*4.f,87+i*5.f,90,1+i*.7f,sunset);
    c.tri(36,123,167,61,267,122,0xff82705c);
    c.tri(95,124,213,74,332,125,0xff77705c);
    c.tri(177,130,300,67,392,126,0xff77624a);
    c.tri(178,88,213,74,198,88,0xffa4beb7);
    c.tri(273,81,300,67,319,79,0xffa4beb7);
    c.quad(0,71,166,123,151,143,0,141,ridge);
    c.quad(113,131,259,92,336,129,103,145,ridge);
    c.box(0,124,340,50,sea);
    for (int i=0;i<36;++i) c.box(float((i*73)%340),125+(i*11)%33,7+(i*23)%32,1,0x5388d9ff);
    for (int i=0;i<25;++i) {
        const float x=280.f+i*3, y=122.f, h=10.f+(19*i)%35;
        c.tri(x-6,y,x,y-h,x+6,y,night);
    }
    c.quad(0,155,340,162,340,210,0,210,night);
    c.quad(0,166,340,170,340,181,0,196,0xff382a20);
    c.quad(0,203,340,174,340,177,0,208,0xff6592c6);
    c.stroke(0,161,340,165,0xff947f57,2);
    // Reefer, sleeper cab and fifth wheel.
    c.quad(-8,83,147,94,147,154,-8,151,0xff756148);
    c.quad(-8,84,144,95,144,100,-8,90,0xff94876b);
    for (int i=0;i<19;++i) c.stroke(i*8.f,91+i*.58f,i*8.f,148,0xff604f39,2);
    c.quad(-4,128,146,134,146,142,-4,138,0xff315fd8);
    c.quad(146,94,160,91,160,152,146,155,night);
    c.box(156,93,4,50,trim);
    c.box(8,153,242,14,rail,3);
    c.box(145,151,61,12,0xff9c9180,4);
    c.box(147,154,58,3,trim);
    c.box(168,88,4,69,rail);
    c.stroke(169,89,169,123,trim,1.3f);
    c.quad(176,85,216,89,222,147,176,154,shade);
    c.quad(176,85,212,80,224,88,190,92,trim);
    c.quad(180,92,213,90,218,148,180,152,orange);
    c.quad(190,93,214,81,249,98,215,100,0xff3f98fa);
    c.quad(201,98,248,98,267,150,201,152,orange);
    c.quad(207,102,228,102,237,124,207,122,glass);
    c.tri(209,103,226,103,209,116,0xffb0b49a);
    c.quad(232,101,251,101,265,124,240,124,rail);
    c.quad(235,103,250,103,258,115,242,112,0xff948460);
    c.quad(180,132,260,127,275,133,180,139,gold);
    c.quad(238,125,269,124,284,132,247,134,0xff489bff);
    c.quad(237,132,282,132,285,156,237,157,orange);
    c.box(262,134,21,23,rail,2);
    for (int y=136;y<=154;y+=4) c.box(264,float(y),17,1,0xff9c978b);
    c.box(247,144,11,7,trim,1);
    c.box(251,156,39,8,0xff998d7e,2);
    c.box(251,156,38,2,trim);
    c.box(208,128,8,2,night);
    c.stroke(224,111,234,107,rail,2);
    c.box(232,104,5,13,rail,2);
    for (float x : {12.f,43.f,111.f,142.f,233.f}) {
        c.disk(x,161,16,0xff161111);
        c.ring(x,161,12,0xff49382b,2);
        c.disk(x,161,8,0xffc7b49c);
        c.disk(x,161,5,night);
        c.disk(x,161,2,trim);
    }
    for (int i=0;i<3;i++) {
        const float x=18+11.f*i;
        c.quad(x,54,x+12,27,x+20,27,x+8,54,gold);
    }
    c.text(65,38,"reHT2",white,c.logo);
    c.draw->PopClipRect();
}

struct Screen {
    Launcher& app;
    Canvas c;
    std::vector<platform::MonitorInfo> displays;
    std::vector<std::vector<Size>> modes;
    std::vector<std::string> names;
    int tab=0;
    bool closed=false, popupWasOpen=false;

    void monitors() {
        displays=platform::EnumerateMonitors();
        if (displays.empty()) throw std::runtime_error("Не найден монитор");
        names=MakeMonitorItems(displays,kDisplayLabelsRussian);
        modes.clear();
        for (const auto& monitor : displays) modes.push_back(platform::EnumerateDisplayModes(monitor));
    }

    void glyph(float x,float y,int symbol,Color ink) {
        if (symbol==0) {
            c.border(x-10,y-8,20,13,ink,2,1.6f);
            c.stroke(x,y+5,x,y+9,ink,1.7f);
            c.stroke(x-5,y+9,x+5,y+9,ink,1.7f);
        } else if (symbol==1) {
            c.ring(x,y,10,ink);
            c.disk(x,y,3,ink);
            c.stroke(x,y,x-9,y-2,ink,2);
            c.stroke(x,y,x+9,y-2,ink,2);
            c.stroke(x,y,x,y+9,ink,2);
        } else {
            c.border(x-10,y-8,20,16,ink,2,1.6f);
            c.stroke(x-9,y-3,x+9,y-3,ink,1.5f);
            c.stroke(x-3,y-3,x-3,y+8,ink,1.5f);
        }
    }

    void packs() {
        panorama(c);
        c.text(24,240,"Набор ресурсов",white,c.heading);
        if (c.hit("reload",280,222,36,36)) {
            const std::string id = app.selected<0 ? "" : app.packs[app.selected].id;
            app.discover(id);
        }
        const Color ink=c.hover()?white:muted;
        c.draw->PathArcTo(c.pt(298,240),8*c.scale,-.3f,4.9f,30);
        c.draw->PathStroke(ink,0,1.8f*c.scale);
        c.tri(297,229,303,232,297,236,ink);
        c.tip("Обновить список и перечитать настройки из профилей");
        ImGui::SetCursorScreenPos(c.pt(0,266));
        ImGui::BeginChild("packs",ImVec2(split*c.scale,320*c.scale),ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground);
        c.draw=ImGui::GetWindowDrawList();
        c.offset=-ImGui::GetScrollY();
        if (app.packs.empty()) {
            c.text(24,297,"Наборы не найдены",white,c.bold);
            c.text(24,332,"Импортируйте данные и обновите",muted,c.body);
            c.text(24,354,"список наборов.",muted,c.body);
            c.text(24,399,"Каталог поиска",muted,c.small);
            const auto path=app.roots.front().u8string();
            c.text(24,422,path,white,c.small,290);
            c.hit("path",24,409,292,27);
            c.tip(path);
        }
        for (int i=0;i<static_cast<int>(app.packs.size());++i) {
            auto& pack=app.packs[i];
            const float y=268.f+77*i;
            const bool ok=pack.problem.empty();
            ImGui::PushID(i);
            if (c.hit("pack",20,y,300,68) && ok) {
                app.selected=i;
                app.message.clear();
            }
            const bool selected=i==app.selected && ok;
            const bool hovered=c.hover();
            c.box(20,y,300,68,selected?0xff1f272c: hovered?panel:0xff261e18,9);
            c.border(20,y,300,68,selected?gold: hovered?dim:line,9,selected?1.6f:1);
            const auto ink=selected?gold:ok?white:dim;
            const float x=53, cy=y+34;
            if (pack.id=="harbor") {
                c.ring(x,cy-9,3,ink,2);
                c.stroke(x,cy-6,x,cy+10,ink,2);
                c.stroke(x-7,cy-3,x+7,cy-3,ink,2);
                c.stroke(x-10,cy+3,x,cy+10,ink,2);
                c.stroke(x+10,cy+3,x,cy+10,ink,2);
                c.tri(x-12,cy,x-5,cy+2,x-11,cy+6,ink);
                c.tri(x+12,cy,x+5,cy+2,x+11,cy+6,ink);
            } else if (pack.id=="cd") {
                c.ring(x,cy,12,ink); c.ring(x,cy,3,ink);
                c.stroke(x-3,cy-5,x-6,cy-10,ink,2);
                c.stroke(x+3,cy+5,x+6,cy+10,ink,2);
            } else {
                c.quad(x-12,cy-6,x,cy-12,x+12,cy-6,x,cy,ink);
                for (float p : {-1.f,1.f}) {
                    c.stroke(x,cy,x,cy+12,ink,1.6f);
                    c.stroke(x+12*p,cy-6,x+12*p,cy+6,ink,1.6f);
                    c.stroke(x,cy+12,x+12*p,cy+6,ink,1.6f);
                }
            }
            c.text(81,y+22,pack.title,ink,c.bold,190);
            std::string info=ok?("Версия "+pack.version+"    /    "+std::to_string(pack.roads)+" карт"):pack.problem;
            c.text(81,y+46,info,ok?muted:error,c.small,196);
            if (ok) {
                c.ring(292,cy,9,selected?gold:dim);
                if (selected) c.disk(292,cy,5,gold);
            } else {
                c.ring(292,cy,9,error);
                c.center(292,cy,"!",error,c.small);
            }
            c.tip(ok?pack.id+"@"+pack.version+"\n"+app.registry.find(pack.id).root.u8string():pack.problem);
            ImGui::PopID();
        }
        ImGui::EndChild();
        c.offset=0;
        c.draw=ImGui::GetWindowDrawList();
    }

    bool button(const char* id,const char* label,float x,float y,float w,float h,bool primary=false) {
        const bool pressed=c.hit(id,x,y,w,h);
        const bool on=c.hover();
        c.box(x,y,w,h,primary?(on?0xff7dd0ff:gold):(on?line:panel),8);
        if (!primary) c.border(x,y,w,h,on?muted:line,8);
        if (primary) c.tri(x+39,y+16,x+39,y+h-16,x+52,y+h/2,dark);
        c.center(x+w/2+(primary?10:0),y+h/2,label,primary?dark:white,c.bold);
        return pressed;
    }

    void group(float cy,const std::string& label) {
        c.text(left,cy,label,muted,c.small);
        const float x=left+c.width(label,c.small)+14;
        c.box(x,cy,right-x,1,line);
    }

    bool toggle(const char* title,float y,bool& value,const char* hint="",bool enabled=true) {
        ImGui::BeginDisabled(!enabled);
        const bool click=c.hit(title,left,y-18,right-left,36);
        if (click) value=!value;
        const bool hot=c.hover() && enabled;
        c.text(left,y,title,enabled?hot?gold:white:dim,c.body);
        const float x=right-38;
        c.box(x,y-10,38,20,!enabled?panel:value?gold:hot?dim:0xff57493e,10);
        c.disk(x+(value?28:10),y,7,!enabled?dim:value?dark:white);
        c.tip(hint);
        ImGui::EndDisabled();
        return click;
    }

    bool combo(const char* id, const char* title, float y, const std::vector<std::string>& items,
               int& index, float width, bool enabled=true) {
        c.text(left,y,title,enabled?white:dim,c.body);
        const float x=right-width;
        ImGui::BeginDisabled(!enabled);
        ImGui::SetCursorScreenPos(c.pt(x,y-18));
        ImGui::SetNextItemWidth(width*c.scale);
        const bool open=ImGui::BeginCombo(id,items.at(index).c_str(),ImGuiComboFlags_NoArrowButton);
        bool changed=false;
        if (open) {
            for (int i=0;i<static_cast<int>(items.size());++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(items[i].c_str(),index==i)) { index=i; changed=true; }
                if (index==i) ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        const auto color=enabled?(open?gold:white):dim;
        c.stroke(right-25,y-3,right-20,y+2,color,1.8f);
        c.stroke(right-20,y+2,right-15,y-3,color,1.8f);
        return changed;
    }

    void slider(const char* title,float y,double& number,float low,float high,const char* tip,bool percent=false) {
        c.text(left,y,title,white,c.body);
        const float x=right-302;
        ImGui::SetCursorScreenPos(c.pt(x,y-16));
        ImGui::SetNextItemWidth(234*c.scale);
        float value=static_cast<float>(number);
        ImGui::PushID(title);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{10*c.scale,5*c.scale});
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize,12*c.scale);
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha,0.f);
        if (ImGui::SliderFloat("##value",&value,low,high,"",ImGuiSliderFlags_AlwaysClamp|ImGuiSliderFlags_NoInput))
            number=std::round(value*100)/100;
        ImGui::PopStyleVar(3);
        ImGui::PopID();
        const bool hot=c.hover() || ImGui::IsItemActive();
        const float fraction=std::clamp(float(number-low)/(high-low),0.f,1.f);
        const float knob=x+8+218*fraction;
        c.box(x+8,y-2,218,5,line,2);
        if (fraction>.01f) c.box(x+8,y-2,knob-x-8,5,gold,2);
        if (hot) c.disk(knob,y,12,0x4053baff);
        c.disk(knob,y,8,gold);
        c.disk(knob,y,3,dark);
        if (tip) c.tip(tip);
        char valueText[32];
        if (percent) std::snprintf(valueText,sizeof(valueText),"%.0f %%",number*100);
        else std::snprintf(valueText,sizeof(valueText),"%.2f",number);
        c.text(right-c.width(valueText,c.bold),y,valueText,gold,c.bold);
    }

    void graphics(GraphicsUserSettings& options) {
        auto& d=options.display;
        int monitor=d.monitor;
        if (monitor<0 || monitor>=static_cast<int>(displays.size())) {
            monitor=0;
            for (size_t i=0;i<displays.size();++i)
                if (displays[i].primary) monitor=static_cast<int>(i);
        }
        group(148,"ЭКРАН");
        if (combo("##monitor","Монитор",187,names,monitor,337)) {
            d.monitor=monitor;
            d.frameSize=platform::DisplayFrameSize::Monitor;
            d.width=d.height=0;
        }
        DisplayModeList choices;
        auto sizes=modes[monitor];
        if (d.frameSize==platform::DisplayFrameSize::Custom && d.width>=640 && d.height>=480 &&
            std::none_of(sizes.begin(),sizes.end(),[&](Size size){return size.width==d.width && size.height==d.height;}))
            sizes.push_back({d.width,d.height});
        int mode=FillDisplayModes(sizes,displays[monitor],kDisplayLabelsRussian,d.frameSize,d.width,d.height,choices);
        if (combo("##size","Разрешение",232,choices.mItems,mode,337))
            ReadDisplayMode(choices,mode,d.frameSize,d.width,d.height);
        toggle("Оконный режим",275,d.windowed);
        toggle("Вертикальная синхронизация",312,d.vsync);
        group(352,"КАЧЕСТВО ИЗОБРАЖЕНИЯ");
        auto& q=options.quality;
        bool enhanced=q.lighting==DisplaySettings::Lighting::Deferred;
        if (toggle("Улучшенная графика",381,enhanced,"Отложенное освещение, тени и отражения. На OpenGL ES используется классическое освещение."))
            q.lighting=enhanced?DisplaySettings::Lighting::Deferred:DisplaySettings::Lighting::Forward;
        const auto levels=MakeLevelItems(kDisplayLabelsRussian);
        auto& shadow=options.shadows;
        int level=shadow.enabled?static_cast<int>(shadow.quality)+1:0;
        if (combo("##shadows","Тени",421,levels,level,203,enhanced)) {
            shadow.enabled=level>0;
            if (level) shadow.quality=static_cast<ShadowUserSettings::Quality>(level-1);
        }
        auto& refl=options.reflections;
        level=refl.enabled?static_cast<int>(refl.quality)+1:0;
        if (combo("##reflections","Отражения",466,levels,level,203,enhanced)) {
            refl.enabled=level>0;
            if (level) refl.ApplyQuality(static_cast<ReflectionUserSettings::Quality>(level-1));
        }
        toggle("Экранные отражения (SSR)",506,refl.ssr,"",enhanced && refl.enabled);
        toggle("Отражения на машинах",538,refl.paint,"",enhanced && refl.enabled);
        toggle("Максимальная детализация моделей",571,d.noLod,
               "Отключить переключение уровней детализации (LOD) по расстоянию.");
    }

    void gameplay(GameplayValues& values) {
        group(148,"КАМЕРА И УПРАВЛЕНИЕ");
        float y=184;
        for (const auto& row : GameplayRows()) {
            if (row.number==&GameplayValues::trafficDensity) {
                group(423,"ДОРОГА И КАРЬЕРА");
                y=458;
            }
            if (row.number) {
                slider(row.label,y,values.*row.number,row.low,row.high,row.tip);
                if (row.number==&GameplayValues::chaseRotateSpeed) {
                    if (button("original","Как в оригинале",left,255,175,35)) {
                        values.chaseSmoothing=CameraSettings::kOriginalChaseSmoothing;
                        values.chaseRotateSpeed=CameraSettings::kOriginalChaseRotateSpeed;
                    }
                    if (button("standard","По умолчанию",left+186,255,165,35)) {
                        const CameraSettings defaults{};
                        values.chaseSmoothing=defaults.chaseSmoothing;
                        values.chaseRotateSpeed=defaults.chaseRotateSpeed;
                    }
                    y=313;
                } else y+=44;
            } else if (row.flag!=&GameplayValues::earlyTraffic) {
                toggle(row.label,y,values.*row.flag,row.tip);
                y+=37;
            }
            if (row.number==&GameplayValues::trafficDensity) {
                toggle("Полная физика трафика с 150 м",y,values.earlyTraffic);
                y+=37;
            }
        }
    }

    void interfaceOptions(HudSettings& hud) {
        const auto& labels=kDisplayLabelsRussian;
        group(148,"ПРИБОРЫ И СООБЩЕНИЯ");
        slider("Верхняя панель",196,hud.topBarScale,HudSettings::kTopBarScaleMin,HudSettings::kTopBarScaleMax,labels.mTopBarScaleTip,true);
        slider("Боковые панели",249,hud.sideScale,HudSettings::kSideScaleMin,HudSettings::kSideScaleMax,labels.mSideScaleTip,true);
        slider("Строка сообщений",302,hud.bottomScale,HudSettings::kBottomScaleMin,HudSettings::kBottomScaleMax,labels.mBottomScaleTip,true);
        group(358,"КАРТА");
        slider("Размер карты",403,hud.mapSize,HudSettings::kMapSizeMin,HudSettings::kMapSizeMax,labels.mMapSizeTip,true);
        slider("Размер мини-карты",455,hud.minimapSize,HudSettings::kMinimapSizeMin,HudSettings::kMinimapSizeMax,labels.mMinimapSizeTip,true);
        slider("Толщина линий",507,hud.mapLineScale,HudSettings::kMapLineScaleMin,HudSettings::kMapLineScaleMax,labels.mMapLineScaleTip,true);
        slider("Иконки и подписи",559,hud.mapIconScale,HudSettings::kMapIconScaleMin,HudSettings::kMapIconScaleMax,labels.mMapIconScaleTip,true);
    }

    void settings(Package& pack) {
        c.text(left,40,"Настройки игры",white,c.heading);
        if (c.hit("reset",right-137,21,137,37)) {
            if (tab==0) pack.settings.graphics=GraphicsUserSettings{};
            else if (tab==1) {
                gUserSettings=UserSettings{};
                pack.gameplay=GameplayValues::Current();
            } else pack.settings.hud=HudSettings{};
        }
        c.text(right-134,40,"Сбросить вкладку",c.hover()?gold:muted,c.small);
        c.box(left,114,right-left,1,line);
        static constexpr const char* titles[]={"Графика","Геймплей","Интерфейс"};
        for (int i=0;i<3;i++) {
            const float x=left+i*198.f;
            if (c.hit(titles[i],x,65,182,50)) tab=i;
            const auto ink=tab==i?gold:c.hover()?white:muted;
            glyph(x+35,89,i,ink);
            c.text(x+57,89,titles[i],ink,c.bold);
            if (tab==i) c.box(x,112,182,3,gold,1);
        }
        ImGui::PushID(tab);
        if (tab==0) graphics(pack.settings.graphics);
        else if (tab==1) gameplay(pack.gameplay);
        else interfaceOptions(pack.settings.hud);
        ImGui::PopID();
    }

    void frame() {
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("reHT2",nullptr,ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse);
        c.draw=ImGui::GetWindowDrawList();
        c.box(0,0,W,H,bg);
        c.box(0,0,split,bottom,rail);
        packs();
        c.box(split,0,1,bottom,line);
        const bool ready=app.ready();
        if (ready) settings(app.packs[app.selected]);
        else {
            c.text(left,53,"Установка ресурсов",white,c.heading);
            c.text(left,110,"Сначала подготовьте совместимый набор.",white,c.body);
            c.text(left,147,"Укажите каталог через --sets или положите набор в папку sets.",muted,c.body);
            c.text(left,181,"Затем обновите список слева.",muted,c.body);
            if (app.selected>=0) c.text(left,245,app.packs[app.selected].problem,error,c.body,540);
        }

        c.box(0,bottom,W,H-bottom,rail);
        c.box(0,bottom,W,1,line);
        if (ready) {
            auto& show=app.packs[app.selected].settings.graphics.display.showDialog;
            if (c.hit("skip",24,612,310,52)) show=!show;
            c.box(26,627,21,21,show?panel:gold,5);
            c.border(26,627,21,21,c.hover()?white:show?dim:gold,5);
            if (!show) {
                c.stroke(31,637,35,642,dark,2);
                c.stroke(35,642,43,633,dark,2);
            }
            c.text(59,626,"Пропускать при запуске",white,c.body);
#ifdef _WIN32
            c.text(59,650,"Для показа удерживайте Shift при старте",muted,c.small);
#else
            c.text(59,650,"Показать снова с ключом --choose-set",muted,c.small);
#endif
        }
        if (!app.message.empty()) {
            c.text(357,638,app.message,error,c.small,302);
            c.hit("details",357,613,303,50);
            c.tip(app.message);
        } else if (ready) {
            c.disk(387,638,4,green);
            c.text(400,638,"Готово к запуску",muted,c.body);
        }
        if (button("exit","Выход",671,613,113,49)) closed=true;
        const bool popupOpen=ImGui::IsPopupOpen("",ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
        const bool popup=popupOpen || popupWasOpen;
        popupWasOpen=popupOpen;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape,false) && !popup) closed=true;
        bool start=false;
        if (ready) {
            start=button("play","Играть",797,613,161,49,true);
            if (!popup && !ImGui::IsAnyItemActive() && !ImGui::GetIO().NavVisible &&
                (ImGui::IsKeyPressed(ImGuiKey_Enter,false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false)))
                start=true;
        } else {
            c.box(797,613,161,49,panel,8);
            c.center(878,638,"Играть",dim,c.bold);
        }
        ImGui::End();
        if (start && !closed && app.capture.empty()) {
            try { app.play(true); closed=true; }
            catch (const std::exception& e) { app.message=e.what(); }
            catch (const base::Diagnostic& d) { app.message=d.field+" "+d.reason; }
        }
    }
};

// The launcher uses a single font atlas. SDL's renderer also works without a desktop GL context.
void render(SDL_Renderer* renderer, SDL_Texture* font) {
    auto& data=*ImGui::GetDrawData();
    const float sx=data.FramebufferScale.x, sy=data.FramebufferScale.y;
    SDL_SetRenderDrawColor(renderer,20,25,33,255);
    SDL_RenderClear(renderer);
    std::vector<SDL_Vertex> vertices;
    for (const auto* list : data.CmdLists) {
        vertices.clear();
        vertices.reserve(list->VtxBuffer.Size);
        for (const auto& v : list->VtxBuffer) {
            const auto ink=ImGui::ColorConvertU32ToFloat4(v.col);
            vertices.push_back({{v.pos.x*sx,v.pos.y*sy},{ink.x,ink.y,ink.z,ink.w},{v.uv.x,v.uv.y}});
        }
        for (const auto& cmd : list->CmdBuffer) {
            if (!cmd.ElemCount) continue;
            const auto clip=cmd.ClipRect;
            SDL_Rect rect{int(clip.x*sx),int(clip.y*sy),int((clip.z-clip.x)*sx),int((clip.w-clip.y)*sy)};
            if (rect.w<1 || rect.h<1) continue;
            SDL_SetRenderClipRect(renderer,&rect);
            const auto* v=vertices.data()+cmd.VtxOffset;
            constexpr auto stride=sizeof(SDL_Vertex);
            if (!SDL_RenderGeometryRaw(renderer,font,&v->position.x,stride,&v->color,stride,&v->tex_coord.x,stride,
                int(vertices.size()-cmd.VtxOffset),list->IdxBuffer.Data+cmd.IdxOffset,cmd.ElemCount,sizeof(ImDrawIdx)))
                throw std::runtime_error(SDL_GetError());
        }
    }
    SDL_SetRenderClipRect(renderer,nullptr);
}

ImFont* typeface(float pixels, bool bold) {
    ImFontConfig spec;
    spec.FontDataOwnedByAtlas=false;
    if (bold) spec.FontBuilderFlags=ImGuiFreeTypeBuilderFlags_Bold;
    auto* atlas=ImGui::GetIO().Fonts;
    auto* face=atlas->AddFontFromMemoryTTF(const_cast<uint8*>(kNotoSansRegular),kNotoSansRegularSize,
                                           std::round(pixels),&spec,atlas->GetGlyphRangesCyrillic());
    if (!face) throw std::runtime_error("Не удалось загрузить Noto Sans");
    return face;
}

void style(float scale) {
    auto& s=ImGui::GetStyle();
    s.WindowPadding={0,0};
    s.FramePadding={13,8};
    s.ItemSpacing={8,6};
    s.ScrollbarSize=10;
    s.FrameRounding=s.PopupRounding=6;
    s.WindowBorderSize=0;
    s.Colors[ImGuiCol_WindowBg]=ImGui::ColorConvertU32ToFloat4(bg);
    s.Colors[ImGuiCol_Text]=ImGui::ColorConvertU32ToFloat4(white);
    s.Colors[ImGuiCol_PopupBg]=ImGui::ColorConvertU32ToFloat4(panel);
    s.Colors[ImGuiCol_FrameBg]=ImGui::ColorConvertU32ToFloat4(panel);
    s.Colors[ImGuiCol_FrameBgHovered]=ImGui::ColorConvertU32ToFloat4(line);
    s.Colors[ImGuiCol_FrameBgActive]=ImGui::ColorConvertU32ToFloat4(line);
    s.Colors[ImGuiCol_Header]=ImGui::ColorConvertU32ToFloat4(0xff3d434a);
    s.Colors[ImGuiCol_HeaderHovered]=ImGui::ColorConvertU32ToFloat4(0xff495265);
    s.Colors[ImGuiCol_HeaderActive]=s.Colors[ImGuiCol_HeaderHovered];
    s.Colors[ImGuiCol_CheckMark]=ImGui::ColorConvertU32ToFloat4(gold);
    s.Colors[ImGuiCol_SliderGrab]=s.Colors[ImGuiCol_CheckMark];
    s.Colors[ImGuiCol_SliderGrabActive]=s.Colors[ImGuiCol_Text];
    s.ScaleAllSizes(scale);
}

struct Window {
    SDL_Window* window=nullptr;
    SDL_Renderer* renderer=nullptr;
    SDL_Texture* font=nullptr;
    bool input=false;
    ~Window() {
        if (input) ImGui_ImplSDL3_Shutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        if (font) SDL_DestroyTexture(font);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
    }

    Canvas open(bool capture) {
        if (!platform::EnsureSdlVideo()) throw std::runtime_error(SDL_GetError());
        const auto display=SDL_GetPrimaryDisplay();
        SDL_Rect area{};
        const float target=std::max(1.f,SDL_GetDisplayContentScale(display));
        const float scale=capture || !SDL_GetDisplayUsableBounds(display,&area) ? 1.f :
            std::max(.55f,std::min({target,(area.w-16.f)/W,(area.h-56.f)/H}));
        window=SDL_CreateWindow("reHT2  ·  Параметры запуска",int(W*scale),int(H*scale),
                                SDL_WINDOW_HIDDEN|SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (!window) throw std::runtime_error(SDL_GetError());
        // Match the three stripes of the wordmark in the taskbar and title bar.
        if (auto* icon=SDL_CreateSurface(64,64,SDL_PIXELFORMAT_RGBA32)) {
            SDL_FillSurfaceRect(icon,nullptr,SDL_MapSurfaceRGB(icon,20,25,33));
            const auto ink=SDL_MapSurfaceRGB(icon,255,186,83);
            for (int i=0;i<3;i++) for (int y=0;y<36;y++) {
                SDL_Rect bar{21+i*12-y/2,14+y,9,1};
                SDL_FillSurfaceRect(icon,&bar,ink);
            }
            SDL_SetWindowIcon(window,icon);
            SDL_DestroySurface(icon);
        }
        renderer=SDL_CreateRenderer(window,capture?"software":nullptr);
        if (!renderer) throw std::runtime_error(SDL_GetError());
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        auto& io=ImGui::GetIO();
        io.IniFilename=io.LogFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        const float density=std::max(1.f,SDL_GetWindowPixelDensity(window));
        io.FontGlobalScale=1/density;
        const float pixels=scale*density;
        Canvas c{scale,typeface(18*pixels,false),typeface(15*pixels,false),typeface(18*pixels,true),
                 typeface(25*pixels,true),typeface(39*pixels,true)};
        style(scale);
        input=ImGui_ImplSDL3_InitForSDLRenderer(window,renderer);
        if (!input) throw std::runtime_error(SDL_GetError());
        unsigned char* raw=nullptr;
        int w,h;
        io.Fonts->GetTexDataAsRGBA32(&raw,&w,&h);
        font=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,w,h);
        if (!font || !SDL_UpdateTexture(font,nullptr,raw,4*w) || !SDL_SetTextureBlendMode(font,SDL_BLENDMODE_BLEND))
            throw std::runtime_error(SDL_GetError());
        SDL_SetTextureScaleMode(font,SDL_SCALEMODE_LINEAR);
        io.Fonts->SetTexID(1);
        return c;
    }
};
} // namespace

int show(Launcher& app) {
    const bool capture=!app.capture.empty();
    if (capture) fs::create_directories(app.capture);
    Window window;
    Screen screen{app,window.open(capture)};
    screen.monitors();
    for (int frame=0;!screen.closed;++frame) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return 0;
            if (event.type==SDL_EVENT_DISPLAY_ADDED || event.type==SDL_EVENT_DISPLAY_REMOVED) screen.monitors();
            ImGui_ImplSDL3_ProcessEvent(&event);
        }
        if (SDL_GetWindowFlags(window.window)&SDL_WINDOW_MINIMIZED) {
            SDL_WaitEventTimeout(nullptr,100);
            continue;
        }
        if (capture) screen.tab=frame/2;
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        screen.frame();
        ImGui::Render();
        render(window.renderer,window.font);
        if (capture && frame%2==1) {
            static const char* names[]={"graphics.png","gameplay.png","interface.png"};
            const auto path=app.capture/names[screen.tab];
            auto* surface=SDL_RenderReadPixels(window.renderer,nullptr);
            if (!surface) throw std::runtime_error(SDL_GetError());
            const bool saved=SDL_SavePNG(surface,path.u8string().c_str());
            SDL_DestroySurface(surface);
            if (!saved) throw std::runtime_error(SDL_GetError());
            if (screen.tab==2) break;
        }
        SDL_RenderPresent(window.renderer);
        if (frame==0 && !capture) SDL_ShowWindow(window.window);
        if (!capture) SDL_WaitEventTimeout(nullptr,16);
    }
    return 0;
}
} // namespace reht2::launcher
