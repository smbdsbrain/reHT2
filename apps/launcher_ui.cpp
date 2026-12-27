
#include "launcher.hpp"
#include "game_set.hpp"
#include <array>
#include <chrono>
#include <cstring>
#include <future>
#include <mutex>
#include <optional>
#include <memory>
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

extern const uint8 kPass[];
extern const uint32 kPassSize;
extern const uint8 kBadge[];
extern const uint32 kBadgeSize;
extern const uint8 kLatin[];
extern const uint32 kLatinSize;
extern const uint8 kCyrillic[];
extern const uint32 kCyrillicSize;

namespace reht2::launcher {
namespace {
constexpr int W=1060, H=782;
constexpr float split=329, left=357, right=1024, bottom=696;
constexpr ImU32 bg=0xff171410, rail=0xff181612, panel=0xff312c28, line=0xff514a43;
constexpr ImU32 white=0xfff8f6f3, muted=0xffb7a89c, dim=0xff948477;
constexpr ImU32 gold=0xff48bfff, dark=0xff1c1813, green=0xff79d59b, error=0xff8181fa;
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
    void gradient(float x,float y,float w,float h,Color top,Color low) const {
        draw->AddRectFilledMultiColor(pt(x,y),pt(x+w,y+h),top,top,low,low);
    }
    void plate(float x,float y,float w,float h,bool yellow=false,bool hot=false) const {
        box(x,y+2,w,h,0x99000000,5);
        box(x,y,w,h,0xff0a0908,5);
        box(x+1,y+1,w-2,h-2,yellow?0xff349dea:0xff414041,4);
        gradient(x+2,y+2,w-4,h/2-2,yellow?0xff79daff:0xff4c4a45,yellow?0xff39baff:0xff32302c);
        gradient(x+2,y+h/2,w-4,h/2-2,yellow?0xff25a5f1:0xff292622,yellow?0xff46beff:0xff34322d);
        box(x+3,y+1,w-6,1,yellow?0xffc7f1ff:0x50ffffff);
        if (hot) { box(x+1,y+1,w-2,h-2,0x1affffff,4); border(x,y,w,h,gold,5); }
    }
    void bolt(float x,float y) const {
        disk(x,y+1,5,0xff6f7473);
        disk(x,y,5,0xff0b0c0a);
        disk(x,y,3.8f,0xff595851);
        stroke(x-2.7f,y+2.7f,x+2.7f,y-2.7f,dark,1.8f);
    }
};

enum class Browse { Steam, Gog, Cd, Iso, Root };
struct Pick {
    Browse kind;
    std::string path, error;
};
struct Inbox {
    std::mutex guard;
    std::optional<Pick> result;
};
struct PendingPick {
    std::shared_ptr<Inbox> inbox;
    Browse kind;
};
void SDLCALL chosen(void* opaque,const char* const* list,int) {
    std::unique_ptr<PendingPick> pick(static_cast<PendingPick*>(opaque));
    std::lock_guard<std::mutex> lock(pick->inbox->guard);
    pick->inbox->result=Pick{pick->kind,list&&*list?*list:"",list?"":SDL_GetError()};
}

void panorama(const Canvas& c) {
    c.draw->AddImage(2,c.pt(0,0),c.pt(W,151),{0,.248f},{1,.676f});
    c.draw->AddRectFilledMultiColor(c.pt(0,0),c.pt(660,151),0x6b0b0804,0,0,0x9b0b0804);
    c.draw->AddImage(3,c.pt(28,20),c.pt(293,102));
    c.text(37,118,"Открытый движок для «Дальнобойщиков 2»",white,c.bold);
    c.gradient(0,150,W,3,0xff090806,0xffa3adb0);
    c.gradient(0,153,W,5,0xff4b5055,0xff070809);
}

void open_profile(const fs::path& path) {
    if (!fs::is_directory(path)) throw std::runtime_error("Сначала сохраните настройки набора");
    const auto name=fs::canonical(path).generic_u8string();
    std::string uri="file://";
    if (name.front()!='/') uri+='/';
    for (unsigned char ch:name) {
        if ((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||std::strchr("/:-._~",ch))
            uri+=static_cast<char>(ch);
        else {
            const char hex[]="0123456789ABCDEF";
            uri+='%'; uri+=hex[ch/16]; uri+=hex[ch%16];
        }
    }
    if (!SDL_OpenURL(uri.c_str())) throw std::runtime_error(SDL_GetError());
}

struct Screen {
    Launcher& app;
    Canvas c;
    SDL_Window* window;
    std::vector<platform::MonitorInfo> displays;
    std::vector<std::vector<Size>> modes;
    std::vector<std::string> names;
    int tab=4;
    bool closed=false, popupWasOpen=false;
    int truckGroup=-1;
    std::array<std::array<char,4097>,3> locations{};
    std::vector<SteamInstallation> steam;
    int library=0;
    SteamInstallation found;
    bool browsing=false;
    std::shared_ptr<Inbox> inbox=std::make_shared<Inbox>();
    std::future<std::string> importing;
    std::string notice;
    bool waiting() const { return browsing || importing.valid(); }

    void location(int i,const std::string& value) {
        if (value.size()>=locations[i].size()) throw std::runtime_error("Слишком длинный путь");
        SDL_strlcpy(locations[i].data(),value.c_str(),locations[i].size());
        if (i==0) found=steam_installation(fs::u8path(value));
    }

    void scan() {
        steam=locate_steam();
        library=0;
        if (!steam.empty()) location(0,steam[0].path.u8string());
        else found=steam_installation(fs::u8path(locations[0].data()));
    }

    void browse(Browse kind) {
        if (waiting()) return;
        static const SDL_DialogFileFilter filter[]={{"Образ CD (ISO)","iso"},{"Все файлы","*"}};
        auto* pick=new PendingPick{inbox,kind};
        browsing=true;
        if (kind==Browse::Iso) SDL_ShowOpenFileDialog(chosen,pick,window,filter,2,nullptr,false);
        else SDL_ShowOpenFolderDialog(chosen,pick,window,nullptr,false);
    }

    void poll() {
        std::optional<Pick> result;
        {
            std::lock_guard<std::mutex> lock(inbox->guard);
            result.swap(inbox->result);
        }
        if (result) {
            browsing=false;
            app.message=result->error;
            notice.clear();
            if (!result->path.empty()) {
                if (result->kind==Browse::Root) {
                    const auto id=app.selected<0?"":app.packs[app.selected].id;
                    app.add_root(fs::u8path(result->path));
                    app.discover(id);
                } else location(std::min(2,static_cast<int>(result->kind)),result->path);
            }
        }
        if (importing.valid() && importing.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto id=importing.get();
            app.discover(id);
            if (app.ready() && app.packs[app.selected].id==id) {
                notice="Импорт завершён. Набор выбран.";
                truckGroup=-1;
            }
        }
    }

    void monitors() {
        displays=platform::EnumerateMonitors();
        if (displays.empty()) throw std::runtime_error("Не найден монитор");
        names=MakeMonitorItems(displays,kDisplayLabelsRussian);
        modes.clear();
        for (const auto& monitor : displays) modes.push_back(platform::EnumerateDisplayModes(monitor));
    }

    void packs() {
        c.text(25,190,"Наборы ресурсов",white,c.heading);
        if (c.hit("reload",274,172,40,36)) {
            const std::string id=app.selected<0?"":app.packs[app.selected].id;
            app.discover(id);
            scan();
            notice.clear();
            truckGroup=-1;
        }
        const auto refresh=c.hover()?gold:muted;
        c.draw->PathArcTo(c.pt(294,190),8*c.scale,-.3f,4.9f,30);
        c.draw->PathStroke(refresh,0,1.8f*c.scale);
        c.tri(293,179,299,182,293,186,refresh);
        c.tip("Перечитать каталоги наборов, профили и библиотеки Steam");
        c.box(18,220,299,350,0xff0c0c09,6);
        c.border(18,220,299,350,line,6);
        ImGui::SetCursorScreenPos(c.pt(19,222));
        ImGui::BeginChild("packs",ImVec2(297*c.scale,346*c.scale),ImGuiChildFlags_None,ImGuiWindowFlags_NoBackground);
        c.draw=ImGui::GetWindowDrawList();
        c.offset=-ImGui::GetScrollY();
        if (app.packs.empty()) {
            c.text(37,262,"Нет установленных наборов",white,c.bold);
            c.text(37,302,"Импортируйте свою копию игры",muted,c.body);
            c.text(37,325,"или добавьте готовый набор.",muted,c.body);
        }
        for (int i=0;i<static_cast<int>(app.packs.size());++i) {
            const auto& pack=app.packs[i];
            const auto& source=app.registry.find(pack.id);
            float y=226+68.f*i;
            const bool ok=pack.problem.empty();
            ImGui::PushID(i);
            if (c.hit("pack",24,y,284,64) && ok) {
                app.selected=i;
                app.message.clear();
                notice.clear();
                truckGroup=-1;
            }
            const bool selected=i==app.selected && ok;
            const bool hot=c.hover();
            c.gradient(24,y,284,64,selected?0xff343e49:0xff343230,selected?0xff21262b:0xff22211f);
            c.border(24,y,284,64,selected?gold:hot?muted:0xff484845,4,selected?1.5f:1.f);
            if (selected) c.box(24,y+1,4,62,gold,2);
            const auto ink=selected?gold:ok?white:dim;
            const float x=48,cy=y+32;
            c.disk(x,cy,9,0xff0d0e0e);
            c.ring(x,cy,9,selected?gold:dim,1.5f);
            if (selected) c.disk(x,cy,5,gold);
            if (!ok) c.center(x,cy,"!",error,c.small);
            c.text(69,y+20,pack.title,ink,c.logo,217);
            std::string info=pack.problem;
            if (ok) {
                if (source.steam_build) info="BuildID "+pack.version;
                else if (pack.edition=="steam") info="Импорт без BuildID";
                else if (pack.edition=="gog") info="Установленная копия";
                else if (pack.edition=="cd") info="Диск или образ";
                else if (pack.edition=="harbor") info="Северный порт";
                else info=pack.id+" · "+pack.version;
            }
            c.text(69,y+46,info,ok?muted:error,c.small,225);
            c.tip(ok?source.root.u8string():pack.problem);
            ImGui::PopID();
        }
        ImGui::EndChild();
        c.offset=0;
        c.draw=ImGui::GetWindowDrawList();
        if (button("mount","+  Добавить готовый набор",19,582,298,39)) browse(Browse::Root);
        if (app.ready()) {
            auto& pack=app.packs[app.selected];
            c.text(24,647,"Профиль",muted,c.small);
            if (c.hit("folder",152,632,159,27)) {
                try { open_profile(pack.profile); } catch (const std::exception& e) { app.message=e.what(); }
            }
            c.text(190,647,"Открыть папку",c.hover()?white:gold,c.bold);
            c.text(24,672,pack.saves?"Файлы сохранений · "+std::to_string(pack.saves):"Сохранений пока нет",white,c.small,284);
            c.hit("profile",24,661,285,23);
            c.tip(pack.profile.u8string()+"\nЗдесь хранятся сохранения и настройки выбранного набора.");
        }
    }

    bool button(const char* id,const char* label,float x,float y,float w,float h,bool primary=false) {
        const bool pressed=c.hit(id,x,y,w,h);
        c.plate(x,y,w,h,primary,c.hover());
        c.center(x+w/2,y+h/2,label,primary?dark:white,c.bold);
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
        c.box(x,y-10,38,20,!enabled?panel:value?gold:hot?dim:0xff645d56,10);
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

    void sources() {
        static constexpr const char* labels[]={"Steam","GOG","CD"};
        static constexpr const char* keys[]={"steam","gog","cd"};
        for (int i=0;i<3;i++) {
            ImGui::PushID(90+i);
            const float top=151+i*111.f;
            c.text(left,top,labels[i],white,c.logo);
            if (i==0) {
                std::string info=found.build.empty()?"Укажите каталог игры в steamapps/common":
                                  found.ready?"Обнаружена сборка "+found.build:"Обновляется в Steam";
                c.text(left+76,top,info,found.ready?green:muted,c.body);
                if (steam.size()>1 && button("library","Другая библиотека",right-176,top-16,176,32)) {
                    library=(library+1)%int(steam.size());
                    location(0,steam[library].path.u8string());
                }
            } else c.text(left+76,top,i==1?"Папка установленной игры":"Корень диска, папка или ISO с Joliet",muted,c.body);
            const float y=top+29;
            const float width=right-left-(i==2?315:235);
            ImGui::SetCursorScreenPos(c.pt(left,y));
            ImGui::SetNextItemWidth(width*c.scale);
            if (ImGui::InputTextWithHint("##path",i==2?"Путь к диску или образу":"Путь к игре",locations[i].data(),locations[i].size()) && !i)
                found=steam_installation(fs::u8path(locations[0].data()));
            c.tip(locations[i].data());
            if (button("browse","Папка",left+width+8,y,87,36)) browse(static_cast<Browse>(i));
            if (i==2 && button("iso","ISO",left+width+102,y,74,36)) browse(Browse::Iso);
            const std::string key=keys[i];
            const auto id=found.build.empty()||i!=0?key:"steam@"+found.build;
            auto installed=std::find_if(app.packs.begin(),app.packs.end(),[&](const auto& pack) {
                return pack.id==id && pack.problem.empty() &&
                       ((i==0 && !found.build.empty()) || app.registry.find(id).root.parent_path()==app.store());
            });
            const bool exists=installed!=app.packs.end();
            const bool selected=exists && installed-app.packs.begin()==app.selected;
            if (button("add",selected?"Выбрано":exists?"Выбрать":"Импорт",right-132,y,132,36)) {
                app.message.clear();
                notice.clear();
                if (exists) {
                    app.selected=int(installed-app.packs.begin());
                    truckGroup=-1;
                } else if (!locations[i][0]) browse(static_cast<Browse>(i));
                else {
                    auto path=fs::absolute(fs::u8path(locations[i].data()));
                    importing=std::async(std::launch::async,install_source,app.store(),key,path,
                                          i==0?found.build:std::string{});
                }
            }
            c.box(left,y+58,right-left,1,line);
            ImGui::PopID();
        }
        c.text(left,484,"Хранение наборов",white,c.logo);
        c.text(left,515,"Каждая сборка Steam хранится отдельно. Для отката выберите её слева.",muted,c.body);
        c.text(left,542,"Исходные файлы нужны только при импорте. Для него требуется Python 3.9+.",muted,c.body);
        c.text(left,572,app.store().u8string(),gold,c.small,right-left-5);
        c.hit("storage",left,559,right-left,26);
        c.tip(app.store().u8string());
    }

    void truckOptions(Package& pack) {
        if (pack.truck.empty()) {
            c.text(left,180,"Параметры truck.ini доступны после импорта в набор v3.",white,c.body);
            return;
        }
        std::vector<std::string> sections;
        int primary=0;
        for (const auto& section:pack.truck) {
            if (game::fold(section.name)=="effects") primary=int(sections.size());
            sections.push_back(section.name);
        }
        if (truckGroup<0 || truckGroup>=int(sections.size())) truckGroup=primary;
        bool reset=combo("##section","Раздел truck.ini",152,sections,truckGroup,346);
        c.text(left,194,"Значения сохраняются только в вашем профиле. Устаревшие ключи могут не действовать.",muted,c.small);
        auto& section=pack.truck[truckGroup];
        ImGui::SetCursorScreenPos(c.pt(left,218));
        ImGui::BeginChild("values",ImVec2((right-left)*c.scale,362*c.scale),ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground);
        if (reset) ImGui::SetScrollY(0);
        const float origin=c.offset;
        c.offset-=ImGui::GetScrollY();
        c.draw=ImGui::GetWindowDrawList();
        static const std::map<std::string,std::string> names={
            {"autgb","Автоматическая КПП"},{"sfxvol","Громкость эффектов"},{"midivol","Громкость музыки"},
            {"engvol","Громкость двигателя"},{"skivol","Громкость шин"},{"sound","Звук"},
            {"joystick","Джойстик"},{"xres","Ширина"},{"yres","Высота"},{"fullscreen","Полный экран"},
            {"detail","Детализация"},{"fog","Туман"},{"steering_sence","Чувствительность руля"},
            {"timestart","Начало дня"},{"trafs","Трафик"},{"lastp","Последний водитель"},
            {"invert_x","Инверсия X"},{"invert_y","Инверсия Y"},{"invert_xy","Поменять оси"},
            {"aicar","Машины ИИ"},{"arcad","Аркада"},{"lastplayer","Последний игрок"},
            {"sens","Чувствительность"},{"power","Сила"},{"days","Длина дня"},{"weats","Погода"},
            {"video","Видеорежим меню"},{"ambient","Фоновое освещение"},{"logo","Эмблема"},{"photo","Фото"}
        };
        int n=0;
        for (auto& [key,value]:section.entries) {
            const float y=240+47.f*n;
            ImGui::PushID(n++);
            const auto lookup=game::fold(key);
            const auto label=names.find(lookup);
            c.text(left+3,y,label==names.end()?key:label->second,white,c.body,229);
            if (label!=names.end()) c.text(left+242,y,key,muted,c.small,122);
            c.box(left,y+22,right-left-20,1,line);
            ImGui::SetCursorScreenPos(c.pt(right-290,y-17));
            ImGui::SetNextItemWidth(268*c.scale);
            if (value=="on" || value=="off") {
                int index=value=="on";
                if (ImGui::Combo("##switch",&index,"Выкл.\0Вкл.\0")) {
                    value=index?"on":"off";
                    pack.truckEdited=true;
                }
            } else {
                char buffer[4097];
                SDL_strlcpy(buffer,value.c_str(),sizeof(buffer));
                if (ImGui::InputText("##field",buffer,sizeof(buffer))) {
                    value=buffer;
                    pack.truckEdited=true;
                }
            }
            c.tip(section.name+" / "+key);
            ImGui::PopID();
        }
        ImGui::EndChild();
        c.offset=origin;
        c.draw=ImGui::GetWindowDrawList();
    }

    void settings() {
        const bool ready=app.ready();
        if (!ready) tab=4;
        static constexpr const char* titles[]={"Графика","Геймплей","Интерфейс","truck.ini","Источники"};
        static constexpr int order[]={4,0,1,2,3};
        float x=left;
        c.box(left,214,right-left,1,line);
        for (const int index:order) {
            const bool enabled=ready || index==4;
            const float width=c.width(titles[index],c.logo)+23;
            if (c.hit(titles[index],x,165,width,49) && enabled) { tab=index;notice.clear();app.message.clear(); }
            const auto ink=!enabled?dim:tab==index?white:c.hover()?gold:muted;
            c.center(x+width/2,189,titles[index],ink,c.logo);
            if (tab==index) c.gradient(x,212,width,4,0xff80dcff,0xff1a94ed);
            x+=width+9;
        }
        if (ready && tab!=4) {
            auto& pack=app.packs[app.selected];
            if (c.hit("reset",right-76,173,76,33)) {
                if (tab==0) pack.settings.graphics=GraphicsUserSettings{};
                if (tab==1) {
                    gUserSettings=UserSettings{};
                    pack.gameplay=GameplayValues::Current();
                }
                if (tab==2) pack.settings.hud=HudSettings{};
                if (tab==3) { pack.truck=pack.defaults; pack.truckEdited=true; truckGroup=-1; }
            }
            c.text(right-68,190,"Сбросить",c.hover()?gold:muted,c.small);
            c.tip("Вернуть исходные значения этой вкладки");
        }
        c.offset=104*c.scale;
        ImGui::PushID(tab);
        if (tab==4) sources();
        else {
            auto& pack=app.packs[app.selected];
            ImGui::PushID(pack.id.c_str());
            if (tab==0) graphics(pack.settings.graphics);
            if (tab==1) gameplay(pack.gameplay);
            if (tab==2) interfaceOptions(pack.settings.hud);
            if (tab==3) truckOptions(pack);
            ImGui::PopID();
        }
        ImGui::PopID();
        c.offset=0;
    }

    void frame() {
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("reHT2",nullptr,ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse);
        c.draw=ImGui::GetWindowDrawList();
        c.gradient(0,0,W,H,0xff292520,bg);
        c.gradient(0,158,split,bottom-158,0xff262422,rail);
        c.box(split,158,1,bottom-158,line);
        panorama(c);
        ImGui::BeginDisabled(waiting());
        packs();
        settings();
        const bool ready=app.ready();
        c.gradient(0,bottom,W,H-bottom,0xff3d3b39,0xff1d1b19);
        for (int i=1;i<H-bottom;i+=3) c.box(0,bottom+i,W,1,0x13000000);
        c.box(0,bottom,W,1,0xff696866);
        for (int dx:{12,W-12}) for (int y:{int(bottom+12),H-12}) c.bolt(dx,y);
        if (ready) {
            auto& show=app.packs[app.selected].settings.graphics.display.showDialog;
            if (c.hit("skip",26,712,260,52)) show=!show;
            c.box(30,727,22,22,show?rail:gold,3);
            c.border(30,727,22,22,c.hover()?white:show?dim:gold,3);
            if (!show) { c.stroke(35,737,39,742,dark,2); c.stroke(39,742,48,731,dark,2); }
            c.text(64,727,"Пропускать при запуске",white,c.body);
#ifdef _WIN32
            c.text(64,749,"Вернуть окно · Shift при старте",muted,c.small);
#else
            c.text(64,749,"Вернуть окно · --choose-set",muted,c.small);
#endif
        }
        if (waiting()) {
            c.text(309,739,importing.valid()?"Импорт и проверка данных...":"Выбор пути...",gold,c.body);
        } else if (!app.message.empty()) {
            c.text(299,739,app.message,error,c.small,314);
            c.hit("details",299,716,316,48);
            c.tip(app.message);
        } else if (!notice.empty()) c.text(298,739,notice,green,c.body,312);
        else if (ready) {
            auto& pack=app.packs[app.selected];
            c.disk(339,739,5,green);
            c.text(353,739,pack.title+(app.registry.find(pack.id).steam_build?" · "+pack.version:"")+" · Готово",white,c.body,256);
        }

        const bool popupOpen=ImGui::IsPopupOpen("",ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel);
        const bool popup=popupOpen || popupWasOpen;
        popupWasOpen=popupOpen;
        if (button("exit","Выход",628,715,98,46)) closed=true;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape,false) && !popup && !waiting() && !ImGui::GetIO().WantTextInput) closed=true;
        ImGui::BeginDisabled(!ready);
        const bool saveOnly=button("save","Сохранить",737,715,128,46);
        bool start=button("play","Играть",876,715,148,46,true);
        ImGui::EndDisabled();
        if (!ready) c.box(737,715,287,46,0x990c0906,5);
        if (tab<3 && !popup && !ImGui::IsAnyItemActive() && !ImGui::GetIO().NavVisible &&
            (ImGui::IsKeyPressed(ImGuiKey_Enter,false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false)))
            start=true;
        ImGui::EndDisabled();
        ImGui::End();
        if (ready && !waiting() && !closed && app.capture.empty()) {
            if (start) { app.play(true);closed=true; }
            if (saveOnly) { app.persist();notice="Настройки сохранены";app.message.clear(); }
        }
    }
};

// The launcher uses a single font atlas. SDL's renderer also works without a desktop GL context.
void render(SDL_Renderer* renderer, SDL_Texture* font, SDL_Texture* pass, SDL_Texture* badge) {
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
            auto* texture=cmd.GetTexID()==2?pass:cmd.GetTexID()==3?badge:font;
            if (!SDL_RenderGeometryRaw(renderer,texture,&v->position.x,stride,&v->color,stride,&v->tex_coord.x,stride,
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

ImFont* oswald(float pixels) {
    auto* atlas=ImGui::GetIO().Fonts;
    ImFontConfig spec;
    spec.FontDataOwnedByAtlas=false;
    const auto size=std::round(pixels);
    auto* face=atlas->AddFontFromMemoryTTF(const_cast<uint8*>(kLatin),kLatinSize,size,&spec,atlas->GetGlyphRangesDefault());
    spec.MergeMode=true;
    atlas->AddFontFromMemoryTTF(const_cast<uint8*>(kCyrillic),kCyrillicSize,size,&spec,atlas->GetGlyphRangesCyrillic());
    return face;
}

SDL_Texture* artwork(SDL_Renderer* renderer,const uint8* data,uint32 size) {
    auto* surface=SDL_LoadPNG_IO(SDL_IOFromConstMem(data,size),true);
    if (!surface) throw std::runtime_error(SDL_GetError());
    auto* texture=SDL_CreateTextureFromSurface(renderer,surface);
    SDL_DestroySurface(surface);
    if (!texture) throw std::runtime_error(SDL_GetError());
    SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);
    return texture;
}

void style(float scale) {
    auto& s=ImGui::GetStyle();
    s.WindowPadding={0,0};
    s.FramePadding={13,8};
    s.ItemSpacing={8,6};
    s.ScrollbarSize=10;
    s.FrameRounding=s.PopupRounding=3;
    s.WindowBorderSize=0;
    s.Colors[ImGuiCol_WindowBg]=ImGui::ColorConvertU32ToFloat4(bg);
    s.Colors[ImGuiCol_Text]=ImGui::ColorConvertU32ToFloat4(white);
    s.Colors[ImGuiCol_PopupBg]=ImGui::ColorConvertU32ToFloat4(panel);
    s.Colors[ImGuiCol_FrameBg]=ImGui::ColorConvertU32ToFloat4(panel);
    s.Colors[ImGuiCol_FrameBgHovered]=ImGui::ColorConvertU32ToFloat4(line);
    s.Colors[ImGuiCol_FrameBgActive]=ImGui::ColorConvertU32ToFloat4(line);
    s.Colors[ImGuiCol_Button]=ImGui::ColorConvertU32ToFloat4(line);
    s.Colors[ImGuiCol_ButtonHovered]=ImGui::ColorConvertU32ToFloat4(0xff506676);
    s.Colors[ImGuiCol_ButtonActive]=s.Colors[ImGuiCol_ButtonHovered];
    s.Colors[ImGuiCol_TextSelectedBg]={.92f,.65f,.2f,.37f};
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
    SDL_Texture *font=nullptr, *pass=nullptr, *badge=nullptr;
    bool input=false;
    ~Window() {
        if (input) ImGui_ImplSDL3_Shutdown();
        if (ImGui::GetCurrentContext()) ImGui::DestroyContext();
        if (badge) SDL_DestroyTexture(badge);
        if (pass) SDL_DestroyTexture(pass);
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
        pass=artwork(renderer,kPass,kPassSize);
        badge=artwork(renderer,kBadge,kBadgeSize);
        Canvas c{scale,typeface(19*pixels,false),typeface(16*pixels,false),oswald(22*pixels),
                 oswald(32*pixels),oswald(25*pixels)};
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
    Screen screen{app,window.open(capture),window.window};
    screen.scan();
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
        try { screen.poll(); } catch (const std::exception& e) { app.message=e.what(); }
        if (capture) screen.tab=frame/2;
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        try { screen.frame(); }
        catch (const std::exception& e) { app.message=e.what(); }
        catch (const base::Diagnostic& d) { app.message=d.field+" "+d.reason; }
        ImGui::Render();
        render(window.renderer,window.font,window.pass,window.badge);
        if (capture && frame%2==1) {
            static const char* names[]={"graphics.png","gameplay.png","interface.png","truck.png","sources.png"};
            const auto path=app.capture/names[frame/2];
            auto* surface=SDL_RenderReadPixels(window.renderer,nullptr);
            if (!surface) throw std::runtime_error(SDL_GetError());
            const bool saved=SDL_SavePNG(surface,path.u8string().c_str());
            SDL_DestroySurface(surface);
            if (!saved) throw std::runtime_error(SDL_GetError());
            if (frame/2==4) break;
        }
        SDL_RenderPresent(window.renderer);
        if (frame==0 && !capture) SDL_ShowWindow(window.window);
        if (!capture) SDL_WaitEventTimeout(nullptr,16);
    }
    return 0;
}
} // namespace reht2::launcher
