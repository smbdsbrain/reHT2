#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// The factory consumes a node's fields regardless of the scene storage format.
class SceneInput {
public:
    bool open(FILE* file);
    int enter(char* name, size_t capacity);
    void leave();
    int32_t integer();
    float scalar();
    void reference(char* dest, size_t capacity);
    int children() const;
    int group(int index, int count) const;
    void finish() const;

    int roots = 0;
    std::vector<std::string> materials;
private:
    struct Column { size_t pos, end; };
    struct Node { Column refs, ints, floats, groups; };
    std::vector<Node> stack;
    std::vector<std::string> names;
    std::vector<int> kinds;
    std::vector<uint32_t> words;
    size_t cursor = 0;

    uint32_t next(Column& column) const;
    Column slice(size_t n);
    void lookup(uint32_t id, char* dest, size_t capacity) const;
};

struct BlockSource {
    FILE* file;
    SceneInput* scene;
    BlockSource(FILE* legacy) : file(legacy), scene(nullptr) {}
    BlockSource(SceneInput& input) : file(nullptr), scene(&input) {}
    int32_t integer() const;
    float scalar() const;
    int children() const;
    void reference(char* dest, size_t capacity) const;
    template<size_t N> void name(char (&dest)[N]) const { reference(dest, N); }
    template<class V> void vector(V& v) const { v.x = scalar(); v.y = scalar(); v.z = scalar(); }
    template<class V> void vector4(V& v) const {
        static_assert(sizeof(V) >= 4 * sizeof(float));
        float a[4] = {scalar(), scalar(), scalar(), scalar()};
        std::memcpy(&v, a, sizeof(a));
    }
    template<class M> void matrix(M& m) const {
        vector(m.right); vector(m.front); vector(m.up); vector(m.pos);
    }
};
