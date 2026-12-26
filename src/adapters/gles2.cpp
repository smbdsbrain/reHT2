#include <reht2/adapters/gles2.hpp>
#include <reht2/presentation/headlights.hpp>

#ifdef REHT2_SDL3
// Use the Khronos headers shipped with SDL3, including in cross sysroots without GLES development files.
#ifndef SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS 1
#endif
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_opengles2.h>
#else
#include <SDL_video.h>
#include <SDL_opengles2.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace reht2::adapters {
namespace {

template<class Function>
Function load(const char* name) {
    auto* address = SDL_GL_GetProcAddress(name);
    if (!address) throw std::runtime_error(std::string("missing ES entry: ") + name);
    Function fn;
    static_assert(sizeof(fn) == sizeof(address));
    std::memcpy(&fn, &address, sizeof(fn));
    return fn;
}

struct Api {
    decltype(&glGetError) GetError = load<decltype(&glGetError)>("glGetError");
    decltype(&glGetString) GetString = load<decltype(&glGetString)>("glGetString");
    decltype(&glGetIntegerv) GetIntegerv = load<decltype(&glGetIntegerv)>("glGetIntegerv");
    decltype(&glGetShaderPrecisionFormat) GetShaderPrecisionFormat = load<decltype(&glGetShaderPrecisionFormat)>("glGetShaderPrecisionFormat");
    decltype(&glCreateShader) CreateShader = load<decltype(&glCreateShader)>("glCreateShader");
    decltype(&glShaderSource) ShaderSource = load<decltype(&glShaderSource)>("glShaderSource");
    decltype(&glCompileShader) CompileShader = load<decltype(&glCompileShader)>("glCompileShader");
    decltype(&glGetShaderiv) GetShaderiv = load<decltype(&glGetShaderiv)>("glGetShaderiv");
    decltype(&glGetShaderInfoLog) GetShaderInfoLog = load<decltype(&glGetShaderInfoLog)>("glGetShaderInfoLog");
    decltype(&glDeleteShader) DeleteShader = load<decltype(&glDeleteShader)>("glDeleteShader");
    decltype(&glCreateProgram) CreateProgram = load<decltype(&glCreateProgram)>("glCreateProgram");
    decltype(&glAttachShader) AttachShader = load<decltype(&glAttachShader)>("glAttachShader");
    decltype(&glBindAttribLocation) BindAttribLocation = load<decltype(&glBindAttribLocation)>("glBindAttribLocation");
    decltype(&glLinkProgram) LinkProgram = load<decltype(&glLinkProgram)>("glLinkProgram");
    decltype(&glGetProgramiv) GetProgramiv = load<decltype(&glGetProgramiv)>("glGetProgramiv");
    decltype(&glGetProgramInfoLog) GetProgramInfoLog = load<decltype(&glGetProgramInfoLog)>("glGetProgramInfoLog");
    decltype(&glDeleteProgram) DeleteProgram = load<decltype(&glDeleteProgram)>("glDeleteProgram");
    decltype(&glUseProgram) UseProgram = load<decltype(&glUseProgram)>("glUseProgram");
    decltype(&glGetUniformLocation) GetUniformLocation = load<decltype(&glGetUniformLocation)>("glGetUniformLocation");
    decltype(&glUniform1i) Uniform1i = load<decltype(&glUniform1i)>("glUniform1i");
    decltype(&glUniform1f) Uniform1f = load<decltype(&glUniform1f)>("glUniform1f");
    decltype(&glUniform2f) Uniform2f = load<decltype(&glUniform2f)>("glUniform2f");
    decltype(&glUniform4fv) Uniform4fv = load<decltype(&glUniform4fv)>("glUniform4fv");
    decltype(&glUniformMatrix4fv) UniformMatrix4fv = load<decltype(&glUniformMatrix4fv)>("glUniformMatrix4fv");
    decltype(&glGenTextures) GenTextures = load<decltype(&glGenTextures)>("glGenTextures");
    decltype(&glBindTexture) BindTexture = load<decltype(&glBindTexture)>("glBindTexture");
    decltype(&glTexParameteri) TexParameteri = load<decltype(&glTexParameteri)>("glTexParameteri");
    decltype(&glTexSubImage2D) TexSubImage2D = load<decltype(&glTexSubImage2D)>("glTexSubImage2D");
    decltype(&glTexImage2D) TexImage2D = load<decltype(&glTexImage2D)>("glTexImage2D");
    decltype(&glDeleteTextures) DeleteTextures = load<decltype(&glDeleteTextures)>("glDeleteTextures");
    decltype(&glGenBuffers) GenBuffers = load<decltype(&glGenBuffers)>("glGenBuffers");
    decltype(&glBindBuffer) BindBuffer = load<decltype(&glBindBuffer)>("glBindBuffer");
    decltype(&glBufferData) BufferData = load<decltype(&glBufferData)>("glBufferData");
    decltype(&glDeleteBuffers) DeleteBuffers = load<decltype(&glDeleteBuffers)>("glDeleteBuffers");
    decltype(&glEnableVertexAttribArray) EnableVertexAttribArray = load<decltype(&glEnableVertexAttribArray)>("glEnableVertexAttribArray");
    decltype(&glVertexAttribPointer) VertexAttribPointer = load<decltype(&glVertexAttribPointer)>("glVertexAttribPointer");
    decltype(&glScissor) Scissor = load<decltype(&glScissor)>("glScissor");
    decltype(&glFrontFace) FrontFace = load<decltype(&glFrontFace)>("glFrontFace");
    decltype(&glActiveTexture) ActiveTexture = load<decltype(&glActiveTexture)>("glActiveTexture");
    decltype(&glCopyTexImage2D) CopyTexImage2D = load<decltype(&glCopyTexImage2D)>("glCopyTexImage2D");
    decltype(&glViewport) Viewport = load<decltype(&glViewport)>("glViewport");
    decltype(&glDepthMask) DepthMask = load<decltype(&glDepthMask)>("glDepthMask");
    decltype(&glClearColor) ClearColor = load<decltype(&glClearColor)>("glClearColor");
    decltype(&glClear) Clear = load<decltype(&glClear)>("glClear");
    decltype(&glEnable) Enable = load<decltype(&glEnable)>("glEnable");
    decltype(&glDisable) Disable = load<decltype(&glDisable)>("glDisable");
    decltype(&glDepthFunc) DepthFunc = load<decltype(&glDepthFunc)>("glDepthFunc");
    decltype(&glBlendFunc) BlendFunc = load<decltype(&glBlendFunc)>("glBlendFunc");
    decltype(&glDrawArrays) DrawArrays = load<decltype(&glDrawArrays)>("glDrawArrays");
    decltype(&glDrawElements) DrawElements = load<decltype(&glDrawElements)>("glDrawElements");
    decltype(&glReadPixels) ReadPixels = load<decltype(&glReadPixels)>("glReadPixels");
    decltype(&glFinish) Finish = load<decltype(&glFinish)>("glFinish");
    void check(const char* stage) const {
        const auto error = GetError();
        if (error != GL_NO_ERROR) throw std::runtime_error(std::string(stage) + " GL error " + std::to_string(error));
    }
};

constexpr char vertex_code[] = R"(#version 100
attribute vec3 position;
attribute vec2 uv;
uniform mat4 clip;
uniform vec2 fogRange;
uniform vec2 clipHeight;
uniform vec4 lamps, direction;
varying mediump vec3 relative;
varying mediump float clearance;
varying mediump vec2 texcoord;
varying mediump float haze;
void main() {
    gl_Position = clip * vec4(position, 1.0);
    vec3 delta=position-lamps.xyz;
    float along=dot(delta.xy,direction.xy);
    relative=vec3(along,dot(delta.xy,vec2(direction.y,-direction.x)),delta.z-along*direction.z);
    clearance=position.z*clipHeight.x+clipHeight.y;
    texcoord = uv;
    haze = clamp((gl_Position.w - fogRange.x) / (fogRange.y - fogRange.x), 0.0, 1.0);
}
)";

constexpr char fragment_code[] = R"(#version 100
precision mediump float;
uniform sampler2D surface;
uniform sampler2D reflection;
uniform vec4 style;
varying mediump float clearance;
uniform vec4 sky;
uniform vec4 tint, beam;
uniform sampler2D profileMap;
uniform vec4 lampColor, optics;
varying mediump vec3 relative;
uniform float cutoff, unlit;
varying mediump vec2 texcoord;
varying mediump float haze;
void main() {
    vec4 c = texture2D(surface, texcoord);
    if (clearance<0. || c.a < cutoff) discard;
    vec3 light=tint.rgb;
    if (beam.z>0. && unlit<.5) {
        vec3 p=relative;
        // A clip-space calibration frame has no truck pose.
        if (optics.z==0.) p=vec3(2.+20.*gl_FragCoord.y*beam.y,(gl_FragCoord.x*beam.x-.5)*12.,-.9);
        if (p.x>0. && p.x<optics.x) {
            float dist=max(.25,p.x);
            vec2 angles=vec2(.5,.8)+vec2(.25*p.y/dist,.5*(p.z/dist+optics.y));
            vec2 offset=vec2(.25*optics.z/dist,0.);
            vec2 shape=texture2D(profileMap,angles-offset).rg+texture2D(profileMap,angles+offset).rg;
            vec2 gain=texture2D(profileMap,vec2(dist/optics.x,.5)).ba;
            vec2 energy=shape*gain*gain*32.;
            float power=beam.z>1.5 ? energy.y : energy.x;
            light+=lampColor.rgb*(1.+beam.w*.23)*power/(1.+power);
        }
    }
    if (style.x>.5 && unlit<.5) {
        vec2 screen=gl_FragCoord.xy*beam.xy;
        if (style.x<1.5) {
            float t=style.z;
            float a=sin(screen.x*73.0+t*1.6+screen.y*105.0);
            float b=cos(screen.x*56.0-t*1.25+screen.y*94.0);
            vec2 offset=vec2(a*.002,b*.006);
            vec3 reflected=texture2D(reflection,screen+offset).rgb;
            float fresnel=smoothstep(.03,.6,screen.y);
            vec3 base=mix(c.rgb,sky.rgb,.12+.07*a);
            c.rgb=mix(base,reflected,style.w*(.26+.49*fresnel))+.023*max(0.,a+b);
        } else {
            // The highlight follows the projected position of the moving
            // cab, even when the underlying paint texture is unchanged.
            float band=1.-smoothstep(.0,.17,abs(screen.y+.18*screen.x-.61));
            vec3 sheen=mix(sky.rgb,tint.rgb,.45);
            c.rgb=mix(c.rgb,sheen,(style.x<2.5 ? .32 : .13)*band);
        }
    }
    gl_FragColor = vec4(mix(mix(c.rgb*light,sky.rgb,haze),c.rgb,unlit),c.a*style.y);
}
)";

// The sky and windscreen share one ES2 triangle. UV units and the time
// phase are small enough for mediump-only hardware.
constexpr char screen_vs[]=R"(#version 100
attribute vec2 position;
varying mediump vec2 p;
void main() {
    p=position*0.5+0.5;
    gl_Position=vec4(position,0.,1.);
}
)";
constexpr char screen_fs[]=R"(#version 100
precision mediump float;
varying mediump vec2 p;
uniform vec4 horizon, zenith, clouds, disc;
uniform vec4 air;     // phase, cloud coverage, wind, elevation
uniform vec4 precip;  // rain, glass, blade, cabin
uniform vec4 motion;  // time, overlay, aspect, sun x
float random(vec2 v) {
    vec2 k=fract(v*vec2(.3113,.1597));
    return fract((k.x+3.)*(k.y+2.)*13.);
}
float noise(vec2 v) {
    vec2 q=floor(v), u=fract(v);
    u=u*u*(3.-2.*u);
    return mix(mix(random(q),random(q+vec2(1,0)),u.x),
               mix(random(q+vec2(0,1)),random(q+vec2(1,1)),u.x),u.y);
}
void main() {
    vec2 q=vec2((p.x-.5)*motion.z,p.y);
    if (motion.y<.5) {
        float h=smoothstep(.42,.99,p.y);
        vec3 base=mix(horizon.rgb,zenith.rgb,h);
        float d=distance(q,vec2(motion.w,.47+.32*air.w));
        base+=disc.rgb*(.25/(1.+120.*d*d)+1.-smoothstep(.027,.031,d));
        vec2 uv=vec2(q.x*4.+air.x*10.,p.y*9.);
        float n=noise(uv)*.64+noise(uv*2.7+air.x*4.)*.36;
        float veil=smoothstep(.58-air.y*.49,.91-air.y*.37,n);
        gl_FragColor=vec4(mix(base,clouds.rgb,veil*horizon.a*h),1.);
    } else {
        vec2 a=vec2((q.x+p.y*air.z*.18)*67.,q.y*8.+motion.x*24.);
        float streak=(1.-smoothstep(.0,.08,abs(fract(a.x)-.5)))*
            (1.-smoothstep(.0,.24,abs(fract(a.y)-.5)))*
            step(.62,random(floor(a)));
        vec2 b=q*41.;
        float bead=1.-smoothstep(.02,.17,length(fract(b)-.5));
        float mist=precip.y*precip.w;
        float drops=bead*step(.48,random(floor(b)))*mist;
        float alpha=.33*precip.x*streak+.18*mist+.47*drops;
        vec2 r=vec2(mod(q.x+motion.z*.5,motion.z*.5)-motion.z*.32,q.y-.12);
        float angle=.15+2.25*precip.z;
        vec2 axis=vec2(-cos(angle),sin(angle));
        float blade=(1.-smoothstep(.006,.011,abs(dot(r,vec2(axis.y,-axis.x)))))*
            step(0.,dot(r,axis))*step(length(r),.57)*precip.w*step(0.,precip.z);
        alpha=max(blade,alpha)*smoothstep(.11,.18,p.y);
        gl_FragColor=vec4(mix(vec3(.77,.85,.92),vec3(.04,.05,.06),blade),alpha);
    }
}
)";

// The baseline shader must compile even on a fragment stage without highp.
static_assert(std::string_view(fragment_code).find("highp") == std::string_view::npos);
static_assert(std::string_view(fragment_code).find("#extension") == std::string_view::npos);

struct Buffers {
    GLuint vertices = 0, indices = 0;
    GLsizei count = 0;
    std::uint32_t material = 0;
};

void shader(const Api& gl, GLuint program, GLenum kind, const char* text) {
    const auto id = gl.CreateShader(kind);
    gl.ShaderSource(id, 1, &text, nullptr);
    gl.CompileShader(id);
    GLint ok = 0;
    gl.GetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        gl.GetShaderInfoLog(id, sizeof(log), nullptr, log);
        gl.DeleteShader(id);
        throw std::runtime_error(std::string("shader: ") + log);
    }
    gl.AttachShader(program, id);
    gl.DeleteShader(id);
}

} // namespace

struct Gles2::Device {
    Api gl;
    std::uint64_t generation = 0;
    GLuint program = 0,layer=0,screen=0,lake=0,profiles=0;
    GLint lamps=-1,direction=-1,optics=-1;
    GLint style=-1,height_clip=-1;
    GLint tint=-1,beam=-1,unlit=-1;
    GLint uniforms[7]{};
    GLint clip = -1, sky = -1, range = -1, cutoff = -1;
    std::vector<Buffers> meshes;
    std::vector<GLuint> textures;
    struct Surface { GLuint id=0; unsigned w=0,h=0; std::uint64_t revision=0; };
    std::array<Surface,8> hud{};
    GLuint quad=0;
    const presentation::RoadHud* panel=nullptr;
    GraphicsInfo capabilities{};

    void clear_scene() {
        for (auto& m : meshes) {
            gl.DeleteBuffers(1, &m.vertices);
            gl.DeleteBuffers(1, &m.indices);
        }
        for (auto id : textures) gl.DeleteTextures(1, &id);
        meshes.clear();
        textures.clear();
    }
    ~Device() {
        clear_scene();
        for (auto& s:hud) if (s.id) gl.DeleteTextures(1,&s.id);
        if (quad) gl.DeleteBuffers(1,&quad);
        if (screen) gl.DeleteBuffers(1,&screen);
        if (lake) gl.DeleteTextures(1,&lake);
        if (profiles) gl.DeleteTextures(1,&profiles);
        if (layer) gl.DeleteProgram(layer);
        if (program) gl.DeleteProgram(program);
    }

    void weather_layer(const presentation::Frame& frame,float aspect,bool overlay) const {
        const auto& w=*frame.weather;
        gl.Disable(GL_DEPTH_TEST);
        gl.Disable(GL_CULL_FACE);
        gl.DepthMask(GL_FALSE);
        if (overlay) {
            gl.Enable(GL_BLEND);
            gl.BlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        } else gl.Disable(GL_BLEND);
        gl.UseProgram(layer);
        auto set=[&](unsigned i,model::Color v){ gl.Uniform4fv(uniforms[i],1,v.data()); };
        auto color=[&](unsigned i,const model::Rgb& c) {
            set(i,{float(c[0]),float(c[1]),float(c[2]),1});
        };
        auto haze=frame.sky;
        haze[3]=w.shelter ? 0.f : 1.f;
        set(0,haze);
        if (w.shelter || w.flash) {
            set(1,haze); set(2,haze); set(3,{});
        } else {
            color(1,w.color.sky);
            color(2,w.color.cloud);
            color(3,w.night ? w.color.moon : w.color.sun);
        }
        set(4,{float(w.cloud_scroll),float(w.overcast),float(w.wind),float(w.night ? -w.elevation : w.elevation)});
        set(5,{float(w.rain),float(w.glass),frame.model_wiper ? -1.f : float(w.wiper),frame.cabin ? 1.f : 0.f});
        set(6,{float(w.tick%120)/120.f,overlay ? 1.f : 0.f,aspect,
               float(w.second)/86400.f*1.6f-.9f});
        gl.BindBuffer(GL_ARRAY_BUFFER,screen);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);
        gl.DrawArrays(GL_TRIANGLES,0,3);
        gl.DepthMask(GL_TRUE);
    }

    void init(const model::Scene& scene) {
        capabilities.version = reinterpret_cast<const char*>(gl.GetString(GL_VERSION));
        capabilities.renderer = reinterpret_cast<const char*>(gl.GetString(GL_RENDERER));
        if (capabilities.version.find("OpenGL ES") == std::string::npos)
            throw std::runtime_error("expected an OpenGL ES context");
        GLint precision[2]{};
        gl.GetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, precision, &capabilities.highp_bits);
        gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &capabilities.max_texture);
        gl.GetIntegerv(GL_DEPTH_BITS, &capabilities.depth_bits);
        if (capabilities.depth_bits < 16) throw std::runtime_error("missing depth buffer");
        gl.check("capabilities");

        program = gl.CreateProgram();
        shader(gl, program, GL_VERTEX_SHADER, vertex_code);
        shader(gl, program, GL_FRAGMENT_SHADER, fragment_code);
        gl.BindAttribLocation(program, 0, "position");
        gl.BindAttribLocation(program, 1, "uv");
        gl.LinkProgram(program);
        GLint ok = 0;
        gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[1024]{};
            gl.GetProgramInfoLog(program, sizeof(log), nullptr, log);
            throw std::runtime_error(std::string("link: ") + log);
        }
        gl.UseProgram(program);
        clip = gl.GetUniformLocation(program, "clip");
        sky = gl.GetUniformLocation(program, "sky");
        range = gl.GetUniformLocation(program, "fogRange");
        cutoff = gl.GetUniformLocation(program, "cutoff");
        gl.Uniform1i(gl.GetUniformLocation(program, "surface"), 0);
        gl.Uniform1i(gl.GetUniformLocation(program,"reflection"),1);
        style=gl.GetUniformLocation(program,"style");
        height_clip=gl.GetUniformLocation(program,"clipHeight");
        gl.GenTextures(1,&lake);
        gl.ActiveTexture(GL_TEXTURE1);
        gl.BindTexture(GL_TEXTURE_2D,lake);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        const std::uint8_t pixel[4]={0,0,0,255};
        gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA,1,1,0,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
        const auto& pattern=presentation::headlights();
        gl.Uniform1i(gl.GetUniformLocation(program,"profileMap"),2);
        gl.GenTextures(1,&profiles);
        gl.ActiveTexture(GL_TEXTURE2);
        gl.BindTexture(GL_TEXTURE_2D,profiles);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA,pattern.side,pattern.side,0,GL_RGBA,GL_UNSIGNED_BYTE,pattern.pixels.data());
        lamps=gl.GetUniformLocation(program,"lamps");
        direction=gl.GetUniformLocation(program,"direction");
        optics=gl.GetUniformLocation(program,"optics");
        const model::Color color{pattern.tint[0],pattern.tint[1],pattern.tint[2],1};
        gl.Uniform4fv(gl.GetUniformLocation(program,"lampColor"),1,color.data());
        gl.ActiveTexture(GL_TEXTURE0);
        tint=gl.GetUniformLocation(program,"tint");
        beam=gl.GetUniformLocation(program,"beam");
        unlit=gl.GetUniformLocation(program,"unlit");
        layer=gl.CreateProgram();
        shader(gl,layer,GL_VERTEX_SHADER,screen_vs);
        shader(gl,layer,GL_FRAGMENT_SHADER,screen_fs);
        gl.BindAttribLocation(layer,0,"position");
        gl.LinkProgram(layer);
        gl.GetProgramiv(layer,GL_LINK_STATUS,&ok);
        if (!ok) throw std::runtime_error("weather shader link");
        constexpr const char* names[]={"horizon","zenith","clouds","disc","air","precip","motion"};
        for (unsigned i=0;i<7;++i) uniforms[i]=gl.GetUniformLocation(layer,names[i]);
        constexpr float vertices[]={-1,-1,3,-1,-1,3};
        gl.GenBuffers(1,&screen);
        gl.BindBuffer(GL_ARRAY_BUFFER,screen);
        gl.BufferData(GL_ARRAY_BUFFER,sizeof(vertices),vertices,GL_STATIC_DRAW);
        gl.check("program");
        content(scene);
    }
    void content(const model::Scene& scene) {

        for (const auto& m : scene.materials) {
            const auto max_size = static_cast<std::uint32_t>(capabilities.max_texture);
            if (!m.width || !m.height || m.width > max_size || m.height > max_size ||
                m.rgba.size() != 4ULL * m.width * m.height) throw std::runtime_error("invalid texture size");
            textures.push_back(0);
            gl.GenTextures(1, &textures.back());
            gl.BindTexture(GL_TEXTURE_2D, textures.back());
            const GLint wrap = presentation::tiled(m) ? GL_REPEAT : GL_CLAMP_TO_EDGE;
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, static_cast<GLsizei>(m.width),
                          static_cast<GLsizei>(m.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, m.rgba.data());
        }
        gl.check("textures");

        for (const auto& source : scene.meshes) {
            if (source.vertices.empty() || source.vertices.size() > 65536 || source.indices.empty() ||
                source.indices.size() % 3 || source.indices.size() > 10000000 ||
                source.material >= textures.size() ||
                *std::max_element(source.indices.begin(), source.indices.end()) >= source.vertices.size())
                throw std::runtime_error("invalid indexed batch");
            auto& m = meshes.emplace_back();
            m.material = source.material;
            m.count = static_cast<GLsizei>(source.indices.size());
            gl.GenBuffers(1, &m.vertices);
            gl.BindBuffer(GL_ARRAY_BUFFER, m.vertices);
            gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(source.vertices.size() * sizeof(model::Vertex)),
                          source.vertices.data(), GL_STATIC_DRAW);
            gl.GenBuffers(1, &m.indices);
            gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.indices);
            gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(source.indices.size() * 2),
                          source.indices.data(), GL_STATIC_DRAW);
        }
        gl.check("buffers");
    }
};

Gles2::Gles2(std::uint64_t generation, const model::Scene& scene) : device_(std::make_unique<Device>()) {
    device_->generation = generation;
    device_->init(scene);
}

Gles2::~Gles2() = default;
void Gles2::replace(std::uint64_t generation,const model::Scene& scene) {
    if (generation==device_->generation) throw std::invalid_argument("duplicate scene handle");
    device_->generation=generation;
    device_->clear_scene();
    device_->content(scene);
}
GraphicsInfo Gles2::info() const { return device_->capabilities; }
Gles2::Handle Gles2::handle() const { return {device_->generation}; }

bool Gles2::draw(Handle scene, const presentation::Frame& frame, int width, int height,
                 const std::vector<std::array<float,16>>& transforms,int x,int y) {
    if (scene.generation != device_->generation || width <= 0 || height <= 0 ||
        !(frame.fog_end > frame.fog_start)) return false;
    const auto& d = *device_;
    if (!transforms.empty() && transforms.size() != d.meshes.size()) return false;
    const auto& gl = d.gl;
    gl.Viewport(x,y,width,height);
    gl.FrontFace(frame.reflected ? GL_CW : GL_CCW);
    gl.DepthMask(GL_TRUE);
    gl.ClearColor(frame.sky[0], frame.sky[1], frame.sky[2], 1);
    gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (frame.weather) d.weather_layer(frame,float(width)/float(height),false);
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthFunc(GL_LESS);
    // ES defaults to CCW front faces. The two sides of the signs are coplanar.
    gl.Enable(GL_CULL_FACE);
    gl.Disable(GL_BLEND);
    gl.Disable(GL_DITHER);
    gl.UseProgram(d.program);
    gl.UniformMatrix4fv(d.clip, 1, GL_FALSE, frame.clip.data());
    gl.Uniform4fv(d.sky, 1, frame.sky.data());
    gl.Uniform4fv(d.tint,1,frame.tint.data());
    const model::Color beam={1.f/float(width),1.f/float(height),frame.weather ? float(frame.weather->lights) : 0.f,
                             frame.weather ? float(frame.weather->reflection) : 0.f};
    gl.Uniform4fv(d.beam,1,beam.data());
    if (beam[2]>0) {
        const auto& pattern=presentation::headlights();
        const unsigned mode=beam[2]>1.5f ? 1u : 0u;
        const model::Color optics{pattern.range[mode],pattern.tilt[mode],frame.headlights[3],0};
        gl.Uniform4fv(d.lamps,1,frame.headlights.data());
        gl.Uniform4fv(d.direction,1,frame.forward.data());
        gl.Uniform4fv(d.optics,1,optics.data());
    }
    bool unlit=false;
    bool consume_beam=beam[2]>0;
    gl.Uniform1f(d.unlit,0.f);
    gl.Uniform2f(d.range, frame.fog_start, frame.fog_end);
    model::Color style={0,1,frame.phase,frame.water_image ? 1.f : 0.f};
    gl.Uniform4fv(d.style,1,style.data());
    gl.Uniform2f(d.height_clip,0,1);
    gl.EnableVertexAttribArray(0);
    gl.EnableVertexAttribArray(1);
    static_assert(std::is_standard_layout_v<model::Vertex>);
    for (const auto& cmd : frame.commands) {
        const auto& mesh = d.meshes.at(cmd.mesh);
        if (beam[2]>0) {
            const bool receive=!cmd.unlit && (transforms.empty() || transforms.at(cmd.mesh)==frame.clip);
            if (consume_beam!=receive) {
                consume_beam=receive;
                auto power=beam;
                if (!receive) power[2]=0;
                gl.Uniform4fv(d.beam,1,power.data());
            }
        }
        if (!transforms.empty()) gl.UniformMatrix4fv(d.clip,1,GL_FALSE,transforms.at(cmd.mesh).data());
        if (mesh.material != cmd.material) throw std::runtime_error("draw material mismatch");
        if (cmd.pass == model::Pass::transparent) {
            gl.Enable(GL_BLEND);
            gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            gl.DepthMask(GL_FALSE);
        }
        if (unlit!=cmd.unlit) {
            unlit=cmd.unlit;
            gl.Uniform1f(d.unlit,unlit ? 1.f : 0.f);
        }
        if (style[0]!=float(cmd.finish) || style[1]!=cmd.opacity) {
            style[0]=float(cmd.finish); style[1]=cmd.opacity;
            gl.Uniform4fv(d.style,1,style.data());
        }
        if (frame.plane) gl.Uniform2f(d.height_clip,1,cmd.world_z-*frame.plane);
        gl.Uniform1f(d.cutoff, cmd.pass == model::Pass::cutout ? 0.5f : 0.f);
        gl.BindTexture(GL_TEXTURE_2D, d.textures.at(cmd.material));
        gl.BindBuffer(GL_ARRAY_BUFFER, mesh.vertices);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(model::Vertex), nullptr);
        gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(model::Vertex),
                               reinterpret_cast<const void*>(offsetof(model::Vertex, uv)));
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indices);
        gl.DrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_SHORT, nullptr);
    }
    if (frame.weather && (frame.weather->rain>0 || frame.cabin))
        d.weather_layer(frame,float(width)/float(height),true);
    gl.FrontFace(GL_CCW);
    gl.check("draw");
    return true;
}

std::vector<std::uint8_t> Gles2::pixels(int width, int height) const {
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) throw std::runtime_error("readback bounds");
    std::vector<std::uint8_t> result(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    device_->gl.ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
    device_->gl.check("readback");
    return result;
}

bool Gles2::drive(const presentation::TruckFrame& f,const presentation::Views& views,int width,int height) {
    if (width<=0 || height<=0) return false;
    auto& d=*device_;
    auto& gl=d.gl;
    if (views.reflection) {
        const auto& aux=*views.reflection;
        const int w=std::min(width,512),h=std::min(height,384);
        if (!draw(handle(),aux.frame,w,h,aux.transforms)) return false;
        gl.ActiveTexture(GL_TEXTURE1);
        gl.BindTexture(GL_TEXTURE_2D,d.lake);
        gl.CopyTexImage2D(GL_TEXTURE_2D,0,GL_RGB,0,0,w,h,0);
        gl.ActiveTexture(GL_TEXTURE0);
        gl.check("water reflection");
    }
    if (!draw(handle(),f.frame,width,height,f.transforms)) return false;
    for (const auto& mirror:views.mirrors) {
        const auto& aux=mirror.view;
        const int x=mirror.left,y=mirror.bottom,w=mirror.width,h=mirror.height;
        if (x<2 || y<2 || w<=0 || h<=0 || x>width-w-2 || y>height-h-2) return false;
        gl.Enable(GL_SCISSOR_TEST);
        gl.Scissor(x-2,y-2,w+4,h+4);
        gl.ClearColor(.025f,.045f,.055f,1);
        gl.Clear(GL_COLOR_BUFFER_BIT);
        gl.Scissor(x,y,w,h);
        const bool ok=draw(handle(),aux.frame,w,h,aux.transforms,x,y);
        gl.Disable(GL_SCISSOR_TEST);
        if (!ok) return false;
    }
    gl.Viewport(0,0,width,height);
    gl.check("rear views");
    return true;
}

// The last pass is independent of the scene buffers, mirrors and weather.
// Replacing a streamed road room must not invalidate an unchanged HUD.
void Gles2::overlay(const presentation::RoadHud& hud) {
    auto& d=*device_;
    if (d.panel!=&hud) {
        d.panel=&hud;
        for (unsigned i=0;i<4;++i) d.hud[i].revision=0;
    }
    layers(hud.layers(),hud.width(),0);
}
void Gles2::controls(const std::array<presentation::HudLayer,4>& buttons,unsigned width) {
    layers(buttons,width,4);
}
void Gles2::layers(const std::array<presentation::HudLayer,4>& layers,unsigned width,unsigned offset) {
    if (!width) return;
    auto& d=*device_;
    const auto& gl=d.gl;
    gl.UseProgram(d.program);
    gl.Disable(GL_DEPTH_TEST);
    gl.Disable(GL_CULL_FACE);
    gl.Enable(GL_BLEND);
    gl.BlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.Uniform1f(d.unlit,1.f);
    gl.Uniform1f(d.cutoff,0.f);
    gl.Uniform2f(d.height_clip,0.f,1.f);
    const model::Color style={0,1,0,0};
    gl.Uniform4fv(d.style,1,style.data());
    if (!d.quad) {
        constexpr GLfloat quad[]={0,0,0,0,0, 0,1,0,0,1, 1,0,0,1,0, 1,1,0,1,1};
        gl.GenBuffers(1,&d.quad);
        gl.BindBuffer(GL_ARRAY_BUFFER,d.quad);
        gl.BufferData(GL_ARRAY_BUFFER,sizeof(quad),quad,GL_STATIC_DRAW);
    } else gl.BindBuffer(GL_ARRAY_BUFFER,d.quad);
    gl.EnableVertexAttribArray(0);
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,5*sizeof(GLfloat),nullptr);
    gl.VertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,5*sizeof(GLfloat),reinterpret_cast<void*>(3*sizeof(GLfloat)));
    const float dx=2.f/float(width),dy=-2.f/600.f;
    for (unsigned n:{1u,2u,0u,3u}) {
        const auto& layer=layers[n];
        if (!layer.visible) continue;
        auto& surface=d.hud[n+offset];
        const auto& m=layer.image;
        if (!surface.id) {
            gl.GenTextures(1,&surface.id);
            gl.BindTexture(GL_TEXTURE_2D,surface.id);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        } else gl.BindTexture(GL_TEXTURE_2D,surface.id);
        if (layer.revision!=surface.revision) {
            const auto w=static_cast<GLsizei>(m.width),h=static_cast<GLsizei>(m.height);
            if (surface.w!=m.width || surface.h!=m.height)
                gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,m.rgba.data());
            else gl.TexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_RGBA,GL_UNSIGNED_BYTE,m.rgba.data());
            surface={surface.id,m.width,m.height,layer.revision};
        }
        const GLfloat clip[]={dx*float(m.width),0,0,0, 0,dy*float(m.height),0,0,
                              0,0,1,0, -1+dx*float(layer.x),1+dy*float(layer.y),0,1};
        gl.UniformMatrix4fv(d.clip,1,GL_FALSE,clip);
        gl.DrawArrays(GL_TRIANGLE_STRIP,0,4);
    }
    gl.check("road HUD");
}

void Gles2::finish() const {
    device_->gl.Finish();
    device_->gl.check("finish");
}

} // namespace reht2::adapters
