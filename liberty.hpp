#pragma once
#include "gltf.hpp"
#include <random>
#include <filesystem>

namespace scene {
// Harbour dimensions below are in metres. Keep one draw call by packing
// the finish and normal into the same stream used by the train.
struct Harbor {
    Geometry mesh;
    enum Finish { Copper=32, Flame=36, Stone=40, Slate=44, Lawn=48, Leaves=52,
                  Concrete=56, Glass=60, Iron=64, Foam=68, HarborBlue=72, Lamp=76 };
    void add(float3 p,float3 n,Finish material) {
        n.y=float(material)+0.84f*n.y;
        mesh.vertices.push_back({p*0.01f,n});
    }
    void panel(float3 a,float3 b,float3 c,float3 d,Finish finish) {
        auto k=uint32_t(mesh.vertices.size());
        float3 n=normalize(cross(b-a,c-a));
        for (auto v:{a,b,c,d}) add(v,n,finish);
        mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k+2,k+1,k+3});
    }
    void box(float3 o,float w,float h,float d,Finish finish) {
        const float3 x={w/2,0,0}, y={0,h/2,0}, z={0,0,d/2};
        auto walls=[&](float3 u,float3 v,float3 n) {
            panel(o+n-u-v,o+n+u-v,o+n-u+v,o+n+u+v,finish);
            panel(o-n+u-v,o-n-u-v,o-n+u+v,o-n-u+v,finish);
        };
        walls(x,y,z); walls(y,z,x); walls(z,x,y);
    }
    void ring(float base,float top,float rx,float rz,float scale,int count,Finish finish,float teeth=0) {
        auto edge=[&](int i) {
            float a=tau*i/count;
            float r=(i%2) ? 1.f : 1.f+teeth;
            return float3{rx*r*cosf(a),0,rz*r*sinf(a)};
        };
        float3 lo={0,base,0},hi={0,top,0};
        for (int i=0;i<count;i++) {
            auto a=edge(i),b=edge(i+1);
            panel(lo+b,lo+a,hi+b*scale,hi+a*scale,finish);
            uint32_t k=mesh.vertices.size();
            for (auto v:{hi,hi+b*scale,hi+a*scale}) add(v,{0,1,0},finish);
            mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2});
        }
    }
    void sculpture(const std::string& path) {
        auto statue=loadGLB(path);
        auto base=uint32_t(mesh.vertices.size());
        for (auto v : statue.vertices) {
            auto p=v.position*(46.f/3.f)+float3{1.86f,69.85f,0};
            add(p,v.normal,p.y>89.6f ? Flame : Copper);
        }
        for (auto i : statue.indices) mesh.indices.push_back(base+i);
    }
    void pedestal() {
        ring(-4,2.75f,123,151,0.98f,88,Slate);
        ring(2.71f,3.25f,120,148,1,88,Concrete);
        ring(3.25f,3.45f,115,143,1,88,Lawn);
        ring(3.45f,9,53,53,0.94f,22,Stone,0.29f);
        ring(9,9.58f,51,51,1,22,Concrete,0.29f);
        ring(9.58f,10,48,48,1,22,Lawn,0.29f);
        box({0,12.5f,0},37,5,37,Stone);
        box({0,15,0},38,0.55f,38,Concrete);
        box({0,16.7f,0},32,3,32,Stone);
        box({0,18.5f,0},33,0.86f,33,Concrete);
        box({0,25,0},25,12.2f,25,Stone);
        box({0,31,0},26,0.83f,26,Concrete);
        box({0,36.1f,0},22,10.1f,22,Stone);
        box({0,41.35f,0},23,0.77f,23,Concrete);
        box({0,42.8f,0},21,2.3f,21,Slate);
        box({0,44.1f,0},24,0.84f,24,Stone);
        box({0,45.58f,0},18,2.26f,18,Stone);
        for (int i=0;i<4;++i) {
            float a=tau*i/4;
            float3 n={cosf(a),0,sinf(a)}, u={-n.z,0,n.x};
            auto detail=[&](float x,float y,float z,float w,float h,float d,Finish material) {
                box(n*z+float3{0,y,0}+u*x,i%2?w:d,h,i%2?d:w,material);
            };
            for(int j=-4;j<=4;++j) {
                detail(j*2.5f,35.1f,11.01f,1.3f,5.35f,0.16f,Iron);
                detail(j*2.5f,38.63f,11.36f,1.78f,1.6f,0.72f,Stone);
                detail(j*3.1f,15.88f,16.1f,1.68f,1.45f,0.36f,Slate);
                detail(j*2.6f,42.56f,10.5f,1.12f,1.46f,0.34f,Iron);
            }
            for(int j=-5;j<=5;++j)
                detail(j*2.11f,24.98f,12.46f,0.55f,11.8f,0.89f,Stone);
            for(int j=-20;j<=20;++j)
                detail(j*0.57f,45.02f,11.74f,0.063f,1.21f,0.082f,Iron);
            detail(0,45.61f,11.74f,23.5f,0.09f,0.13f,Iron);
            detail(0,12.2f,18.62f,4.74f,4.4f,0.24f,Iron);
            detail(0,22.8f,12.55f,3.94f,6.26f,0.24f,Slate);
        }
    }
    void bay() {
        std::mt19937 rng(81121);
        auto random=[&](){return std::generate_canonical<float,24>(rng);};
        for (int i=0;i<245;++i) {
            float a=random()*tau,r=0.62f+random()*0.31f;
            float3 p={r*121*cosf(a),3.4f,r*148*sinf(a)};
            if (fabsf(p.x)<10 || (p.z<20 && fabsf(p.x)<51) || (p.x<-75 && p.z<0)) continue;
            float h=2.9f+4.7f*random();
            box(p+float3{0,h*0.32f,0},0.39f,h*0.68f,0.39f,Slate);
            for(int j=0;j<3;++j) {
                float3 center=p+float3{random()*3-1,h+random()*1.73f,random()*3-1};
                float scale=1.6f+2.f*random();
                for (int row=0;row<6;++row) {
                    float t=-tau/4+row*tau/12;
                    for(int k=0;k<9;++k) {
                        auto ray=[&](float v,int id) {
                            return float3{cosf(v)*cosf(tau*id/9),sinf(v),cosf(v)*sinf(tau*id/9)};
                        };
                        uint32_t start=mesh.vertices.size();
                        for(auto n:{ray(t,k),ray(t,k+1),ray(t+tau/12,k),ray(t+tau/12,k+1)})
                            add(center+n*scale*(0.91f+random()*0.16f),n,Leaves);
                        mesh.indices.insert(mesh.indices.end(),{start,start+1,start+2,start+2,start+1,start+3});
                    }
                }
            }
        }
        box({0,3.45f,96},12,0.24f,92,Concrete);
        box({0,3.0f,161},7,1.05f,32,Stone);
        for (int side:{-1,1}) for (int i=0;i<28;++i) {
            float x=side*5.62f,z=67+i*2.85f;
            box({x,4.68f,z},0.103f,2.34f,0.11f,Iron);
            if (i%3==0) box({x,6.22f,z},0.31f,0.52f,0.31f,Lamp);
        }
        for (int row=0;row<4;row++) for (int i=-19;i<=19;i++) {
            float x=107*i+random()*59, z=-2750+0.00029f*x*x-row*102;
            float h=35.f+random()*random()*246.f;
            box({x,h/2,z},45+random()*53,h,57,Glass);
            box({x,h+6,z},24,14,31,Glass);
        }
        // A faceted skyline landmark, in the direction of Lower Manhattan.
        box({240,184,-2592},68,368,68,Glass);
        box({240,391,-2592},49,46,49,Glass);
        box({240,470,-2592},3.6f,135,3.6f,Iron);
        for (int j=0;j<14;++j) {
            float a=tau*j/14+0.81f,r=281+random()*208;
            float x=cosf(a)*r,z=sinf(a)*r;
            box({x,1,z},9,3,34,Iron);
            box({x,3.2f,z},9.32f,1.51f,33,Concrete);
            for (float y:{4.24f,6.05f,7.86f}) {
                box({x,y,z},8.53f,1.34f,27,Stone);
                box({x,y+0.77f,z},8.91f,0.27f,28,Concrete);
            }
            box({x,9.11f,z},5.5f,1.92f,6,Glass);
        }
        // Water and its reflection are evaluated by the background ray.
    }
};

static Geometry libertyIsland(const std::string& path) {
    Harbor port;
    port.sculpture(path);
    port.pedestal();
    port.bay();
    return std::move(port.mesh);
}
} // namespace scene
