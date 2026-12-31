#pragma once
#include "scene.hpp"
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

// Include the implementation from this single translation unit on each OS.
#define CGLTF_IMPLEMENTATION
#include "vendor/cgltf.h"

namespace scene {
// One image as a material uses it. The renderer decodes the bytes.
struct Map {
    enum Wrap { repeat, clamp, mirror };
    int image=-1, set=0, wrapU=repeat, wrapV=repeat;
    float2 shift{0,0}, scale{1,1};
    float turn=0, strength=1;
    float2 at(float2 uv) const {
        uv*=scale;
        float c=std::cos(turn), s=std::sin(turn);
        return float2{c*uv.x+s*uv.y,c*uv.y-s*uv.x}+shift;
    }
};
struct Material {
    enum Alpha { opaque, mask, blend };
    float3 color{1,1,1};
    float metallic=1, roughness=1;
    float3 emission{0,0,0};
    float clearcoat=0, clearcoatRoughness=0;
    float alpha=1, cutoff=0.5f;
    int alphaMode=opaque;
    Map baseMap, roughMap, normalMap, emissionMap;
};
// Per vertex. A triangle whose texture is mirrored uses the second tangent.
struct Attributes { float2 uv[2]; float4 tangent[2]; };
struct Materials {
    vector<vector<unsigned char>> images;  // encoded files; empty when no material uses one
    vector<Attributes> attributes;         // empty without images
    vector<Material> list;
    vector<uint32_t> triangle;
};

namespace glb {
constexpr size_t vertexLimit = 12'000'000, indexLimit = 48'000'000;
static void require(bool value, const char *reason) {
    if (!value) throw std::runtime_error(std::string("GLB: ")+reason);
}

static Map readMap(const cgltf_data& data, const cgltf_texture_view& src) {
    Map m;
    if (!src.texture) return m;
    require(src.texture->image,"unsupported image format; use PNG or JPEG");
    m.image=int(src.texture->image-data.images);
    m.set=src.texcoord;
    m.strength=src.scale;
    if (auto sampler=src.texture->sampler) {
        auto wrap=[](int mode) { return mode==33071 ? Map::clamp : mode==33648 ? Map::mirror : Map::repeat; };
        m.wrapU=wrap(sampler->wrap_s);
        m.wrapV=wrap(sampler->wrap_t);
    }
    if (src.has_transform) {
        const auto& t=src.transform;
        m.shift={t.offset[0],t.offset[1]};
        m.scale={t.scale[0],t.scale[1]};
        m.turn=t.rotation;
        if (t.has_texcoord) m.set=t.texcoord;
    }
    require(m.set==0 || m.set==1,"only TEXCOORD_0 and TEXCOORD_1 are supported");
    require(std::isfinite(m.shift.x+m.shift.y+m.scale.x+m.scale.y+m.turn+m.strength),"invalid texture transform");
    return m;
}

static Material readMaterial(const cgltf_data& data, const cgltf_material& src) {
    auto factor=[](float value) {
        require(value>=0 && value<=1,"material factor outside [0,1]");
        return value;
    };
    const auto& pbr=src.pbr_metallic_roughness;
    float strength=src.has_emissive_strength ? src.emissive_strength.emissive_strength : 1.f;
    require(std::isfinite(strength) && strength>=0,"invalid emissive strength");
    Material m;
    for (int i=0;i<3;++i) {
        m.color[i]=factor(pbr.base_color_factor[i]);
        m.emission[i]=factor(src.emissive_factor[i])*strength;
    }
    m.alpha=factor(pbr.base_color_factor[3]);
    m.alphaMode=src.alpha_mode==cgltf_alpha_mode_mask ? Material::mask :
                src.alpha_mode==cgltf_alpha_mode_blend ? Material::blend : Material::opaque;
    m.cutoff=src.alpha_cutoff;
    m.baseMap=readMap(data,pbr.base_color_texture);
    m.roughMap=readMap(data,pbr.metallic_roughness_texture);
    m.normalMap=readMap(data,src.normal_texture);
    m.emissionMap=readMap(data,src.emissive_texture);
    m.metallic=factor(pbr.metallic_factor);
    m.roughness=factor(pbr.roughness_factor);
    m.clearcoat=factor(src.clearcoat.clearcoat_factor);
    m.clearcoatRoughness=factor(src.clearcoat.clearcoat_roughness_factor);
    return m;
}

// Decode directly into the shared indexed vertex buffer. The default scene
// is flattened once. Normal vectors use the cofactor (inverse transpose).
static void append(Geometry& out, const cgltf_node& node, const cgltf_primitive& part) {
    require(part.type==cgltf_primitive_type_triangles,"only triangle meshes are supported");
    const cgltf_accessor *pos=nullptr,*normal=nullptr;
    for (size_t k=0;k<part.attributes_count;++k) {
        auto attr=part.attributes[k];
        if (attr.type==cgltf_attribute_type_position) pos=attr.data;
        if (attr.type==cgltf_attribute_type_normal) normal=attr.data;
    }
    require(pos && pos->count && pos->type==cgltf_type_vec3,"missing POSITION");
    require(!normal || (normal->type==cgltf_type_vec3 && normal->count==pos->count),"invalid NORMAL");
    require(pos->count<=vertexLimit-out.vertices.size(),"too many vertices");
    auto elem=part.indices;
    size_t count=elem ? elem->count : pos->count;
    require(count && count%3==0 && count<=indexLimit-out.indices.size(),"invalid triangle count");
    require(!elem || (!elem->is_sparse && elem->type==cgltf_type_scalar),"unsupported index layout");

    float m[16];
    cgltf_node_transform_world(&node,m);
    float3 a={m[0],m[1],m[2]}, b={m[4],m[5],m[6]}, c={m[8],m[9],m[10]}, d={m[12],m[13],m[14]};
    float3 nx=cross(b,c), ny=cross(c,a), nz=cross(a,b);
    float det=dot(a,nx);
    require(std::isfinite(det) && det!=0.f,"singular node transform");
    uint32_t first=uint32_t(out.vertices.size());
    out.vertices.resize(first+pos->count);
    auto decode=[&](const cgltf_accessor *attr,bool isNormal) {
        vector<float> src(3*attr->count);
        require(cgltf_accessor_unpack_floats(attr,src.data(),src.size())==src.size(),"invalid attribute");
        for (size_t k=0;k<attr->count;++k) {
            auto v=src.data()+k*3;
            auto& dst=out.vertices[first+k];
            if (isNormal) {
                float3 n=nx*v[0]+ny*v[1]+nz*v[2];
                float len=length(n);
                require(len>0 && std::isfinite(len),"invalid normal");
                dst.normal=n*((det<0 ? -1.f : 1.f)/len);
            } else {
                dst.position=d+a*v[0]+b*v[1]+c*v[2];
                dst.normal=float3{0,0,0};
            }
        }
    };
    decode(pos,false);
    if (normal) decode(normal,true);
    for (size_t k=0;k<count;k+=3) {
        uint32_t ix[3];
        for (int j=0;j<3;++j) {
            size_t key=elem ? cgltf_accessor_read_index(elem,k+j) : k+j;
            require(key<pos->count,"invalid triangle index");
            ix[j]=first+uint32_t(key);
        }
        if (det<0) std::swap(ix[1],ix[2]);
        if (!normal) {
            auto p=out.vertices[ix[0]].position;
            float3 n=cross(out.vertices[ix[1]].position-p,out.vertices[ix[2]].position-p);
            if (length(n)==0) continue;
            for (auto index:ix) out.vertices[index].normal+=n;
        }
        out.indices.insert(out.indices.end(),ix,ix+3);
    }
    if (!normal) {
        for (size_t k=first;k<out.vertices.size();++k) {
            auto& n=out.vertices[k].normal;
            n=length(n)>0 ? normalize(n) : float3{0,1,0};
        }
    }
}

// Texture coordinates and tangents for the vertices that append() just added.
static void appendAttributes(Materials& out, const Geometry& model, size_t firstIndex, size_t firstVertex,
                             const cgltf_node& node, const cgltf_primitive& part, const Material& material) {
    out.attributes.resize(model.vertices.size());
    size_t count=model.vertices.size()-firstVertex;
    const cgltf_accessor *uv[2]={},*tangent=nullptr;
    for (size_t k=0;k<part.attributes_count;++k) {
        auto attr=part.attributes[k];
        if (attr.type==cgltf_attribute_type_texcoord && attr.index<2) uv[attr.index]=attr.data;
        if (attr.type==cgltf_attribute_type_tangent) tangent=attr.data;
    }
    for (auto map : {&material.baseMap,&material.roughMap,&material.normalMap,&material.emissionMap})
        require(map->image<0 || uv[map->set],"a textured mesh has no texture coordinates");
    vector<float> src;
    for (int set=0;set<2;++set) if (uv[set]) {
        require(uv[set]->type==cgltf_type_vec2 && uv[set]->count==count,"invalid TEXCOORD");
        src.resize(2*count);
        require(cgltf_accessor_unpack_floats(uv[set],src.data(),src.size())==src.size(),"invalid attribute");
        for (size_t k=0;k<count;++k) {
            require(std::isfinite(src[2*k]) && std::isfinite(src[2*k+1]),"non-finite texture coordinate");
            out.attributes[firstVertex+k].uv[set]={src[2*k],src[2*k+1]};
        }
    }
    if (material.normalMap.image<0) return;

    vector<float3> sum[2];
    for (auto& s : sum) s.assign(count,float3{0,0,0});
    if (tangent) {
        require(tangent->type==cgltf_type_vec4 && tangent->count==count,"invalid TANGENT");
        float m[16];
        cgltf_node_transform_world(&node,m);
        float3 a={m[0],m[1],m[2]}, b={m[4],m[5],m[6]}, c={m[8],m[9],m[10]};
        float flip=dot(a,cross(b,c))<0 ? -1.f : 1.f;
        src.resize(4*count);
        require(cgltf_accessor_unpack_floats(tangent,src.data(),src.size())==src.size(),"invalid attribute");
        for (size_t k=0;k<count;++k) {
            auto t=src.data()+4*k;
            float3 v=a*t[0]+b*t[1]+c*t[2];
            float len=length(v);
            // Some exporters write zero tangents where the mapping collapses.
            if (!(len>0) || !std::isfinite(len)) v=float3{0,0,0};
            else v=v*(1/len);
            for (int side=0;side<2;++side) {
                sum[side][k]=v;
                out.attributes[firstVertex+k].tangent[side].w=(t[3]<0 ? -1.f : 1.f)*flip;
            }
        }
    } else {
        // The directions in which u grows, weighted by the corner angles.
        for (size_t k=firstIndex;k<model.indices.size();k+=3) {
            float3 p[3];
            float2 q[3];
            for (int j=0;j<3;++j) {
                auto index=model.indices[k+j];
                p[j]=model.vertices[index].position;
                q[j]=material.normalMap.at(out.attributes[index].uv[material.normalMap.set]);
            }
            float3 e1=p[1]-p[0], e2=p[2]-p[0];
            float2 d1=q[1]-q[0], d2=q[2]-q[0];
            float area=d1.x*d2.y-d2.x*d1.y;
            // v runs down the image, so an upright mapping has a negative area.
            float3 along=(e1*d2.y-e2*d1.y)*(area<0 ? -1.f : 1.f);
            float len=length(along);
            if (area==0 || !(len>0)) continue;
            along=along*(1/len);
            for (int j=0;j<3;++j) {
                float3 x=p[(j+1)%3]-p[j], y=p[(j+2)%3]-p[j];
                float angle=std::atan2(length(cross(x,y)),dot(x,y));
                sum[area<0 ? 0 : 1][model.indices[k+j]-firstVertex]+=along*angle;
            }
        }
        for (size_t k=0;k<count;++k) {
            out.attributes[firstVertex+k].tangent[0].w=1;
            out.attributes[firstVertex+k].tangent[1].w=-1;
        }
    }
    for (int side=0;side<2;++side) for (size_t k=0;k<count;++k) {
        float3 n=model.vertices[firstVertex+k].normal, t=sum[side][k];
        t=t-n*dot(n,t);
        if (!(length(t)>1e-6f)) t=cross(std::abs(float(n.y))<0.9f ? float3{0,1,0} : float3{1,0,0},n);
        t=normalize(t);
        auto& dst=out.attributes[firstVertex+k].tangent[side];
        dst=float4{t.x,t.y,t.z,dst.w};
    }
}
} // namespace glb

static Geometry loadGLB(const std::string& file, bool fit=true, Materials *materials=nullptr) {
    using glb::require;
    std::ifstream in(file,std::ios::binary|std::ios::ate);
    auto size=in.tellg();
    require(size>=20 && size<=512*1024*1024,"missing file or invalid file size");
    vector<unsigned char> bytes(static_cast<size_t>(size));
    in.seekg(0);
    require(bool(in.read(reinterpret_cast<char*>(bytes.data()),size)),"short read");
    cgltf_options opts{};
    opts.type=cgltf_file_type_glb;
    cgltf_data *raw=nullptr;
    require(cgltf_parse(&opts,bytes.data(),bytes.size(),&raw)==cgltf_result_success,"cannot parse glTF 2.0 binary");
    std::unique_ptr<cgltf_data,decltype(&cgltf_free)> data(raw,cgltf_free);
    require(data->buffers_count==1 && !data->buffers[0].uri,"use a self-contained GLB");
    for (size_t i=0;i<data->extensions_required_count;++i)
        require(materials && std::string(data->extensions_required[i])=="KHR_texture_transform","required extension not supported");
    require(cgltf_load_buffers(&opts,raw,nullptr)==cgltf_result_success,"cannot read BIN");
    require(cgltf_validate(raw)==cgltf_result_success,"invalid glTF");
    auto active=data->scene ? data->scene : data->scenes;
    require(!active || active->nodes_count,"empty scene");
    Geometry result;
    Materials decoded;
    if (materials) {
        decoded.list.reserve(data->materials_count);
        for (size_t i=0;i<data->materials_count;++i)
            decoded.list.push_back(glb::readMaterial(*data,data->materials[i]));
        bool textured=false;
        for (auto& m : decoded.list)
            for (auto map : {&m.baseMap,&m.roughMap,&m.normalMap,&m.emissionMap}) textured|=map->image>=0;
        if (textured) for (size_t i=0;i<data->images_count;++i) {
            auto view=data->images[i].buffer_view;
            decoded.images.emplace_back();
            if (!view) continue;  // reported when a material needs it
            auto first=cgltf_buffer_view_data(view);
            require(first,"cannot read an image");
            decoded.images.back().assign(first,first+view->size);
        }
    }
    for (size_t i=0;i<data->nodes_count;++i) {
        const auto& node=data->nodes[i];
        if (!node.mesh) continue;
        const auto *root=&node;
        while (root->parent) root=root->parent;
        if (active && std::find(active->nodes,active->nodes+active->nodes_count,root)==active->nodes+active->nodes_count) continue;
        require(!node.skin && !node.mesh->weights_count,"bake deformation before export");
        for (size_t j=0;j<node.mesh->primitives_count;++j) {
            const auto& part=node.mesh->primitives[j];
            size_t firstIndex=result.indices.size(), firstVertex=result.vertices.size();
            glb::append(result,node,part);
            if (materials) {
                size_t index=part.material ? part.material-data->materials : data->materials_count;
                if (index==decoded.list.size()) decoded.list.emplace_back();
                // A primitive can lose degenerate faces while generating normals.
                decoded.triangle.resize(result.indices.size()/3,uint32_t(index));
                if (!decoded.images.empty())
                    glb::appendAttributes(decoded,result,firstIndex,firstVertex,node,part,decoded.list[index]);
            }
        }
    }
    require(!result.indices.empty(),"no triangles found");
    float3 lo=result.vertices.front().position,hi=lo;
    for (auto& v:result.vertices) for (int k=0;k<3;++k) {
        require(std::isfinite(v.position[k]),"non-finite position");
        lo[k]=std::min(float(lo[k]),float(v.position[k]));
        hi[k]=std::max(float(hi[k]),float(v.position[k]));
    }
    auto span=hi-lo;
    float sizeMax=std::max({span.x,span.y,span.z});
    require(sizeMax>0 && std::isfinite(sizeMax),"invalid bounds");
    if (fit) for (auto& v:result.vertices) v.position=(v.position-0.5f*(lo+hi))*(3.f/sizeMax);
    if (materials) *materials=std::move(decoded);
    return result;
}
} // namespace scene
