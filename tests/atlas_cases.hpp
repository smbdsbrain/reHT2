// Synthetic fixtures shared with test_scene. No files or graphics context.
using namespace fixture;
using V=model::VisualModel;
using Node=B3dNode;

Node part(unsigned kind,std::string text={}) {
    Node n{};
    n.kind=kind;
    n.name=std::move(text);
    return n;
}
Node polygon(unsigned frame=0,float x=0) {
    auto n=part(8);
    n.frame=frame;
    Triangle t{};
    t.corners[0].position={x,0,0};
    t.corners[1].position={x,2,0};
    t.corners[2].position={x,0,2};
    n.triangles.push_back(t);
    return n;
}
Node instance(std::string target,std::string space={}) {
    auto n=part(18);
    n.references={space,target};
    return n;
}
Node axis(std::string key) {
    auto n=part(24,key);
    n.space={1,0,0,0,1,0,0,0,1,5,7,9};
    return n;
}
B3d scene_tree(std::vector<Node> nodes) {
    B3d b;
    b.materials={"tile"};
    b.roots=std::move(nodes);
    return b;
}
Library book_for(std::vector<Node> nodes) {
    return checked(index_library("tree",scene_tree(std::move(nodes))));
}
Package paint(unsigned gray=67) {
    Package p;
    p.path="paint";
    p.res.materials={"tile col 1"};
    p.res.colors={static_cast<std::uint8_t>(gray)};
    return p;
}
void overlay_case(Name k) {
    Res res;
    res.textures={{"a/b tex",0,1}};
    res.sounds={{"sound",0,1}};
    res.palettes={{"palette",0,1}};
    res.backgrounds={{"background",0,1}};
    res.masks={{"mask",0,1}};
    std::string group="OVERLAY\nset\nEND\n";
    std::string item="a/b";
    if (k=="sound" || k=="palette" || k=="background" || k=="mask") item=k;
    if (k=="case") item="A/B";
    if (k=="separator") item="a\\b";
    if (k=="trim") item=" \t a/B \r";
    std::string bundle="CLUSTER SET\n"+item+"\nEND\n";
    std::string s=k=="forward" ? group+bundle : bundle+group;
    const std::map<Name,std::string> bad{
        {"empty",""},{"nul",bundle+char(0)},{"long",std::string(513,'x')},{"eof","cluster set\na/b"},
        {"nested","cluster set\n"+bundle},{"unknown","cluster set\n../a/b\nend"},
        {"cluster","cluster \na/b\nend"},{"duplicate",bundle+bundle},{"dangling",bundle+"end"},
        {"bare","a/b"},{"pending",bundle+"overlay\nmissing\nend"},{"group",bundle+"overlay\nend"}
    };
    if (bad.count(k)) s=bad.at(k);
    const auto plan=parse_overlay("pack",{reinterpret_cast<const std::uint8_t*>(s.data()),s.size()},res);
    if (bad.count(k)) { error(plan); return; }
    const auto x=checked(plan);
    CHECK(x.clusters.size()==1 && x.groups.size()==1 && x.groups.at(0).at(0)=="set");
    CHECK(x.clusters.at("set").at(0)==(item.size()==3 || k=="trim" ? "a/b" : item));
}
void wire_case(Name k) {
    const bool inst=k=="instance",norm=k=="normal" || k=="packed";
    auto b=map_data(inst,k=="strip" ? 0x82u : k=="uvs" ? 2u : norm ? (k=="normal"?48u:49u) : 0u);
    const auto p=find(b,"pool")+88,f=find(b,"face");
    if (norm) {
        for (auto off:{92u,88u,84u,80u})
            b.insert(b.begin()+static_cast<std::ptrdiff_t>(f+off),k=="packed"?4:12,0);
        put(b,4,static_cast<unsigned>(b.size()/4));
        put(b,20,static_cast<unsigned>(b.size()/4-15));
    }
    const bool unset=k=="nan" || k=="strict";
    if (unset || k=="partial") put(b,p+12,0xffffffff);
    if (unset) put(b,p+16,0x7fffffff);
    if (k=="extreme") put(b,p+16,0xf149f2cb);
    if (k=="bump") put(b,p+12,0x7149f2cb);
    if (k=="false_nan") put(b,p+12,0x7fc00000);
    if (k=="strict") { CHECK(error(parse_b3d("m",view(b))).field=="uv"); return; }
    if (k=="truncation") {
        for (std::size_t n=0;n<b.size();++n) error(parse_visual("m",{b.data(),n}));
        return;
    }
    const std::map<Name,std::pair<std::size_t,unsigned>> faults{
        {"bad_position",{p,0x7fc00000}},{"indices",{f+76,4}},{"material",{f+68,1}},
        {"flags",{f+56,4}},{"end",{b.size()-4,0}}
    };
    if (faults.count(k)) put(b,faults.at(k).first,faults.at(k).second);
    const auto parsed=parse_visual("m",view(b));
    if (faults.count(k) || k=="false_nan" || k=="partial") { error(parsed); return; }
    const auto book=checked(index_library("m",checked(parsed)));
    CHECK(book.faces==2 && book.links==unsigned(inst));
    CHECK(book.model.repaired_uv==unsigned(unset || k=="bump" || k=="extreme"));
    auto model=checked(bake({book,paint()},{}));
    CHECK(model.low[0]==(inst?5:0) && model.high[0]==(inst?8:3));
    const auto& v=model.scene.meshes.at(0).vertices.at(3);
    if (k=="strip") CHECK(v.position[0]==2);
    if (k=="uvs") CHECK(v.uv[0]==1 && v.uv[1]==.5f);
}
void texture_case(Name k) {
    auto b=texture();
    const auto p=find(b,"PFRM");
    const bool duv=k=="duv" || k=="du" || k=="dv" || k=="lum";
    if (duv) {
        put(b,p+4,28);
        for (unsigned j=0;j<4;++j) put(b,p+8+4*j,0);
        b.insert(b.begin()+static_cast<std::ptrdiff_t>(p+24),12,0);
        put(b,p+24,k=="du"?0:0xff00);
        put(b,p+28,k=="dv"?0:0xff);
        if (k=="lum") put(b,p+32,1);
    }
    if (k=="rgb555") {
        put(b,p+8,0x7c00); put(b,p+12,0x3e0);
        b.at(35)=0x7c;
    }
    if (k=="short") b.pop_back();
    auto result=parse_texture("a",view(b),{"item",0,b.size()},k=="key");
    if ((duv && k!="duv") || k=="short") { error(result); return; }
    auto image=checked(result);
    CHECK(image.displacement==duv && image.rgba.size()==16);
    CHECK(rgba(image.rgba,0)==(duv?0xf800ffffu:0xff0000ffu));
    CHECK(image.rgba.back()==(k=="key"?0:255));
    const auto book=book_for({polygon()});
    auto pkg=paint();
    if (k=="tile" || k=="clamp") {
        const auto data=archive(k=="tile"?"tile tex 1":"tile ttx 1 notile");
        pkg.bytes.assign(data.begin(),data.end());
        pkg.res=checked(parse_res("p",view(data)));
        const auto m=checked(material_at({book,pkg},0));
        CHECK(m.repeat==(k=="tile") && (m.pass==model::Pass::cutout)==(k=="clamp"));
        return;
    }
    if (k=="mismatch") pkg.res.materials={"other col 1"};
    if (k=="missing") pkg.res.materials.clear();
    if (k=="zero") pkg.res.materials={"tile col 0"};
    if (k=="unsupported") pkg.res.materials={"tile rgba 1"};
    if (k=="bounds" || k=="mismatch" || k=="missing" || k=="zero" || k=="unsupported") {
        error(material_at({book,pkg},k=="bounds"?1:0)); return;
    }
    const Source src{book,pkg,k=="small" ? 3u : k=="miss"?0u:4u};
    auto m=checked(src.decode(0));
    CHECK(rgba(m.rgba,0)==0x434343ff);
    m.rgba.clear();
    pkg.res.colors[0]=81;
    const bool fresh=k=="small" || k=="miss" || k=="reset";
    const auto next=k=="reset" ? checked(Source{book,pkg}.decode(0)) : checked(src.decode(0));
    CHECK(next.rgba.at(0)==(fresh?81:67));
}

void file_case(Name k) {
    Store files({{"env/ab.b3d",map_data(true)},{"env/ab.res",archive("tile tex 1")},
                 {"env/ab1.res",archive("tile col 1")},{"env/ab2.res",archive("tile tex 1")},
                 {"common/trucks3.res",archive("tile col 1")},{"load.res",archive("tile tex 1")}});
    if (k=="key") error(load_library(files,"env/../x"));
    else if (k=="quality") error(load_package(files,"env/ab",3));
    else if (k=="menu") error(load_package(files,"load",1));
    else if (k=="truck") CHECK(error(load_package(files,"common/trucks",4)).field=="quality");
    else if (k=="absent") CHECK(error(load_library(files,"env/cd")).field=="file");
    else if (k=="overlay") CHECK(error(load_package(files,"common/trucks",3)).path=="common/trucks3.ovl");
    else if (k=="cab") error(cockpit_name(files,0));
    else if (k=="missing") CHECK(error(load_package(files,"load",0)).path=="load.ovl");
    else if (k=="wrong") { Selection s; s.root="Room"; error(load_visual(files,"env/ab",0,s)); }
    else if (k=="indexed") CHECK(checked(load_package(files,"env/ab",1)).path=="env/ab1.res");
    else {
        const auto m=checked(load_visual(files,"env/ab",k=="fallback"?2:0,{}));
        CHECK(m.triangles==2 && m.instances==1 && !m.shared && !m.unresolved);
    }
}
void tree_case(Name k) {
    auto root=part(19,"room"),item=part(4,"sign");
    root.children={polygon()};
    item.children={polygon(0,10)};
    auto offset=axis("space");
    if (k=="duplicate") { error(index_library("x",scene_tree({root,root}))); return; }
    if (k=="reuse") { CHECK(book_for({offset,offset}).spaces.size()==1); return; }
    if (k=="invalid") { auto x=polygon(); x.triangles[0].material=1; error(index_library("x",scene_tree({x}))); return; }
    Selection s;
    if (k=="empty") root.children.clear();
    if (k=="missing") s.root="unknown";
    if (k=="rooms") { item.kind=19; }
    if (k=="self") root.children={instance("room")};
    if (k=="cycle") { root.children={instance("sign")}; item.children={instance("room")}; }
    if (k=="unknown") root.children.push_back(instance("none"));
    if (k=="origin") s.origin={1,2,3};
    if (k=="level") s.level=3;
    if (k=="damage") s.damage=5;
    if (k=="distance") s.distance=-1;
    if (k=="nan") s.distance=std::numeric_limits<float>::quiet_NaN();
    if (k=="eye") s.eye=model::Vec3{0,0,std::numeric_limits<float>::infinity()};
    if (k=="transform") root.children={instance("sign","space")};
    if (k=="world") { auto a=axis("a"); a.children={instance("sign","$$world")}; root.children={a}; }
    auto shared=item;
    shared.name=k=="shadow" ? "sign" : "post";
    if (k=="shadow" || k=="shared" || k=="namespace") root.children.push_back(instance(shared.name));
    const auto book=book_for({root,item,offset}),other=book_for({shared});
    if (k=="counts") CHECK(book.nodes==5 && book.faces==2 && book.uses[0]==2 && !book.links);
    const auto p=paint(64),q=paint(128);
    const Source objects{other,q};
    const auto result=bake({book,p},s,&objects);
    if (k=="empty" || k=="missing" || k=="level" || k=="damage" || k=="distance" || k=="nan" || k=="eye") {
        error(result); return;
    }
    if (k=="cycle" || k=="self") { CHECK(error(result).reason=="limit_or_cycle"); return; }
    const auto m=checked(result);
    verify(m);
    CHECK(m.unresolved==unsigned(k=="unknown"));
    if (k=="rooms") CHECK(m.triangles==2);
    if (k=="transform") CHECK(m.low==model::Vec3({15,7,9}));
    if (k=="world") CHECK(m.low==model::Vec3({10,0,0}));
    if (k=="origin") CHECK(m.low==model::Vec3({-1,-2,-3}));
    if (k=="shared") CHECK(m.instances==0 && m.shared==1);
    if (k=="shadow") CHECK(m.instances==1 && !m.shared && m.scene.materials.size()==1);
    if (k=="namespace") CHECK(m.scene.materials.size()==2 && m.scene.materials[1].rgba[0]==128);
}
Node branch(std::string key,unsigned count=3) {
    auto n=part(21,key);
    n.action=count;
    for (unsigned i=0;i<count;++i) n.children.push_back(polygon(i,float(i)));
    return n;
}
void switch_case(Name k) {
    auto n=branch("refer_GeometryKey");
    Selection s;
    auto p=paint();
    unsigned expected=0;
    if (k=="near" || k=="far" || k=="edge" || k=="eye" || k=="center" || k=="disabled") {
        n.kind=10;
        n.space[0]=10;
        n.space[3]=k=="disabled"?0.f:5.f;
        s.distance=k=="edge"?5.f:k=="far" || k=="disabled"?6.f:4.f;
        if (k=="eye") s.eye=model::Vec3{};
        if (k=="center") { s.eye=model::Vec3{10,0,0}; s.distance=20; }
        expected=unsigned(k=="far" || k=="eye");
    } else if (k=="medium" || k=="high") s.level=expected=k=="medium"?1:2;
    else if (k=="tex") { n.name="refer_TextureSizeKey"; p.quality=expected=2; }
    else if (k=="damage" || k=="clip") {
        n.name="refer_DamageFRKey"; s.damage=k=="damage"?1:4; expected=k=="damage"?1:2;
    } else if (k=="dark" || k=="night") {
        n.name="refer_ILLUM_LEVEL_1"; s.night=k=="night"; expected=unsigned(s.night);
    } else if (k=="head" || k=="size" || k=="bright") {
        n.name=k=="size"?"refer_SizeLightKey":"refer_HeadLightKey";
        s.night=k!="bright"; expected=unsigned(s.night);
    } else if (k=="default") { n.name="testkey"; n.argument=expected=2; }
    else if (k=="group") n.children.push_back(polygon(0));
    else if (k=="brake" || k=="tail" || k=="reverse") {
        n.name=k=="reverse"?"BackFaraKeyL":"StopFaraKeyR"; n.argument=1;
        s.night=k=="tail"; expected=s.night?2:0;
    }
    s.root=n.name;
    const auto model=checked(bake({book_for({n}),p},s));
    CHECK(model.switches==1 && model.triangles==(k=="group"?2u:1u) && model.low[0]==float(expected));
}
V assembled(std::vector<std::string> names,bool lights=false) {
    auto root=part(19,"root"),child=part(4,"piece");
    root.children={polygon()};
    child.children={polygon()};
    std::vector<Node> items{child};
    for (const auto& key:names) {
        const auto label="Axle"+key+"Space";
        root.children.push_back(instance("piece",label));
        items.push_back(axis(label));
    }
    if (lights) for (auto key:{"StopFaraKeyR","BackFaraKeyL","refer_HeadLightKey"}) {
        auto n=branch(key,Name(key)=="StopFaraKeyR"?3:2);
        n.children.erase(n.children.begin());
        root.children.push_back(n);
    }
    items.push_back(root);
    Selection selection;
    selection.live_lights=lights;
    return checked(bake({book_for(items),paint()},selection));
}
void mount_case(Name k) {
    const auto m=assembled({std::string(k)});
    const std::map<Name,unsigned> parts{{"Rule",9},{"Speed",10},{"Tacho",11},{"FuelArrow",12},
                                       {"W0",13},{"W1",14},{"W2",15}};
    const auto i=parts.count(k)?parts.at(k):k.substr(0,5)=="Wheel" && k.back()>='0' && k.back()<='7' ?
        unsigned(k.back()-'0'):V::body;
    if (i==V::body) { CHECK(m.attachment.size()==1 && !m.mounted[i]); return; }
    CHECK(m.mounted[i] && m.hubs[i]==model::Vec3({5,7,9}));
    CHECK(m.attachment.size()==2 && std::count(m.attachment.begin(),m.attachment.end(),i)==1);
    CHECK(m.scene.materials.size()==1);
}

void drive_case(Name k,bool lights) {
    using namespace presentation;
    model::Scene scene;
    auto rig=append_truck(scene,.5f);
    install_vehicle(scene,rig,assembled({"Wheel0","Wheel2"},lights),assembled({"Rule","Speed","Tacho","W1"}));
    model::TripState a{},b{};
    model::WeatherFrame weather;
    const auto mesh=[&](unsigned part_id) {
        const auto& group=part_id<=V::body ? rig.outside : rig.inside;
        for (auto& m:group) if (m.part==part_id) return m.mesh;
        throw std::logic_error("missing mount");
    };
    const auto visible=[](const TruckFrame& f,std::size_t i) {
        for (auto& c:f.frame.commands) if (c.mesh==i) return true;
        return false;
    };
    if (lights) {
        const std::map<Name,unsigned> combinations{{"off",0},{"brake",1},{"reverse",2},{"both",3},
                                                    {"running",4},{"stop",5},{"tail",6},{"all",7}};
        const auto bits=combinations.at(k);
        b.braking=(bits&1)!=0;
        b.drive.gear=(bits&2)?0:2;
        weather.lights=(bits&4)?model::Beam::low:model::Beam::off;
        const auto f=follow(scene,rig,a,b,1,1,false,&weather);
        unsigned lamps=0;
        for (auto& m:rig.outside) if (m.states!=V::always) {
            const bool show=m.states==0xaa ? b.braking : m.states==0xcc ? bool(bits&2) :
                m.states==0x50 ? !b.braking && (bits&4) : bool(bits&4);
            CHECK(visible(f,m.mesh)==show);
            for (auto& cmd:f.frame.commands) if (cmd.mesh==m.mesh) CHECK(cmd.unlit);
            ++lamps;
        }
        CHECK(lamps==4);
        return;
    }
    const bool cab=k=="cab" || k=="rpm" || k=="speed" || k=="blade" || k=="column" || k=="clean";
    const auto base=follow(scene,rig,a,a,1,1,cab);
    if (k=="steer" || k=="rear" || k=="column" || k=="half") b.steering=.4;
    if (k=="spin") b.drive.position_m=2;
    if (k=="rpm") b.drive.rpm=2500;
    if (k=="speed") b.drive.speed_m_s=12;
    if (k=="blade") weather.wiper=.55;
    b.contacts=4;
    const auto f=follow(scene,rig,a,b,k=="half"?.5:1,1,cab,&weather);
    CHECK(visible(f,rig.outside.front().mesh)!=cab && visible(f,rig.inside.front().mesh)==cab);
    CHECK(!visible(f,rig.wheels) && !visible(f,rig.body) && !visible(f,rig.lamps));
    CHECK(visible(f,rig.shadow)!=cab && !visible(f,rig.sky) && visible(base,rig.sky));
    CHECK(f.frame.model_wiper && !base.frame.model_wiper);
    CHECK(rig.width==5 && rig.height==11 && rig.front==4.5f && rig.rear==-4.5f);
    for (auto i:{0u,2u,V::body,V::steering,V::speed,V::tachometer,V::blade+1}) {
        const bool changed=i==0 ? k=="column" || k=="spin" || k=="steer" || k=="rear" || k=="half" :
            i==2 ? k=="spin" : i==V::steering ? k=="steer" || k=="rear" || k=="half" || k=="column" :
            i==V::speed ? k=="speed" : i==V::tachometer ? k=="rpm" : i==V::blade+1 && k=="blade";
        CHECK((f.transforms.at(mesh(i))!=base.transforms.at(mesh(i)))==changed);
    }
    if (k=="half") CHECK(f.transforms.at(mesh(0))!=follow(scene,rig,a,b,1,1,cab).transforms.at(mesh(0)));
}
bool atlas_case(Name spec) {
    auto i=spec.find('.');
    if (i==spec.npos) return false;
    auto g=spec.substr(0,i),k=spec.substr(i+1);
    if (g=="key") {
        const std::map<Name,Name> keys{{"map","env/af"},{"fleet","common/trucks"},{"cab","common/cabines"},
            {"common","common/common"},{"net","menv/dr"},{"mtb","mtb/tb"},{"mtr","mtr/tr"}};
        const std::map<Name,Name> bad{{"empty",""},{"escape","../foo"},{"dot","env/.."},{"slash","env\\aa"},
            {"wide","env/aaa"},{"zone","menv/af"},{"drive","c:/a"},{"uppercase","ENV/AA"},
            {"suffix","env/aa.b3d"},{"short","env/a"}};
        CHECK(keys.count(k) ? valid_library(keys.at(k)) : !valid_library(bad.at(k)));
    } else if (g=="overlay") overlay_case(k);
    else if (g=="files") file_case(k);
    else if (g=="wire") wire_case(k);
    else if (g=="texture") texture_case(k);
    else if (g=="tree") tree_case(k);
    else if (g=="switch") switch_case(k);
    else if (g=="mount") {
        std::string label(k);
        if (label.empty() || label.front()<'a' || label.front()>'z') return false;
        label[0]=char(label[0]-'a'+'A');
        if (label=="Wheelx") label="WheelX";
        if (label=="Fuelarrow") label="FuelArrow";
        mount_case(label);
    }
    else if (g=="drive" || g=="lights") drive_case(k,g=="lights");
    else return false;
    return true;
}
