#include "cuda_lighting.hpp"
#include <cuda_runtime.h>
#include <stdexcept>
#include <string>
#include <cmath>

namespace scene {
namespace {
void check(cudaError_t status) {
    if (status!=cudaSuccess)
        throw std::runtime_error(std::string("CUDA: ")+cudaGetErrorString(status));
}
template<typename T> struct Allocation {
    T *ptr=nullptr;
    explicit Allocation(size_t count) { check(cudaMalloc(&ptr,count*sizeof(T))); }
    ~Allocation() { cudaFree(ptr); }
    Allocation(const Allocation&)=delete;
    Allocation& operator=(const Allocation&)=delete;
};

__device__ float3 project(LightPoint p,int size,bool roofs) {
    if (!roofs) { p.x+=2.4f*p.y; p.z-=2.0f*p.y; }
    return make_float3((p.x+16)*(size/32.f)-0.5f,(p.z+16)*(size/32.f)-0.5f,p.y);
}

// One warp covers a triangle. Small triangles use a single pass and large
// ones iterate over the clipped rectangle in coalesced horizontal bands.
__global__ void raster(const LightPoint* vertices,const uint32_t* index,
                       unsigned count,int side,bool roofs,float* depth) {
    unsigned triangle=(blockIdx.x*blockDim.x+threadIdx.x)/32;
    if (triangle>=count) return;
    index+=triangle*3;
    auto p=vertices[index[0]];
    if (roofs && (p.finish<0.5f || p.finish>1.5f)) return;
    float3 a=project(p,side,roofs);
    float3 b=project(vertices[index[1]],side,roofs);
    float3 c=project(vertices[index[2]],side,roofs);
    if (a.z<=0 && b.z<=0 && c.z<=0) return;
    float x1=b.x-a.x,y1=b.y-a.y,x2=c.x-a.x,y2=c.y-a.y;
    float det=x1*y2-x2*y1;
    if (fabsf(det)<1.e-5f) return;
    int left=max(0,int(ceilf(fminf(a.x,fminf(b.x,c.x)))));
    int right=min(side-1,int(floorf(fmaxf(a.x,fmaxf(b.x,c.x)))));
    int top=max(0,int(ceilf(fminf(a.y,fminf(b.y,c.y)))));
    int bottom=min(side-1,int(floorf(fmaxf(a.y,fmaxf(b.y,c.y)))));
    if (left>right || top>bottom) return;
    int width=right-left+1;
    for (int i=threadIdx.x%32;i<width*(bottom+1-top);i+=32) {
        int x=left+i%width, y=top+i/width;
        float u=((x-a.x)*y2-(y-a.y)*x2)/det;
        float v=((y-a.y)*x1-(x-a.x)*y1)/det;
        if (u>=0 && v>=0 && u+v<=1) {
            float h=a.z+u*(b.z-a.z)+v*(c.z-a.z);
            // Positive IEEE-754 floats have the same ordering as unsigned bits.
            // Concurrent overdraw must retain the tallest fragment.
            if (h>0) atomicMax(reinterpret_cast<unsigned*>(depth+y*side+x),__float_as_uint(h));
        }
    }
}
} // namespace

std::vector<float> cudaHeights(const std::vector<LightPoint>& points,
                               const std::vector<uint32_t>& indices,int side,bool roofs) {
    if (indices.empty() || indices.size()%3 || side<1 || side>16384)
        throw std::invalid_argument("CUDA requires a nonempty triangle list and a valid map size");
    for (auto i:indices)
        if (i>=points.size()) throw std::out_of_range("CUDA lighting index out of bounds");
    size_t bytes=size_t(side)*side*sizeof(float);
    std::vector<float> map(size_t(side)*side);
    Allocation<LightPoint> data(points.size());
    Allocation<uint32_t> elements(indices.size());
    Allocation<float> result(map.size());
    check(cudaMemcpy(data.ptr,points.data(),points.size()*sizeof(LightPoint),cudaMemcpyHostToDevice));
    check(cudaMemcpy(elements.ptr,indices.data(),indices.size()*sizeof(uint32_t),cudaMemcpyHostToDevice));
    check(cudaMemset(result.ptr,0,bytes));
    unsigned tris=unsigned(indices.size()/3);
    raster<<<(tris+3)/4,128>>>(data.ptr,elements.ptr,tris,side,roofs,result.ptr);
    check(cudaGetLastError());
    check(cudaMemcpy(map.data(),result.ptr,bytes,cudaMemcpyDeviceToHost));
    return map;
}
} // namespace scene
