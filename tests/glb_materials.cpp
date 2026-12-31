// scene.hpp also defines static mesh builders used only by the renderer.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../scene.hpp"
#pragma GCC diagnostic pop
#include "../gltf.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace scene;
namespace fs = std::filesystem;

static void writeGLB(const fs::path& path, const std::string& secondMaterial, float metallic) {
    std::string json=R"({
        "asset":{"version":"2.0"},
        "extensionsUsed":["KHR_materials_clearcoat","KHR_materials_emissive_strength"],
        "buffers":[{"byteLength":72}],
        "bufferViews":[{"buffer":0,"byteLength":72}],
        "accessors":[
            {"bufferView":0,"componentType":5126,"count":6,"type":"VEC3"},
            {"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"}
        ],
        "materials":[
            {"pbrMetallicRoughness":{"baseColorFactor":[0,1,0,1]}},
            {"pbrMetallicRoughness":{"baseColorFactor":[0.25,0.5,1,1],
                "roughnessFactor":0.75,"metallicFactor":)"+std::to_string(metallic)+R"(},
             "emissiveFactor":[1,0.5,0],
             "extensions":{"KHR_materials_emissive_strength":{"emissiveStrength":4},
                           "KHR_materials_clearcoat":{"clearcoatFactor":0.5,"clearcoatRoughnessFactor":0.25}}}
        ],
        "meshes":[{"primitives":[
            {"attributes":{"POSITION":0},"material":1},
            {"attributes":{"POSITION":1})"+secondMaterial+R"(}
        ]}],
        "nodes":[{"mesh":0}],
        "scenes":[{"nodes":[0]}],"scene":0
    })";
    while (json.size()%4) json+=' ';
    const float positions[]={0,0,0, 1,0,0, 0,1,0, 0,0,0, 0,0,0, 0,0,0};
    const uint32_t header[]={0x46546c67,2,uint32_t(28+json.size()+sizeof(positions)),
                             uint32_t(json.size()),0x4e4f534a};
    const uint32_t bin[]={sizeof(positions),0x004e4942};
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(header),sizeof(header));
    out << json;
    out.write(reinterpret_cast<const char*>(bin),sizeof(bin));
    out.write(reinterpret_cast<const char*>(positions),sizeof(positions));
    out.close();
    assert(out);
}

int main() {
    std::string dir=(fs::temp_directory_path()/"materials.XXXXXX").string();
    if (!mkdtemp(dir.data())) return 1;
    auto file=fs::path(dir)/"model.glb";
    writeGLB(file,R"(,"material":0)",0.125f);
    Materials materials;
    auto model=loadGLB(file.string(),true,&materials);
    assert(model.indices.size()==6);
    assert(model.indices==loadGLB(file.string()).indices);
    assert(materials.triangle.size()==model.indices.size()/3);
    assert(materials.triangle==vector<uint32_t>({1,0}));
    assert(materials.list.size()==2);
    const auto& m=materials.list[1];
    assert(m.color.x==0.25f && m.color.y==0.5f && m.color.z==1);
    assert(m.metallic==0.125f && m.roughness==0.75f);
    assert(m.emission.x==4 && m.emission.y==2 && m.emission.z==0);
    assert(m.clearcoat==0.5f && m.clearcoatRoughness==0.25f);
    assert(materials.list[0].color.x==0 && materials.list[0].color.y==1);

    writeGLB(file,"",1);
    model=loadGLB(file.string(),false,&materials);
    assert(materials.list.size()==3);
    assert(materials.triangle==vector<uint32_t>({1,2}));
    const auto& fallback=materials.list[2];
    assert(fallback.color.x==1 && fallback.color.y==1 && fallback.color.z==1);
    assert(fallback.metallic==1 && fallback.roughness==1);
    assert(fallback.emission.x==0 && fallback.emission.y==0 && fallback.emission.z==0);
    assert(fallback.clearcoat==0 && fallback.clearcoatRoughness==0);

    writeGLB(file,"",1.5f);
    try {
        loadGLB(file.string(),true,&materials);
        assert(false);
    } catch (const std::runtime_error&) {
        assert(loadGLB(file.string()).indices==model.indices);
    }
    fs::remove_all(dir);
    std::cout << "GLB material tests passed\n";
}
