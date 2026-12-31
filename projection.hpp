#pragma once
#include "scene.hpp"
#include <fstream>
#include <stdexcept>

namespace scene {
// Lift the clean background into camera space. The generated colors stay
// registered to the original rays, even when the playback camera translates.
static Geometry skylineMesh(const std::string& path) {
    constexpr int widthPx = 1672, heightPx = 941;
    constexpr int cols = widthPx/2, rows = heightPx/2+1;
    std::ifstream file(path,std::ios::binary);
    vector<uint8_t> depth(cols*rows);
    if (!file.read(reinterpret_cast<char*>(depth.data()),depth.size()) || file.peek()!=EOF)
        throw std::runtime_error("Invalid or missing midtown.depth");

    // Bound the disparity slope at occlusion edges. A depth step folded
    // through itself would turn a straight rooftop into a wobbling edge.
    auto relax = [&](int i,int j) {
        depth[i] = std::min<int>(depth[i],depth[j]+4);
    };
    for (int i=0;i<cols*rows;++i) {
        if (i%cols) relax(i,i-1);
        if (i>=cols) relax(i,i-cols);
    }
    for (int i=cols*rows-1;i>=0;--i) {
        if (i%cols!=cols-1) relax(i,i+1);
        if (i+cols<cols*rows) relax(i,i+cols);
    }

    Geometry mesh;
    mesh.vertices.reserve(cols*rows+128);
    mesh.indices.reserve(6*(cols-1)*(rows-1)+384);
    auto point = [&](float x,float y,float disparity,float textureX,float textureY) {
        float z = 1.0f/(0.035f+disparity);
        float3 position = {(2*x-widthPx)*z/heightPx,(heightPx-2*y)*z/heightPx,-z};
        // UVs occupy the normal slot for projection geometry.
        mesh.vertices.push_back({position,{textureX/1800.f,textureY/heightPx,0}});
    };
    auto quad = [&](uint32_t k, uint32_t step) {
        mesh.indices.insert(mesh.indices.end(),{k,k+step,k+1,k+1,k+step,k+step+1});
    };
    for (int row=0; row<rows; ++row) {
        for (int col=0; col<cols; ++col) {
            int i = row*cols+col;
            float x = col==cols-1 ? widthPx : col*2+0.5f;
            float y = row==rows-1 ? heightPx : row*2+0.5f;
            point(x,y,depth[i]/255.f,x,y);
            if (row && col) quad(i-cols-1,cols);
        }
    }

    // Separate the landmark so its spire never drags the distant skyline.
    // Silhouette stations are (left, right, row) in the source camera.
    struct Span { float left, right, y; };
    const Span tower[] = {
        {884,885.5,100},{883.5,885.5,132},{883,886,150},{882,887,166},
        {881,888,177},{882,887,191},{877,891,194},{877,892,204},
        {875,893,208},{874,895,227},{868,900,261},{862,906,265},
        {861,909,278},{853,917,279},{853,917,289},{850,919,290},
        {850,919,313},{841,927,314},{840,927,356},{837,930,357},
        {834,931,493},{832,931,590},{823,931,594},{823,931,643},
        {823,918,645},{823,911,649},{823,908,657},{828,908,664},
        {828,905,672},{849,905,676},{857,898,681},{869,898,687},
        {869,880,701}
    };
    uint32_t first = mesh.vertices.size();
    for (auto span : tower) {
        for (float x : {span.left,span.right}) {
            float disparity = 0.445f + 0.00012f*(span.y-350) - 0.00015f*(x-884);
            point(x,span.y,disparity,widthPx+x-816,span.y-80);
        }
        if (mesh.vertices.size()>first+2) quad(mesh.vertices.size()-4,2);
    }
    return mesh;
}
} // namespace scene
