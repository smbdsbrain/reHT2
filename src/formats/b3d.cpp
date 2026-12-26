#include <reht2/formats/scene.hpp>
#include <reht2/formats/detail/cursor.hpp>

#include <algorithm>
#include <utility>

namespace reht2::formats {
namespace {

class MapReader final : public detail::Cursor {
public:
    using Cursor::Cursor;

    B3dHeader header() {
        const auto size = r.remaining();
        magic("b3d");
        const auto total = word("file_words");
        if (total * 4ULL != size) fail(4, "file_words", "size_mismatch");
        expect(6, "material_offset");
        const auto materials = word("material_words");
        const auto start = word("node_offset");
        const auto nodes = word("node_words");
        if (6ULL + materials != start) fail(16, "node_offset", "section_mismatch");
        if (nodes < 2 || start + std::uint64_t(nodes) != total) fail(20, "node_words", "section_mismatch");
        const auto entries = count("materials", 4096);
        if (1ULL + entries * 8ULL != materials) fail(24, "materials", "size_mismatch");
        detail::Cursor bounds(path_, r);
        bounds.words(entries * 8ULL, "names");
        bounds.expect(111, "nodes.begin");
        bounds.words(nodes - 2, "nodes");
        bounds.expect(222, "nodes.end");
        return {total, materials, nodes, entries};
    }

    B3d parse(const std::string& room, bool events=false,
              const std::set<std::string>* rooms=nullptr,bool circuit=false,bool surfaces=false,bool visual=false) {
        world_=visual && surfaces;
        visual_=visual;
        if (visual_) { nodes_left_=100000; triangles_left_=400000; }
        surfaces_=surfaces;
        circuit_=circuit;
        rooms_=rooms;
        events_ = events;
        if (!room.empty()) {
            road_ = "hit_road_" + room;
            walls_ = "hit_obj_" + room;
        }
        const auto h = header();
        for (std::uint32_t i = 0; i < h.materials; ++i) {
            map_.materials.push_back(label());
            if (map_.materials.back().empty()) fail(r.offset() - 32, "material", "empty");
        }
        expect(111, "nodes.begin");
        for (;;) {
            const auto tag = word("root");
            if (tag == 222) break;
            if (tag == 444 || ((events_ || visual_) && tag==666)) continue;
            if (tag != 333) fail(r.offset() - 4, "root", "invalid_marker");
            map_.roots.push_back(node(0, {}));
        }
        finish("nodes.end");
        return std::move(map_);
    }

private:
    B3d::Position point() {
        return {real("hit.x"), real("hit.y"), real("hit.z")};
    }

    void pavement() {
        expect(1, "road.surface");
        expect(1, "road.material");
        expect(0, "road.parameters");
        const auto n = count("road.faces", 32768);
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto k = count("road.corners", 4);
            if (k < 3 || map_.pavement.size() + k - 2 > 32768) error("road.faces","invalid_count");
            const auto a = point();
            auto b = point();
            for (std::uint32_t j = 2; j < k; ++j) {
                const auto c = point();
                map_.pavement.push_back({a,b,c});
                b = c;
            }
        }
    }

    void barrier(std::uint32_t n,bool header=true) {
        if (header) {
            expect(0, "wall.surface");
            expect(0, "wall.material");
            expect(0, "wall.parameters");
        }
        if ((world_ || rooms_) && !n) return; // Empty polylines have no spans (AL).
        if (n < 2 || n > 16384 || map_.barriers.size() + n - 1 > 16384)
            error("wall.points","invalid_count");
        auto a = point();
        for (std::uint32_t j = 1; j < n; ++j) {
            auto b = point();
            map_.barriers.push_back({a,b});
            a = b;
        }
    }

    std::string label() {
        auto data = take(32, "name");
        std::string value;
        for (std::size_t i = 0; i < data.size && data.data[i]; ++i) {
            const auto c = data.data[i];
            if (c < 32 || (c > 126 && !rooms_ && !visual_)) fail(r.offset() - 32 + i, "name", "invalid_ascii");
            value.push_back(static_cast<char>(c));
        }
        return value;
    }

    std::uint32_t marker(bool* empty_first=nullptr,std::uint32_t* frame=nullptr) {
        auto tag = word("marker");
        if (empty_first) *empty_first = tag==444;
        while (tag==444 || ((events_ || visual_) && tag==666)) {
            if (tag==444 && frame) ++*frame;
            tag=word("marker");
        }
        return tag;
    }

    std::vector<Corner> pool(bool complex) {
        const auto fmt = complex ? word("vertex_format") : 0u;
        if (events_) {
            std::uint64_t stride=5;
            if (complex) stride+=2ull*(fmt>>8)+((fmt&255)==1 || (fmt&255)==2 ? 3 : 1);
            words(stride*count("vertices",131072),"vertices");
            return {};
        }
        const auto n = count("vertices", 131072);
        if (complex && fmt!=2 && fmt!=3 && fmt!=258 &&
            !(visual_ && (fmt==514 || fmt==515 || (!fmt && !n))))
            fail(r.offset()-8,"vertex_format","unsupported");
        const auto extra=complex ? 2*(fmt>>8)+((fmt&255)==3 ? 1u : 3u) : 0u;
        if (n > r.remaining() / (4 * (5 + extra))) error("vertices", "truncated");
        std::vector<Corner> result(n);
        for (auto& vertex : result) {
            for (auto& v : vertex.position) v = real("position");
            if (!visual_) {
                for (auto& t : vertex.uv) t=real("uv");
            } else {
                // Some exported pools contain paired "unset" UVs, or an
                // uninitialised extreme coordinate next to a zero. Do not
                // accept arbitrary NaNs, or repair positions and indices.
                auto raw=r;
                const auto x=word("uv"),y=word("uv");
                const auto missing=[](std::uint32_t v){return (v&0x7fffffffu)==0x7149f2cbu;};
                if ((x==0xffffffffu && y==0x7fffffffu) ||
                    (missing(x) && !(y&0x7fffffffu)) || (missing(y) && !(x&0x7fffffffu))) {
                    vertex.uv={0,0};
                    ++map_.repaired_uv;
                } else {
                    r=raw;
                    for (auto& t:vertex.uv) t=real("uv");
                }
            }
            words(extra, "auxiliary");
        }
        return result;
    }

    void faces(B3dNode& out, const std::vector<Corner>& vertices) {
        const auto polygons = count("polygons", 100000);
        for (std::uint32_t i = 0; i < polygons; ++i) {
            const auto flags = word("face_flags");
            if (events_) {
                words(3,"face_header");
                std::uint64_t stride=out.kind==28 ? 2 : 1;
                if (flags&2) stride+=2*(1+((flags>>8)&255));
                if (out.kind!=28 && (flags&48)==48) stride+=(flags&1) ? 1 : 3;
                words(stride*count("corners",65536),"corners");
                continue;
            }
            const bool sprite=out.kind==28;
            const bool plain_sprite=sprite && flags==0xffffff00u;
            if (sprite ? (!plain_sprite && flags!=2) : (flags & ~(visual_ ? 0xb3u : 0x93u))!=0) fail(r.offset() - 4, "face_flags", "unsupported");
            words(2, "face_header");
            const auto slot = word("material_index");
            if (slot >= map_.materials.size()) fail(r.offset() - 4, "material_index", "out_of_range");
            const auto n = count("corners", 65536);
            if (n < 3 || n - 2 > triangles_left_) fail(r.offset() - 4, "corners", "invalid_count");
            triangles_left_ -= n - 2;
            Corner first{}, last{}, previous{};
            for (std::uint32_t j = 0; j < n; ++j) {
                Corner current{};
                if (sprite) {
                    // A sprite carries signed offsets in its own plane, not indices.
                    const auto dx=real("sprite.x"),dz=real("sprite.z");
                    current.position={out.space[0]+dx,out.space[1],out.space[2]+dz};
                    if (plain_sprite) current.uv={dx>=0 ? 1.f : 0.f,dz>=0 ? 0.f : 1.f};
                } else {
                    const auto index=word("vertex_index");
                    if (index>=vertices.size()) fail(r.offset()-4,"vertex_index","out_of_range");
                    current=vertices[index];
                }
                if (flags&2) current.uv={real("face.u"),real("face.v")};
                if (!sprite && (flags&48)==48) words(flags&1 ? 1u : 3u,"face.normal");
                if (j == 0) first = current;
                if (j >= 2) {
                    const bool strip = (flags & 0x80) != 0;
                    const bool flip = strip && (j & 1);
                    const auto& a = strip ? previous : first;
                    out.triangles.push_back({slot, {flip ? last : a, flip ? a : last, current}});
                }
                previous = last;
                last = current;
            }
        }
    }

    void terrain(B3dNode& node) {
        node.action=word("track.surface");
        node.argument=word("track.material");
        // Five off-course groups in ENV carry other action classes. Keep
        // their framing but leave them out of wheel contact material lookup.
        const bool extra=surfaces_ && ((node.action==2 && node.argument==1) ||
                                       (node.action==7 && node.argument==2));
        if ((node.action>1 && !extra) || node.argument>13) error("track.surface","invalid_type");
        const auto params=count("track.parameters",12);
        node.parameters=params;
        for (unsigned i=0;i<params;++i) node.space[i]=real("track.value");
        const auto faces=count("track.faces",8192);
        node.first_face=map_.pavement.size();
        for (std::uint32_t j=0;j<faces;++j) {
            const auto n=count("track.corners",16);
            if (n<3 || map_.pavement.size()+n-2>65536) error("track.faces","invalid_count");
            const auto a=point();
            auto b=point();
            for (std::uint32_t q=2;q<n;++q) {
                const auto c=point();
                map_.pavement.push_back({a,b,c});
                b=c;
            }
        }
        node.face_count=map_.pavement.size()-node.first_face;
    }

    // The alternate world-space collision meshes of a rockfall.
    void slope(B3dNode& node) {
        node.action=word("fall.surface");
        node.argument=word("fall.material");
        if (node.action>1 || (node.action==0 && node.argument) ||
            (node.action==1 && node.argument!=1 && node.argument!=10)) error("fall.surface","invalid_type");
        expect(0,"fall.parameters");
        const auto count_faces=count("fall.faces",4096);
        node.first_face=map_.switch_faces.size();
        for (std::uint32_t j=0;j<count_faces;++j) {
            const auto n=count("fall.corners",4);
            if (n<3 || map_.switch_faces.size()+n-2>8192) error("fall.faces","invalid_count");
            const auto a=point();
            auto b=point();
            for (std::uint32_t q=2;q<n;++q) {
                const auto c=point();
                map_.switch_faces.push_back({a,b,c});
                b=c;
            }
        }
        node.face_count=map_.switch_faces.size()-node.first_face;
    }

    B3dNode node(unsigned depth, const std::vector<Corner>& inherited,bool fall=false) {
        if (depth >= 48 || !nodes_left_) error("node", "limit_exceeded");
        --nodes_left_;
        B3dNode out{};
        out.offset = r.offset() - 4;
        out.name = label();
        out.kind = word("node_type");
        ++map_.counts[out.kind];
        bool branch = false;
        std::vector<Corner> local;
        const auto type = out.kind;
        if (!depth) {
            road_active_ = !road_.empty() && out.name == road_;
            walls_active_ = !walls_.empty() && out.name == walls_;
            if (world_) {
                road_active_=out.name.compare(0,9,"hit_road_")==0;
                walls_active_=out.name.compare(0,8,"hit_obj_")==0;
            } else if (rooms_) {
                road_active_=surfaces_ && out.name.compare(0,9,"hit_road_")==0 && rooms_->count(out.name.substr(9));
                walls_active_=out.name.compare(0,8,"hit_obj_")==0 && rooms_->count(out.name.substr(8));
                if (walls_active_ && (type!=5 || !wall_roots_.insert(out.name).second))
                    fail(out.offset,"hit","invalid_wall_root");
            } else if ((road_active_ && found_road_) || (walls_active_ && found_walls_))
                fail(out.offset, "hit", "duplicate_root");
            found_road_ |= road_active_;
            found_walls_ |= walls_active_;
        }
        if (!world_ && !rooms_ && (road_active_ || walls_active_) &&
            (depth == 0 ? type != 5 : type != 9 && type != (road_active_ ? 23u : 20u)))
            fail(out.offset, "hit", "unsupported_shape");
        switch (type) {
        case 0: words(11, "metadata"); break;
        case 1: case 39:
            if (!rooms_ && !visual_) fail(out.offset,"node_type","unsupported");
            words(type==1 ? 16 : 9,"common.auxiliary");
            branch=type==39;
            break;
        case 36:
            if (!rooms_ && !visual_) fail(out.offset,"node_type","unsupported");
            words(4,"common.sphere");
            if (visual_) out.references={label(),label()};
            else words(16,"common.labels");
            local=pool(true);
            branch=true;
            break;
        case 2: case 25:
            if (!rooms_ && !visual_) fail(out.offset,"node_type","unsupported");
            words(type==2 ? 8 : 22,"auxiliary");
            branch=type==2;
            break;
        case 9: case 10:
            words(4,"sphere");
            if (events_ || world_ || (visual_ && type==10)) {
                for (unsigned i=0;i<4;++i) out.space[i]=real("split");
            } else words(4,"split");
            branch = true;
            break;
        case 29:
            if (!rooms_ && !visual_) fail(out.offset,"node_type","unsupported");
            words(4,"aux_sphere");
            words(5ull+word("aux_count"),"branch_data");
            branch=true;
            break;
        case 34:
            if (!rooms_ && !visual_) fail(out.offset,"node_type","unsupported");
            words(5,"aux_header");
            words(4ull*word("aux_count"),"aux_rows");
            break;
        case 33:
            if (!events_ && !visual_) fail(out.offset,"node_type","unsupported");
            words(22,"lamp"); branch = true; break;
        case 21:
            words(4,"switch.sphere");
            out.action=word("switch.frames");
            out.argument=word("switch.initial");
            branch=true;
            break;
        case 19: branch = true; break;
        case 4: case 5: case 7: case 18: case 37:
            if (circuit_ && type==37) for (unsigned i=0;i<4;++i) out.space[i]=real("track.sphere");
            else words(4, "sphere");
            out.references[0] = label();
            if (type == 4 || type == 18) out.references[1] = label();
            if (type == 7 || type == 37) local = pool(type == 37);
            branch = type != 18;
            break;
        case 8: case 28: case 35:
            if (type==28 && !events_ && !visual_) fail(out.offset,"node_type","unsupported");
            if (type==28 && visual_) {
                words(4,"sprite.sphere");
                for (unsigned k=0;k<3;++k) out.space[k]=real("sprite.centre");
            } else words(type==8 ? 4 : type==28 ? 7 : 6, "face_group");
            faces(out, inherited);
            break;
        case 12: case 13: case 14:
            if (world_ && type==12 && road_active_) {
                words(4,"plane.sphere");
                for (unsigned i=0;i<4;++i) out.space[i]=real("plane.equation");
                out.action=word("plane.surface");
                out.argument=word("plane.material");
                words(word("plane.parameters"),"plane.values");
                break;
            }
            if (type==14 && !events_ && !visual_) fail(out.offset,"node_type","unsupported");
            if ((events_ || world_) && type==13) {
                words(4,"sphere");
                out.action=word("action");
                out.argument=word("argument");
            } else words(type==13 ? 6 : 10,"collision");
            if ((events_ || world_) && type==13 && out.action==16) {
                expect(1,"water.parameters");
                out.space[0]=real("water.level");
            } else if ((events_ || world_) && type==13 && out.action==27) {
                if (out.argument<1 || out.argument>3) fail(out.offset,"entry.marker","unsupported");
                expect(0,"entry.parameters");
            } else if (events_ && type==13 && out.action==29) {
                if (out.argument>41 || out.argument%10>1)
                    fail(out.offset,"signal.direction","unsupported");
                const auto n=out.argument<40 ? 4u : 0u;
                expect(n,"signal.parameters");
                for (unsigned i=0;i<n;++i) out.space[i]=real("signal.plane");
            } else if (events_ && type==13 && out.action==30) {
                expect(4,"radar.parameters");
                for (auto& x:out.radar) x=real("radar.value");
            } else words(word("parameters"), "collision_parameters");
            break;
        case 20: {
            words(4, "wall");
            const auto points = word("points");
            if (circuit_) {
                out.action=word("track.wall_type");
                out.argument=word("track.wall_material");
                out.parameters=word("track.wall_parameters");
                if (out.action==2 && out.argument==2 && out.parameters==4) {
                    out.space[0]=real("track.goal_value");
                    words(3,"track.lamp");
                } else words(out.parameters,"track.wall_data");
                if (points>16384) error("track.wall","limit_exceeded");
                for (std::uint32_t j=0;j<points;++j) out.rail.push_back(point());
                break;
            }
            if (walls_active_) {
                out.first_wall=map_.barriers.size();
                barrier(points);
                out.wall_count=map_.barriers.size()-out.first_wall;
                break;
            }
            const auto action=word("wall.action"),material=word("wall.material"),params=word("parameters");
            if (world_ && !action && !material && !params) {
                out.first_wall=map_.barriers.size();
                barrier(points,false);
                out.wall_count=map_.barriers.size()-out.first_wall;
                break;
            }
            words(params, "wall_parameters");
            if (events_ && out.name=="sharp_hfence_") {
                if (points>1024) error("rail","limit_exceeded");
                for (std::uint32_t i=0;i<points;++i) out.rail.push_back(point());
            } else words(3ULL * points, "wall_points");
            break;
        }
        case 23: {
            if (circuit_ || (rooms_ && road_active_) || (world_ && depth)) { terrain(out); break; }
            if (fall) { slope(out); break; }
            if (road_active_) { pavement(); break; }
            words(2, "surface");
            words(word("parameters"), "mesh_parameters");
            const auto n = count("collision_polygons", 100000);
            for (std::uint32_t i = 0; i < n; ++i) words(3ULL * word("points"), "collision_points");
            break;
        }
        case 24:
            for (auto& x : out.space) x = real("space");
            words(1, "space_flags");
            branch = true;
            break;
        case 30:
            for (unsigned i = 0; i < 4; ++i) out.space[i] = real("portal");
            out.references[0] = label();
            if (circuit_ || world_) {
                for (unsigned i=4;i<10;++i) out.space[i]=real("portal_extent");
            } else words(6, "portal_extent");
            break;
        case 40: {
            for (unsigned i=0;i<4;++i) out.space[i]=real("aux_sphere");
            out.references = {label(), label()};
            words(2, "aux_header");
            const auto n=word("aux_count");
            // Welding anchors are payload points. Their bounding spheres
            // have zero radius and no world position, unlike people.
            if (events_ && out.references[1]=="$$WeldingSparkles") {
                if (n!=6) error("aux_data","invalid_welding");
                for (unsigned i=0;i<6;++i) out.space[i]=real("welding");
            } else words(n, "aux_data");
            break;
        }
        default: fail(r.offset() - 4, "node_type", "unsupported");
        }
        if (branch) {
            const auto n = count("children", nodes_left_);
            const auto& active = type == 7 || type == 37 || type==36 ? local : inherited;
            live_pools_ += local.capacity() * sizeof(Corner);
            map_.scratch_bytes = std::max(map_.scratch_bytes, live_pools_);
            std::uint32_t frame=0;
            for (std::uint32_t i = 0; i < n; ++i) {
                if (marker((events_ || world_) && type==9 && i==0 ? &out.negative_only : nullptr,
                           (type==21 || (visual_ && type==10)) ? &frame : nullptr)!=333)
                    fail(r.offset() - 4, "child", "invalid_marker");
                const bool terrain=rooms_ && type==21 && out.name.compare(0,10,"refer_Fall")==0;
                out.children.push_back(node(depth + 1, active,fall || terrain));
                out.children.back().frame=frame;
            }
            live_pools_ -= local.capacity() * sizeof(Corner);
        }
        if (marker() != 555) fail(r.offset() - 4, "node.end", "invalid_marker");
        return out;
    }

    const std::set<std::string>* rooms_ = nullptr;
    std::set<std::string> wall_roots_;
    B3d map_;
    bool world_=false,visual_=false;
    bool events_ = false, circuit_ = false, surfaces_ = false;
    std::string road_, walls_;
    bool road_active_ = false, walls_active_ = false, found_road_ = false, found_walls_ = false;
    std::uint32_t nodes_left_ = 16384, triangles_left_ = 125000;
    std::size_t live_pools_ = 0;
};

} // namespace

base::Result<B3dHeader> b3d_header(const std::string& path, base::ByteView data) {
    try { return MapReader(path, base::Reader(data)).header(); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<B3d> parse_b3d(const std::string& path, base::ByteView data, const std::string& room) {
    try { return MapReader(path, base::Reader(data)).parse(room); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<B3d> parse_world(const std::string& path,base::ByteView data) {
    try { return MapReader(path,base::Reader(data)).parse({},false,nullptr,false,true,true); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<B3d> parse_visual(const std::string& path,base::ByteView data) {
    try { return MapReader(path,base::Reader(data)).parse({},false,nullptr,false,false,true); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<B3d> parse_barriers(const std::string& path, base::ByteView data,
                                 const std::set<std::string>& rooms,bool surfaces) {
    try { return MapReader(path,base::Reader(data)).parse({},true,&rooms,false,surfaces); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<B3d> parse_circuit(const std::string& path,base::ByteView data) {
    const std::set<std::string> empty;
    try { return MapReader(path,base::Reader(data)).parse({},true,&empty,true); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<B3d> parse_events(const std::string& path, base::ByteView data) {
    try { return MapReader(path,base::Reader(data)).parse({},true); }
    catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::formats
