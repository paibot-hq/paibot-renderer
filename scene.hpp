#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#ifdef __APPLE__
#include <simd/simd.h>
#else
#include <glm/glm.hpp>
#endif

namespace scene {
#ifdef __APPLE__
using namespace simd;
#else
using float2 = glm::vec2;
using float3 = glm::vec3;
using float4 = glm::vec4;
using float4x4 = glm::mat4;
#endif
using std::vector;
constexpr float tau = 2 * M_PI;
constexpr int width = 1920, height = 1080;
constexpr int samples = 4;
constexpr int radius = 48, capacity = (2*radius+1)*(2*radius+1);
struct Vertex { float3 position, normal; };
struct Instance { float4 centerScale, color; };
struct Frame { float4x4 vp; float4 eyeTime, viewport; float4x4 train{}; };

// Centre a short shutter on each nominal timestamp. Each exposure is
// rendered independently, including the two sides of the loop seam.
struct Shutter {
    vector<uint16_t> sum;
    int count;
    Shutter(size_t bytes,bool smooth) : sum(smooth ? bytes : 0), count(smooth ? 4 : 1) {}
    float timeAt(int index,int frames,int sample) const {
        float offset = ((sample+0.5f)/count-0.5f)*0.5f;
        float t = (index+offset)/frames;
        return tau*(t<0 ? t+1 : t);
    }
    void collect(vector<uint8_t>& pixels,int sample) {
        if (count==1) return;
        if (!sample) std::fill(sum.begin(),sum.end(),uint16_t(0));
        for (size_t k=0;k<sum.size();++k) sum[k]+=pixels[k];
        if (sample+1==count) {
            for (size_t k=0;k<sum.size();++k) pixels[k]=(sum[k]+2)/4;
        }
    }
};

struct Geometry {
    vector<Vertex> vertices;
    vector<uint32_t> indices;
};

static float3 curve(float t) {
    float r = 1.12f + 0.46f*cosf(3*t);
    return {r*cosf(2*t), 0.66f*sinf(3*t), r*sinf(2*t)};
}

static Geometry knot() {
    vector<Vertex> vertices;
    vector<uint32_t> indices;
    constexpr int steps = 256, sides = 32;
    for (int i=0; i<steps; ++i) {
        float t = tau*i/steps;
        float3 tangent = normalize(curve(t+0.001f)-curve(t-0.001f));
        float3 u = normalize(cross(tangent, float3{0,1,0}));
        float3 v = cross(tangent, u);
        for (int j=0; j<sides; ++j) {
            float angle = tau*j/sides;
            float3 n = u*cosf(angle) + v*sinf(angle);
            vertices.push_back({curve(t)+0.255f*n, n});
            uint32_t a = i*sides+j, b = i*sides+(j+1)%sides;
            uint32_t c = (a+sides)%(steps*sides), d = (b+sides)%(steps*sides);
            indices.insert(indices.end(), {a,b,c, b,d,c});
        }
    }
    return {std::move(vertices),std::move(indices)};
}

// A bevel catches highlights along the top of each column.
static Geometry column() {
    vector<Vertex> vertices;
    vector<uint32_t> indices;
    auto ring = [](int i, float r, float y) -> float3 {
        float t = tau*i/6;
        return {r*cosf(t), y, r*sinf(t)};
    };
    for (int i=0; i<6; ++i) {
        float3 a = ring(i,1,0), b = ring(i+1,1,0);
        float3 c = ring(i,0.91,0.02), d = ring(i+1,0.91,0.02);
        auto face = [&](float3 p, float3 q, float3 r, float3 s) {
            float3 normal = normalize(cross(q-p,r-p));
            uint32_t k = vertices.size();
            for (auto point : {p,q,r,s}) vertices.push_back({point,normal});
            indices.insert(indices.end(), {k,k+1,k+2,k+2,k+1,k+3});
        };
        face(a-float3{0,1,0},a,b-float3{0,1,0},b);
        face(a,c,b,d);
        uint32_t k = vertices.size();
        for (auto p : {c,float3{0,0.02,0},d}) vertices.push_back({p,{0,1,0}});
        indices.insert(indices.end(), {k,k+1,k+2});
    }
    return {std::move(vertices),std::move(indices)};
}

#include "coaster.hpp"

static float4x4 lookFrom(float3 eye, float3 z, float3 up, float aspect, float zoom, float nearZ) {
    float3 x = normalize(cross(up,z)), y = cross(z,x);
    float4x4 view = transpose(float4x4{
        float4{x.x,x.y,x.z,-dot(x,eye)}, float4{y.x,y.y,y.z,-dot(y,eye)},
        float4{z.x,z.y,z.z,-dot(z,eye)}, float4{0,0,0,1}});
    constexpr float farZ = 90.f;
    float q = farZ/(nearZ-farZ);
    float4x4 projection = {float4{zoom/aspect,0,0,0}, float4{0,zoom,0,0},
                           float4{0,0,q,-1}, float4{0,0,q*nearZ,0}};
    return projection * view;
}

static float4x4 camera(float3 eye, float aspect) {
    return lookFrom(eye,normalize(eye),float3{0,1,0},aspect,2.25f,0.08f);
}

struct World {
    bool sunset = false, ride = false, flying = false;
    bool liberty=false;
    Coaster course;
    float3 pilot{};
    unsigned held = 0;
    bool hold(const char *key,bool down) {
        if (!city || ride || !key || !*key || key[1]) return false;
        constexpr const char *keys="wasdqe";
        for (int i=0;i<6;++i) {
            if (*key!=keys[i]) continue;
            if (down) held |= (1u<<i);
            else held &= ~(1u<<i);
            return true;
        }
        return false;
    }
    void navigate(float dt,float angle) {
        if (!held) return;
        auto axis = [&](int positive,int negative) {
            return float(int((held>>positive)&1)-int((held>>negative)&1));
        };
        float3 input = {axis(3,1),axis(0,2),axis(5,4)};
        if (length(input)==0) return;
        input *= dt*1.18f/length(input);
        fly(input.x,input.y,input.z,angle);
    }
    float seconds() const { return liberty ? 24.f : ride ? Coaster::duration : sunset ? 24.f : 10.f; }
    void fly(float right, float forward, float climb, float t) {
        if (!city || ride) return;
        if (!flying) {
            float a = yaw+t;
            float h = pitch+0.045f*sinf(t);
            pilot = float3{east,sunset ? 2.11f : 1.78f,south} +
                    distance*float3{cosf(h)*sinf(a),sinf(h),cosf(h)*cosf(a)};
            yaw = a;
            pitch = h;
            flying = true;
        }
        float3 x = {cosf(yaw),0,-sinf(yaw)};
        float3 z = {cosf(pitch)*sinf(yaw),sinf(pitch),cosf(pitch)*cosf(yaw)};
        pilot += right*x - forward*z + float3{0,climb,0};
        pilot.y = std::clamp(pilot.y,0.04f,12.f);
    }

    bool city = false, photo = false;
    float east = 0, south = 0;
    void resetCamera() {
        flying = false;
        held = 0;
        yaw = 0;
        east = sunset ? -0.04f : city ? -0.37f : 0;
        south = sunset ? 2.84f : city ? 2.69f : 0;
        pitch = photo ? 0 : sunset ? 0.15f : city ? 0.29f : 0.34f;
        // The 427 m tower on the west side extends to radius 8.30.
        distance = sunset && !ride ? 8.85f : city ? 8.1f : 6.3f;
    }

    vector<Instance> grid;
    size_t visible = 0;
    bool showGrid = true, cull = true;
    float yaw = 0, pitch = 0.34f, distance = 6.3f;

    World() {
        grid.reserve(capacity);
        for (int i=-radius; i<=radius; ++i) {
            for (int j=-radius; j<=radius; ++j) {
                float x = 0.6f*i, z = 0.693f*(j+0.5f*(i&1));
                float k = 0.5f+0.5f*sinf(12.17f*i+19.3f*j);
                grid.push_back({{x,-1.83f+0.12f*k,z,0.38f},
                                {0.012f,0.08f+0.15f*k,0.12f+0.22f*k,0}});
            }
        }
        auto distanceSquared = [](const Instance& item) {
            auto p = item.centerScale;
            return p.x*p.x + p.z*p.z;
        };
        std::sort(grid.begin(),grid.end(),[&](const Instance& a,const Instance& b) {
            return distanceSquared(a) < distanceSquared(b);
        });
    }

    Frame prepare(Instance *data, float w, float h, float t) {
        data[0] = {{0,0,0,1},{1,0.19,0.028,1}};
        if (photo) {
            // A short dolly in the source camera's local space. Limit travel
            // to the area covered by the projected textures, even on resize.
            float push = 0.5f-0.5f*cosf(t);
            float x = 0.032f*sinf(t) + std::clamp(yaw*0.11f,-0.025f,0.025f);
            float y = 0.006f*sinf(t-0.4f) + std::clamp(pitch*0.06f,-0.015f,0.015f);
            float z = 0.036f*push;
            float zoom = (1.048f+0.073f*push)*std::clamp(6.3f/distance,1.f,1.42f);
            float fy = zoom*std::max(1.f,w/h*941.f/1672.f);
            float fx = fy*h/w;
            float4x4 projection = {float4{fx,0,0,0},float4{0,fy,0,0},
                                   float4{-x*0.36f,-y*0.36f,-1,-1},
                                   float4{-x*fx,-y*fy,-z-0.08f,-z}};
            return {projection,{x,y,-z,t},{w,h,0,1}};
        }
        if (ride) {
            float phase = t/tau;
            auto seat = course.rider(phase);
            // A little head compliance over the crest and at the bottom of
            // a dip. Keep the train rigidly tied to the exact track pose.
            float3 ahead = course.rider(phase+0.005f).forward;
            float3 behind = course.rider(phase-0.005f).forward;
            float compression = tanhf(3.8f*dot(ahead-behind,seat.up));
            float3 head = {0,1.55f-0.042f*compression,0};
            float3 eye = seat.point+head.y*0.01f*seat.up;
            float3 look = normalize(course.at(phase+0.078f)-seat.point)-seat.up*0.063f;
            float lens=1.29f;
            if (liberty) {
                look=normalize(course.at(phase+0.019f)-seat.point)-seat.up*0.065f;
                float seconds=phase*24.f;
                float fade=std::clamp((seconds-1.8f)/1.33f,0.f,1.f);
                float approach=1.f-fade*fade*(3.f-2.f*fade);
                float second=std::max(0.f,1.f-fabsf(seconds-12.4f)/3.9f);
                float3 face=normalize(float3{0.002f,0.756f,0.008f}-eye);
                float watch=0.46f*approach+0.45f*second*second;
                look=normalize(look*(1.f-watch)+face*watch);
                lens=w<h ? 0.95f : 1.43f;
            } else if (w<h) {
                float seconds=phase*48.f;
                auto ease=[](float v) {
                    v=std::clamp(v,0.f,1.f);
                    return v*v*(3.f-2.f*v);
                };
                float attention=1.f-ease((seconds-3.31f)/3.1f);
                float3 side=normalize(cross(seat.up,-look));
                look=normalize(look-side*(0.276f*attention)+seat.up*0.063f);
                lens=1.015f+0.104f*ease((seconds-5.25f)/3.0f);
            }
            Frame frame = {lookFrom(eye,-normalize(look),seat.up,w/h,lens,0.0015f),
                           {eye.x,eye.y,eye.z,t},{w,h,liberty ? 3.f : 2.f,0}};
            frame.train = float4x4{
                float4{seat.right.x,seat.right.y,seat.right.z,0},
                float4{seat.up.x,seat.up.y,seat.up.z,0},
                float4{seat.forward.x,seat.forward.y,seat.forward.z,0},
                float4{seat.point.x,seat.point.y,seat.point.z,1}};
            return frame;
        }
        if (flying) {
            float3 back = {cosf(pitch)*sinf(yaw),sinf(pitch),cosf(pitch)*cosf(yaw)};
            return {lookFrom(pilot,back,float3{0,1,0},w/h,1.65f,0.002f),
                    {pilot.x,pilot.y,pilot.z,t},{w,h,sunset ? 2.f : 1.f,0}};
        }
        float angle = yaw + t;
        float elevation = pitch + (city ? 0.045f : 0.17f)*sinf(t);
        float3 eye = distance * float3{cosf(elevation)*sinf(angle),sinf(elevation),cosf(elevation)*cosf(angle)};
        if (sunset) {
            float3 pos=eye+float3{east,2.11f,south};
            return {lookFrom(pos,normalize(eye),float3{0,1,0},w/h,2.72f,0.08f),
                    {pos.x,pos.y,pos.z,t},{w,h,2,0}};
        }
        Frame frame = {camera(eye,w/h),{eye.x,eye.y,eye.z,t},{w,h,0,0}};
        if (city) {
            float3 origin = {east,1.78f,south};
            float4x4 shift = {float4{1,0,0,0},float4{0,1,0,0},float4{0,0,1,0},
                              float4{-origin.x,-origin.y,-origin.z,1}};
            frame.vp = frame.vp * shift;
            frame.eyeTime += float4{origin.x,origin.y,origin.z,0};
            frame.viewport.z = 1;
            return frame;
        }
        visible = 0;
        if (showGrid) {
            auto transposed = transpose(frame.vp);
#ifdef __APPLE__
            auto& rows = transposed.columns;
#else
            auto& rows = transposed;
#endif
            float4 planes[] = {rows[3]+rows[0],rows[3]-rows[0],rows[3]+rows[1],
                               rows[3]-rows[1],rows[2],rows[3]-rows[2]};
            for (auto& plane : planes) plane /= length(float3{plane.x,plane.y,plane.z});
            for (auto& item : grid) {
                float4 center = item.centerScale;
                center.y -= 0.76f;
                center.w = 1;
                bool outside = false;
                if (cull) {
                    for (auto plane : planes) {
                        if (dot(plane,center) < -1.0f) {
                            outside = true;
                            break;
                        }
                    }
                }
                if (!outside) data[++visible] = item;
            }
        }
        return frame;
    }
};
} // namespace scene
