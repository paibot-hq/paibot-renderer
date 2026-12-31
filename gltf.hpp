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
struct Material {
    float3 color{1,1,1};
    float metallic=1, roughness=1;
    float3 emission{0,0,0};
    float clearcoat=0, clearcoatRoughness=0;
};
struct Materials {
    vector<Material> list;
    vector<uint32_t> triangle;
};

namespace glb {
constexpr size_t vertexLimit = 12'000'000, indexLimit = 48'000'000;
static void require(bool value, const char *reason) {
    if (!value) throw std::runtime_error(std::string("GLB: ")+reason);
}

static Material readMaterial(const cgltf_material& src) {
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
    factor(pbr.base_color_factor[3]);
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
    require(data->extensions_required_count==0,"required extension not supported");
    require(cgltf_load_buffers(&opts,raw,nullptr)==cgltf_result_success,"cannot read BIN");
    require(cgltf_validate(raw)==cgltf_result_success,"invalid glTF");
    auto active=data->scene ? data->scene : data->scenes;
    require(!active || active->nodes_count,"empty scene");
    Geometry result;
    Materials decoded;
    if (materials) {
        decoded.list.reserve(data->materials_count);
        for (size_t i=0;i<data->materials_count;++i)
            decoded.list.push_back(glb::readMaterial(data->materials[i]));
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
            glb::append(result,node,part);
            if (materials) {
                size_t index=part.material ? part.material-data->materials : data->materials_count;
                if (index==decoded.list.size()) decoded.list.emplace_back();
                // A primitive can lose degenerate faces while generating normals.
                decoded.triangle.resize(result.indices.size()/3,uint32_t(index));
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
