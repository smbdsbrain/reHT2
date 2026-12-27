#include "bundle.hpp"
#include "records.hpp"
#include "audio/Sound.h"
#include "audio/SoundFile.h"
#include "game/world/GameModule.h"
#include "game/world/NamedResourceStorage.h"
#include "graphics/GraphicsPalette.h"
#include "graphics/Mask.h"
#include "graphics/Material.h"
#include "graphics/Texture.h"
#include "io/FilePath.h"
#include "ui/Font.h"
#include "game/terrain/TerrainTile.h"
#include <algorithm>
#include <memory>

namespace reht2::game {
namespace {
std::string key(const Json& item) {
    auto name=FilePath::Utf8ToGame(item.at("id").get<std::string>());
    require_asset(!name.empty() && name.size()<128 && name.find('\0')==name.npos,"id");
    return name;
}

int dimension(const Json& d) {
    const auto n=d.get<int64_t>();
    require_asset(n>0 && n<=8192,"dimension");
    return static_cast<int>(n);
}

Mask* makeMask(const Bundle& data,const Json& item) {
    auto m=std::make_unique<Mask>();
    const int w=dimension(item.at("width")), h=dimension(item.at("height"));
    require_asset(w*h<=16777216,"mask");
    m->mWidth=w;
    m->mHeight=h;
    m->mDepth=item.at("format")=="index8"?1:2;
    const auto& slice=item.at("spans");
    std::vector<unsigned char> in(data.length(slice)), out;
    data.read(slice,in.data(),static_cast<int>(in.size()));
    size_t cursor=0;
    int x=0,y=0;
    auto word=[&] {
        require_asset(cursor+2<=in.size(),"span");
        const auto v=in[cursor]+256*in[cursor+1];
        cursor+=2;
        return v;
    };
    auto skip=[&](int count) {
        while(count>0) {
            const int n=std::min(count,127);
            out.push_back(static_cast<unsigned char>(128|n));
            count-=n;
        }
    };
    while(cursor<in.size()) {
        const int row=word(), col=word(), count=word();
        require_asset(row>=y && row<h && col+count<=w && count>0 && count<=127,"mask bounds");
        while(y<row) { skip(w-x); ++y; x=0; }
        const int bytes=count*m->mDepth;
        require_asset(col>=x && cursor+bytes<=in.size(),"span order");
        skip(col-x);
        out.push_back(static_cast<unsigned char>(count));
        out.insert(out.end(),in.begin()+cursor,in.begin()+cursor+bytes);
        cursor+=bytes;
        x=col+count;
    }
    while(y<h) { skip(w-x); ++y; x=0; }
    m->mBlockSize=static_cast<int>(out.size())*(m->mDepth==1 ? 2 : 1);
    m->mDataOffset=new char[m->mBlockSize]{};
    memcpy(m->mDataOffset,out.data(),out.size());
    m->mFlags=item.value("usage","static")=="layer" ? MASK_LAYER : MASK_LOADED;
    return m.release();
}

Texture* makeTexture(const Bundle& data,const Json& image,StreamManager* stream) {
    const int w=dimension(image.at("width")), h=dimension(image.at("height"));
    const auto& pixels=image.at("pixels");
    const bool indexed=image.at("format")=="index8";
    const int depth=indexed ? 1 : 2;
    const auto pos=data.offset(pixels,w*h*depth);
    // Keep streamed buffers on disk. A fixed texture is owned by Texture.
    auto tex=std::make_unique<Texture>(key(image).c_str(),data.file,pos);
    tex->mWidth=w;
    tex->mHeight=h;
    tex->mDepth=depth;
    if(indexed) {
        uint8 rgb[768];
        data.read(image.at("rgb"),rgb,768);
        tex->mPalette=new GraphicsPalette;
        for(int i=0;i<256;++i) {
            auto& color=tex->mPalette->mColors[i];
            color.r=rgb[i*3];
            color.g=rgb[i*3+1];
            color.b=rgb[i*3+2];
        }
    }
    tex->mStreamManager=stream;
    for(int dim=std::max(w,h);dim>1;dim>>=1) ++tex->mMaxMipLevels;
    const auto& type=image.at("format");
    tex->mTextureFormat=indexed ? Texture8 : type=="rgb565" ? Texture565 : type=="rgb555" ? Texture555 :
                         type=="argb4444" ? Texture4444 : type=="rg8" ? TextureBump : TextureFormatInvalid;
    require_asset(tex->mTextureFormat!=TextureFormatInvalid,"pixel format");
    const auto usage=image.value("usage","static");
    if (usage=="static") {
        tex->mImageData=new char[w*h*depth];
        data.read(pixels,tex->mImageData,w*h*depth);
        tex->mFlags=TEXTURE_LOADED;
    } else {
        tex->mFlags=TEXTURE_INITIALIZED;
        if (stream && !indexed) {
            tex->mFlags|=TEXTURE_STREAMED;
            tex->mOffset=pos-4;
            tex->sectionStart=reinterpret_cast<char*>(intptr_t(4));
            if (usage=="stream") tex->mFlags|=TEXTURE_LOADED;
        } else {
            tex->mFlags|=TEXTURE_LINEAR;
        }
    }
    if (image.contains("mips")) {
        const int bytes=data.length(image.at("mips"));
        require_asset(bytes<=w*h,"mip size");
        tex->mFlags|=TEXTURE_LV_MAPPED;
        tex->mLvmpStructOffset=data.offset(image.at("mips"),bytes)-tex->mOffset;
        if (usage=="static") {
            tex->mMapEndOfFileAddress=new char[w*h]{};
            data.read(image.at("mips"),tex->mMapEndOfFileAddress,bytes);
        }
    }
    return tex.release();
}

void setMaterial(GameModule& module,Material& m,const Json& j) {
    m.mFlags=0;
    m.mColorId=j.value("color",0);
    require_asset(m.mColorId>=0 && m.mColorId<256,"palette index");
    m.mPower=j.value("power",0);
    m.mParentId=j.value("parent",-1);
    m.mInternalId=j.value("attribute",-1);
    m.mInternalTexCoordsId=j.value("uv",0);
    m.mSpecular=j.value("specular",0.f);
    m.mTransparency=j.value("transparency",0.f);
    m.mReflection=j.value("reflection",0.f);
    m.mRotation=j.value("rotation",0.f);
    if(j.contains("image")) {
        m.mTextureId=j.at("image").get<int>();
        require_asset(m.mTextureId>=0 && m.mTextureId<module.mTextureFilesCount,"texture index");
        m.mFlags|=MATERIAL_HAS_TEXTURE;
        if(j.value("sampling","color")=="transparent") m.mFlags|=MATERIAL_HAS_TTX;
        if(j.value("sampling","color")=="opaque") m.mFlags|=MATERIAL_HAS_ITX;
    }
    if(j.contains("mask")) {
        m.mMaskId=j.at("mask").get<int>();
        require_asset(m.mMaskId>=0 && m.mMaskId<module.mMaskCount,"mask index");
        m.mFlags|=MATERIAL_HAS_MASK;
    }
    if(j.contains("environment")) {
        const auto& env=j.at("environment");
        m.mFlags|=MATERIAL_ENV;
        m.mEnvId=env.at(0); m.mEnv1=env.at(1); m.mEnv2=env.at(2);
    }
    if(j.contains("motion")) {
        m.mFlags|=MATERIAL_MOVE;
        m.mMoveX=j.at("motion").at(0); m.mMoveY=j.at("motion").at(1);
    }
    if(j.contains("pivot")) {
        m.mRotationPointX=j.at("pivot").at(0); m.mRotationPointY=j.at("pivot").at(1);
    }
    if(j.contains("attribute")) m.mFlags|=MATERIAL_ATT;
    if(j.contains("rotation")) m.mFlags|=MATERIAL_HAS_ROTATION;
    if(j.contains("reflection")) m.mFlags|=MATERIAL_HAS_REFLECTION;
    if(j.contains("transparency")) m.mFlags|=MATERIAL_IS_TRANSPARENT;
    if(j.value("noz",false)) m.mFlags|=MATERIAL_NOZ;
    if(j.value("nof",false)) m.mFlags|=MATERIAL_NOF;
    if(j.value("notile",false)) m.mFlags|=MATERIAL_NOTILE;
    if(j.value("notileu",false)) m.mFlags|=MATERIAL_NOTILEU;
    if(j.value("notilev",false)) m.mFlags|=MATERIAL_NOTILEV;
    if(j.value("usecol",false)) m.mFlags|=MATERIAL_USE_COL;
    if(j.value("wave",false)) m.mFlags|=MATERIAL_HAS_WAVE;
    if(j.value("alphamirr",false)) m.mFlags|=MATERIAL_HAS_ALPHAMIR;
    if(j.value("bumpcoord",false)) m.mFlags|=MATERIAL_HAS_BUMP;
}
}

bool load_heights(TerrainTile& tile,FILE* file) {
    Bundle data(file);
    if(!data.open("reht2.heightfield/1")) return false;
    require_asset(data.doc.at("width")==257 && data.doc.at("height")==257,"heightfield");
    std::vector<float> heights(257*257);
    data.read(data.doc.at("metres"),heights.data(),static_cast<int>(heights.size()*sizeof(float)));
    for(unsigned i=0;i<heights.size();++i) tile.GetRecord(i).mHeight=heights[i];
    return true;
}

bool load_font(FILE* file,Font& out,Texture*& texture) {
    Bundle data(file);
    if(!data.open("reht2.font/1")) return false;
    const auto& d=data.doc;
    const int w=dimension(d.at("width")),h=dimension(d.at("height"));
    const auto& widths=d.at("advances");
    const auto& offsets=d.at("bearings");
    const int count=static_cast<int>(widths.size()), first=d.at("first");
    require_asset(w<=255 && h<=255 && count>0 && count<=256 && first>=0 &&
                  first<=256-count && offsets.size()==widths.size(),"font range");
    out.mDefaultCharWidth=w;
    out.mDefaultCharHeight=h;
    out.mStartChar=first;
    out.mNumChars=first+count-1;
    out.mFlags=d.at("variable").get<bool>() ? Font::kProportional : 0;
    out.mCharWidths=new uint8[count];
    out.mCharOffsets=new uint8[count];
    for(int i=0;i<count;++i) {
        const int advance=widths.at(i), left=offsets.at(i);
        require_asset(advance>=0 && advance<=w+1 && left>=0 && left<=w,"glyph");
        out.mCharWidths[i]=static_cast<uint8>(advance);
        out.mCharOffsets[i]=static_cast<uint8>(left);
    }
    const int size=count*h*((w+7)/8);
    out.mBits=new uint8[size];
    data.read(d.at("coverage"),out.mBits,size);
    if(d.contains("atlas")) {
        const auto& image=d.at("atlas");
        require_asset(count==256 && image.at("width")==16*w && image.at("height")==16*(h+1) &&
                      image.value("usage","static")=="static","font atlas");
        texture=makeTexture(data,image,nullptr);
    }
    return true;
}

bool load_library(GameModule& module,FILE* file,bool stream) {
    Bundle data(file);
    if(!data.open("reht2.library/1")) return false;
    auto list=[&](const char* name) -> const Json& {
        static const Json empty=Json::array();
        if(!data.doc.contains(name)) return empty;
        const auto& rows=data.doc.at(name);
        require_asset(rows.is_array() && rows.size()<=65536,"library");
        return rows;
    };
    // The loading screen advances the game clock. Report each group, including empty ones.
    if (module.mLoadProgressCallback) for (const auto& group:list("groups")) {
        (void)group;
        module.mLoadProgressCallback();
    }
    const auto& images=list("images");
    module.mTextureFilesCount=static_cast<int>(images.size());
    if(!images.empty()) module.mTextureFiles=new Texture*[images.size()]{};
    size_t index=0;
    for(const auto& item:images) {
        if (index%10==0 && module.mLoadProgressCallback) module.mLoadProgressCallback();
        auto* tex=makeTexture(data,item,stream?module.mStreamManager:nullptr);
        module.mTextureFiles[index++]=tex;
        gNamedResourceStorage.AddResource(tex->mName,tex);
    }
    const auto& masks=list("masks");
    module.mMaskCount=static_cast<int>(masks.size());
    if(!masks.empty()) module.mMasks=new Mask*[masks.size()]{};
    index=0;
    for(const auto& item:masks) {
        auto* mask=makeMask(data,item);
        module.mMasks[index++]=mask;
        gNamedResourceStorage.AddResource(key(item).c_str(),mask);
    }
    const auto& palettes=list("palettes");
    module.mPaletteFileCount=static_cast<int>(palettes.size());
    if(!palettes.empty()) module.mPaletteTextures=new GraphicsPalette*[palettes.size()]{};
    index=0;
    for(const auto& item:palettes) {
        uint8 rgb[768];
        data.read(item.at("rgb"),rgb,768);
        auto* pal=new GraphicsPalette;
        module.mPaletteTextures[index++]=pal;
        for(int i=0;i<256;++i) {
            pal->mColors[i].r=rgb[i*3];
            pal->mColors[i].g=rgb[i*3+1];
            pal->mColors[i].b=rgb[i*3+2];
        }
        gNamedResourceStorage.AddResource(key(item).c_str(),pal);
    }
    const auto& clips=list("clips");
    if(!clips.empty()) SoundFile::InitArray(static_cast<int>(clips.size()));
    int clip=0;
    for(const auto& item:clips) {
        const auto& slice=item.at("wav");
        const int size=data.length(slice);
        fseek(file,data.offset(slice,size),SEEK_SET);
        auto* audio=SoundFile::LoadBin(file,clip++,size,false);
        gNamedResourceStorage.AddResource(key(item).c_str(),audio);
    }
    const auto& sounds=list("sounds");
    module.mSoundCount=static_cast<int>(sounds.size());
    if(!sounds.empty()) module.mSounds=new Sound*[sounds.size()]{};
    index=0;
    for(const auto& item:sounds) {
        const int id=item.at("clip");
        require_asset(id>=0 && id<clip,"sound clip");
        auto name=key(item);
        auto* sound=new Sound(name.data(),id,1);
        module.mSounds[index++]=sound;
        gNamedResourceStorage.AddResource(name.c_str(),sound);
    }
    const auto& materials=list("materials");
    if (!materials.empty()) {
        require_asset(static_cast<int>(materials.size())==module.mMaterialCount,"material count");
        for (const auto& item:materials) {
            const auto name=key(item);
            for (int i=0;i<module.mMaterialCount;++i) {
                auto& m=module.mMaterials[i];
                if (name!=m.mName) continue;
                setMaterial(module,m,item);
                if (name.compare(0,8,"mat_road")==0) {
                    const int slot=name.size()>8 ? name[8]-'0'+1 : 0;
                    if (slot>=0 && slot<6) module.mRoadSurfaceMat[slot]=i;
                }
                gNamedResourceStorage.AddResource(m.mName,&m);
            }
        }
    }
    return true;
}
}
