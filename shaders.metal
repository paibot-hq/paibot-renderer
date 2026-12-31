#include <metal_stdlib>
using namespace metal;
using vec2 = float2;
using vec3 = float3;
using vec4 = float4;
#define MATERIAL_TEXTURE texture2d<float> appearance
#define MATERIAL(uv) appearance.sample(materialSampler,uv).rgb
constexpr sampler materialSampler(coord::normalized,address::clamp_to_edge,filter::linear,mip_filter::linear,max_anisotropy(4));
#define BAY_SAMPLE(uv,dx,dy) appearance.sample(materialSampler,uv,gradient2d(dx,dy)).rgb
#define ATAN2 atan2
#define SKY_TEXTURE texture2d<float> skyTexture
#define READ_SKY(uv) skyTexture.sample(skySampler,uv).rgb
constexpr sampler skySampler(coord::normalized, s_address::repeat, t_address::clamp_to_edge, filter::linear);
#define SHADOW_MAP texture2d<float> shadowMap
#define READ_HEIGHT(uv) shadowMap.sample(shadowSampler,uv).r
constexpr sampler shadowSampler(coord::normalized, address::clamp_to_edge, filter::nearest);
#define ROOF_MAP texture2d<float> roofs
#define ROOF(uv) roofs.sample(roofSampler,uv).r
constexpr sampler roofSampler(coord::normalized, address::clamp_to_edge, filter::linear);
#include "city.shader"

struct Vertex { float3 position, normal; };
struct Instance { float4 centerScale, color; };
struct Frame { float4x4 vp; float4 eyeTime; float4 viewport; float4x4 train; };
struct Varying {
    float4 clip [[position]];
    float3 world [[centroid_perspective]];
    float3 normal;
    float surfaceKey [[flat]];
    half3 color [[flat]];
};

vertex Varying transform(uint v [[vertex_id]], uint i [[instance_id]],
                         device const Vertex *vertices [[buffer(0)]],
                         device const Instance *objects [[buffer(1)]],
                         constant Frame &f [[buffer(2)]]) {
    Instance obj = objects[i];
    float3 p = vertices[v].position;
    float3 n = vertices[v].normal;
    if (f.viewport.w > 0)
        return {f.vp * float4(p,1),n,float3(0),0,half3(0)};
    if (f.viewport.z > 0) {
        if (n.y < -13.5f) {
            p = (f.train * float4(p*0.01f,1)).xyz;
            float tag = 2.5f+2.f*floor((-n.y-1.5f)*0.5f);
            n.y += tag;
            n = (f.train * float4(n,0)).xyz;
            n.y -= tag;
        }
        if (n.y>=10000.f) {
            float key=n.y;
            n.y=0;
            return {f.vp*float4(p,1),p,n,key,half3(0)};
        }
        // Choose material once per face. Interpolation near integer height
        // boundaries otherwise swaps roofs and windows on successive frames.
        float plane = n.y>0.5f ? p.y : dot(p.xz,n.xz);
        return {f.vp * float4(p,1),p,n,floor(plane*100.f+0.5f),half3(0)};
    }
    if (obj.color.w > 0) {
        float a = 2 * f.eyeTime.w;
        float c = cos(a), s = sin(a);
        float2x2 rotation(float2(c,s), float2(-s,c));
        p.xz = rotation * p.xz;
        n.xz = rotation * n.xz;
    } else {
        float r = length(obj.centerScale.xz);
        p.y *= 4.0;
        p.y += 0.34 * sin(1.4 * r - 3 * f.eyeTime.w);
    }
    float3 world = p * obj.centerScale.w + obj.centerScale.xyz;
    return {f.vp * float4(world,1), world, n, 0, half3(obj.color.rgb)};
}

half3 sky(half3 d) {
    half glow = exp2(-7.h * abs(d.y));
    return mix(half3(0.002,0.005,0.02), half3(0.06,0.20,0.32), glow);
}

#if TRACE_CITY
using namespace metal::raytracing;

float sunlight(float3 origin, primitive_acceleration_structure city, float bias=0.001f) {
    intersector<triangle_data> test;
    test.accept_any_intersection(true);
    ray light(origin,normalize(float3(-2.4,1,2)),bias,32.f);
    auto hit = test.intersect(light,city);
    return hit.type == intersection_type::none ? 1.f : 0.f;
}

// The solar disc subtends about 0.53 degrees. Sample directions in a
// fixed basis so the pattern does not rotate with the camera or the pier.
// A nearby sill keeps a tight edge, while the gaps in distant trackwork
// transmit part of the disc even if its centre is blocked.
float facadeSun(float3 origin,primitive_acceleration_structure city,uint2 disc) {
    float3 sun=normalize(float3(-2.4f,1,2));
    float3 right=normalize(float3(sun.z,0,-sun.x));
    float3 vertical=cross(sun,right);
    intersector<triangle_data> test;
    test.accept_any_intersection(true);
    // The four shutter samples visit disjoint subsets of the same disc.
    // Each subset covers every radius band. Static frames use the full set.
    constexpr uint count=32;
    float open=0;
    for (uint i=disc.x;i<count;i+=disc.y) {
        float radius=0.00465f*sqrt((float(i)+0.5f)/float(count));
        float angle=2.39996323f*float((i*7u)%count);
        float3 direction=sun+radius*(cos(angle)*right+sin(angle)*vertical);
        auto hit=test.intersect(ray(origin,direction,0.00005f,32.f),city);
        if (hit.type==intersection_type::none) open+=1;
    }
    return open*float(disc.y)/float(count);
}

#if DIFFUSE_GI
// One cache in world coordinates for the whole animation. Directions never
// depend on screen pixels, frame index or shutter sample.
struct Chart { float4 origin, across, rise, normal; };

float3 cosineDirection(float3 n, float u, float v) {
    float3 x = normalize(cross(n,abs(n.y)<0.9f ? float3(0,1,0) : float3(0,0,1)));
    return n*sqrt(1.f-u)+sqrt(u)*(x*cos(v)+cross(n,x)*sin(v));
}

// Average diffuse reflectance, including the area occupied by window panes.
// Reflections in the glass still use the independent specular traversal.
float3 bounceAlbedo(float tag) {
    if (abs(tag-12.f)<0.5f) return float3(0.304,0.273,0.237);
    if (tag>=10000.f) {
        float slot=floor((tag-10000.f)/5000.f);
        float family=slot-4.f*floor(slot*0.25f);
        float tone=cellHash(float2(slot,1));
        if (family==0) return tone<0.19f ? float3(0.28,0.245,0.208) :
            mix(float3(0.10,0.051,0.039),float3(0.26,0.124,0.079),tone);
        if (family==1) return mix(float3(0.146,0.138,0.122),float3(0.338,0.301,0.259),tone);
        return mix(float3(0.048,0.064,0.078),float3(0.119,0.159,0.185),tone);
    }
    if (tag>1.5f || tag< -1.5f) return float3(0.04f,0.045f,0.051f);
    return tag>0.5f ? float3(0.214,0.193,0.171) : float3(0.114,0.099,0.087);
}

kernel void bounceLight(primitive_acceleration_structure city [[buffer(0)]],
                        device const Vertex *vertices [[buffer(1)]],
                        device const uint *indices [[buffer(2)]],
                        device const Chart *charts [[buffer(3)]],
                        device half4 *cache [[buffer(4)]],
                        uint group [[threadgroup_position_in_grid]],
                        uint lane [[thread_index_in_threadgroup]]) {
    Chart c = charts[group+1];
    uint w = uint(c.across.w), h = uint(c.rise.w);
    intersector<triangle_data> test;
    float3 sun = normalize(float3(-2.4,1,2));
    constexpr int rays = 48;
    for (uint i=lane;i<w*h;i+=64) {
        float2 ij=float2(i%w,i/w);
        float2 uv=clamp(ij,0.045f,float2(w,h)-1.045f);
        float3 at=c.origin.xyz+uv.x*c.across.xyz+uv.y*c.rise.xyz;
        float3 energy=0;
        float access=0;
        for (int j=0;j<rays;++j) {
            float3 n=c.normal.xyz;
            float3 pos=at+n*0.0004f;
            float3 dir=cosineDirection(n,(float(j)+0.5f)/rays,2.39996323f*j);
            float3 throughput=1;
            for (int bounce=0;bounce<2;++bounce) {
                auto hit=test.intersect(ray(pos,dir,0.0002f,12.f),city);
                if (hit.type==intersection_type::none) {
                    float3 sky=mix(float3(0.034,0.041,0.061),float3(0.31,0.39,0.485),saturate(0.35f+dir.y));
                    float west=pow(saturate(dot(dir,sun)),8.f);
                    energy+=throughput*(sky+float3(0.79,0.29,0.056)*west);
                    if (bounce==0) access+=1;
                    break;
                }
                pos+=dir*hit.distance;
                float3 tag=vertices[indices[3*hit.primitive_id]].normal;
                n=empireFace(tag.y) || abs(tag.y)<0.01f || tag.y>=10000.f || (tag.y<0 && tag.y>=-1.5f) ?
                    float3(tag.x,0,tag.z) : float3(0,1,0);
                if (dot(n,dir)>0) n=-n;
                pos+=n*0.0004f;
                if (tag.y>=10000.f && pos.y<0.035f) {
                    // Light leaving the shop windows can reach the opposite wall.
                    float lit=cellHash(floor(float2(dot(pos.xz,float2(-n.z,n.x))*10,tag.y)));
                    energy+=throughput*float3(0.42,0.22,0.094)*lit;
                }
                throughput*=bounceAlbedo(tag.y);
                float key=saturate(dot(n,sun));
                if (key>0) {
                    float lit=sunlight(pos,city);
                    energy+=throughput*float3(1.77,0.97,0.47)*(key*lit);
                }
                if (!bounce) {
                    access+=smoothstep(0.f,0.085f,hit.distance)*0.32f;
                    float u=fract((float(j)+0.5f)*0.754877666f);
                    dir=cosineDirection(n,u,float(j)*4.755128f);
                }
            }
        }
        cache[uint(c.origin.w)+i] = half4(float4(energy,access)/float(rays));
    }
}

float4 cachedLight(float3 p,Chart c,device const half4 *cache) {
    float3 d=p-c.origin.xyz, x=c.across.xyz, y=c.rise.xyz;
    float2 uv=float2(dot(d,x)/dot(x,x),dot(d,y)/dot(y,y));
    float2 size=float2(c.across.w,c.rise.w);
    uv=clamp(uv,0.f,size-1.f);
    uint2 base=uint2(min(floor(uv),size-2.f));
    uint pitch=uint(size.x), k=uint(c.origin.w)+base.y*pitch+base.x;
    float2 f=uv-float2(base);
    return mix(mix(float4(cache[k]),float4(cache[k+1]),f.x),
               mix(float4(cache[k+pitch]),float4(cache[k+pitch+1]),f.x),f.y);
}
#endif

// One specular bounce. Sample the actual facade, roof or sky visible in the glass.
float3 glassReflection(float3 origin, float3 direction, primitive_acceleration_structure city,
                       device const Vertex *vertices, device const uint *indices, SKY_TEXTURE) {
    intersector<triangle_data> test;
    ray reflected(origin,direction,0.001f,18.f);
    auto hit = test.intersect(reflected,city);
    float3 environment = skyRadiance(direction,skyTexture);
    if (hit.type == intersection_type::none) return environment;
    float3 p = origin + direction*hit.distance;
    float3 n = vertices[indices[3*hit.primitive_id]].normal;
    if ((n.y<=-0.5f && n.y>=-1.5f) || n.y>=10000.f) n.y = 0;
    if (n.y < -1.5f) n = rideAxis(n);
    else if (empireFace(n.y)) n.y=0;
    else if (n.y>1.5f) n = float3(0,1,0);
    float light = saturate(dot(n,normalize(float3(-2.4,1,2))));
    if (light>0) light *= sunlight(p+n*0.001f,city);
    float3 indirect = float3(0.018,0.024,0.036) + float3(0.36,0.21,0.117)*light;
    if (n.y<0.5) {
        float2 office = floor(float2(dot(p.xz,float2(-n.z,n.x))*13,p.y*28));
        indirect += float3(0.13,0.084,0.052)*smoothstep(0.84f,0.995f,cellHash(office));
    }
    return mix(indirect,environment,0.22f*smoothstep(2.f,14.f,hit.distance));
}
#endif

fragment half4 shade(Varying in [[stage_in]], constant Frame &f [[buffer(2)]],
#if TRACE_CITY
                     constant uint2 &disc [[buffer(9)]],
                     primitive_acceleration_structure city [[buffer(3)]],
                     device const Vertex *vertices [[buffer(4)]],
                     device const uint *indices [[buffer(5)]],
#endif
#if DIFFUSE_GI
                     uint triangle [[primitive_id]],
                     device const uint *gridID [[buffer(6)]],
                     device const Chart *charts [[buffer(7)]],
                     device const half4 *radiance [[buffer(8)]],
#endif
                     texture2d<float> roofs [[texture(3)]],
                     texture2d<float> appearance [[texture(2)]],
                     texture2d<float> environment [[texture(1)]],
                     texture2d<float> shadows [[texture(0)]]) {
    if (f.viewport.w > 0)
        return half4(half3(appearance.sample(skySampler,in.world.xy).rgb),1);
    if (f.viewport.z > 0) {
        float3 p = in.world, n = float3(in.normal);
        if (n.y>30 && n.y<80) {
            float tag=4.f*round(n.y*0.25f);
            float3 normal=normalize(float3(n.x,(n.y-tag)/0.84f,n.z));
            float3 eye=f.eyeTime.xyz-p;
#if TRACE_CITY
            float light=sunlight(p+normal*0.0002f,city,0.0001f);
#else
            float light=exposureAt(p,shadows);
#endif
            return half4(half3(islandLight(p,normal,tag,normalize(eye),light,length(eye))),1);
        }
        if (n.y < -1.5) {
            float3 normal = rideAxis(n);
            float3 reflection = reflect(normalize(p-f.eyeTime.xyz),normal);
            float3 incident = skyRadiance(reflection,environment);
            float3 local = float3(0);
            if (n.y < -13.5f) {
                auto basis = float3x3(f.train[0].xyz,f.train[1].xyz,f.train[2].xyz);
                local = (p-f.train[3].xyz)*basis*100.f;
            }
#if TRACE_CITY
            float3 origin = p+0.00015f*normal;
            float open = dot(normal,float3(-2.4,1,2))>0 ? sunlight(origin,city) : 0;
            if (n.y < -13.5f || (n.y > -3.5f && distance(p,f.eyeTime.xyz)<0.35f))
                incident = glassReflection(origin,reflection,city,vertices,indices,environment);
#else
            float open = exposureAt(p,shadows);
#endif
            float3 rideColor=rideLight(p,n,local,f.eyeTime.xyz,incident,open);
#if TRACE_CITY
            // Tight contact shading at the rail seats and welded joints.
            // The train moves independently of the static acceleration structure.
            if (n.y>-13.5f && distance(p,f.eyeTime.xyz)<0.27f) {
                intersector<triangle_data> contact;
                float3 tangent=normalize(cross(normal,abs(normal.y)>0.95f ?
                                               float3(1,0,0) : float3(0,1,0)));
                float3 bitangent=cross(normal,tangent);
                float shade=0;
                for (int j=0;j<4;++j) {
                    float3 lateral=(j<2 ? tangent : bitangent)*(j%2 ? 1.f : -1.f);
                    float3 rayDir=normalize(normal*0.51f+lateral);
                    auto obstacle=contact.intersect(ray(origin,rayDir,0.00007f,0.006f),city);
                    if (obstacle.type!=intersection_type::none)
                        shade+=1.f-smoothstep(0.f,0.006f,obstacle.distance);
                }
                rideColor*=1.f-0.154f*shade;
            }
#endif
            return half4(half3(rideColor),1);
        }
        float3 face = n.y>0.5 ? float3(0,1,0) : normalize(float3(n.x,0,n.z));
        if (empireFace(n.y)) face=normalize(float3(n.x,0,n.z));
#if GOLDEN
        if (abs(n.y-3.0)<0.25) face = waterNormal(p);
        if (in.surfaceKey>=10000.0) face = paneNormal(p,face,in.surfaceKey);
#endif
        float3 direction = reflect(normalize(p-f.eyeTime.xyz),face);
        float ambient = skyAccess(p,face,roofs);
#if TRACE_CITY
        // Keep the origin inside narrow window reveals. The usual 10 cm
        // bias would step over a metal frame or through its return.
        bool tower = empireFace(n.y);
        float3 start = p+face*(tower ? 0.00014f : 0.001f);
        float direct = 0;
        if (dot(face,float3(-2.4,1,2))>0)
            direct = tower ? facadeSun(start,city,disc) : sunlight(start,city);
        float3 reflected = (n.y==0 || empireGlass(n.y) || abs(n.y-3.0)<0.25) ? glassReflection(start,direction,city,vertices,indices,environment) : float3(0);
#else
        float direct = exposureAt(p,shadows);
        float3 reflected = skyRadiance(direction,environment)*(abs(n.y-3.0)<0.25 ? 1.0 : 0.32);
#endif
        float4 bounce=float4(0,0,0,-1);
#if DIFFUSE_GI
        if (in.surfaceKey>=10000.f || abs(n.y-12.f)<0.5f || (n.y>0.5f && n.y<1.1f && p.y>0)) {
            uint patchIndex=gridID[triangle];
            if (patchIndex) {
                bounce=cachedLight(p,charts[patchIndex],radiance);
                // Trace short local contact rays at roof pixels. Interpolated
                // lighting alone cannot resolve the feet of small air handlers.
                if (n.y>0.5f && n.y<1.1f && distance(p,f.eyeTime.xyz)<6.f) {
                    intersector<triangle_data> nearTest;
                    float occlusion=0;
                    for (int k=0;k<6;++k) {
                        float a=float(k)*1.04719755f;
                        float3 r=normalize(float3(cos(a),0.41f,sin(a)));
                        auto obstacle=nearTest.intersect(ray(p+float3(0,0.00024,0),r,0.0001f,0.049f),city);
                        if (obstacle.type!=intersection_type::none)
                            occlusion+=1.f-smoothstep(0.f,0.049f,obstacle.distance);
                    }
                    bounce.rgb*=1.f-0.139f*occlusion;
                }
            }
        }
#endif
#if TRACE_CITY
        // Fixed directions avoid frame-to-frame noise at the stepped piers.
        // Fade local occlusion over the approach instead of switching all
        // the window reveals on together at the old 500 m boundary.
        float nearWall = 1.f-smoothstep(4.f,6.f,distance(p,f.eyeTime.xyz));
        if (tower && nearWall>0) {
            intersector<triangle_data> test;
            float3 side=float3(-face.z,0,face.x);
            float shade=0;
            for (int j=0;j<6;++j) {
                float a=float(j)*1.04719755f;
                float3 dir=normalize(face*0.58f+side*cos(a)+float3(0,sin(a),0));
                auto h=test.intersect(ray(start,dir,0.00005f,0.023f),city);
                if (h.type!=intersection_type::none)
                    shade+=1.f-smoothstep(0.f,0.023f,h.distance);
            }
            float contact=1.f-0.112f*shade*nearWall;
            ambient*=contact;
            if (bounce.w>=0) bounce.rgb*=contact;
        }
#endif
        float3 air = p.y<=0.0f && length(p.xz)>49.f ? distantView(f.eyeTime.xyz,normalize(p-f.eyeTime.xyz),environment) : float3(0);
        return half4(half3(cityLight(p,n,in.surfaceKey,f.eyeTime.xyz,air,direct,reflected,ambient,bounce,appearance)),1);
    }
    float3 delta = f.eyeTime.xyz - in.world;
    half3 v = half3(normalize(delta));
    half3 n = half3(normalize(in.normal));
    half3 r = reflect(-v,n);
    half rim = powr(saturate(1.h-dot(n,v)), 3.h);
    half key = saturate(dot(n, half3(-0.48,0.8,0.36)));
    half3 lit = in.color * (0.12h + 0.22h*n.y + key*0.74h);
    half strip = smoothstep(0.91h,0.96h, dot(r,half3(-0.5,0.7,0.51)));
    half band = 1.h-smoothstep(0.035h,0.10h,abs(r.y-0.28h));
    lit += sky(r) * (0.4h + rim) + half3(1,0.86,0.68)*strip;
    lit += half3(0.58,0.87,1) * (band * 0.52h + rim * 0.55h);
    if (in.world.y < -1.4f) {
        float r2 = dot(in.world.xz,in.world.xz);
        lit *= 0.56h - 0.46h * half(exp2(-0.32f*r2));
        lit += half3(0.58,0.068,0.004) * half(exp2(-0.6f*r2));
    }
    half fog = half(smoothstep(7.f,22.f,length(delta)));
    half3 horizon = sky(half3(0,0.5-in.clip.y/f.viewport.y,0));
    return half4(mix(lit, horizon, fog), 1);
}

vertex float4 backdrop(uint i [[vertex_id]]) {
    return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 1, 1);
}

fragment half4 gradient(float4 p [[position]], constant Frame &f [[buffer(2)]],
                        texture2d<float> environment [[texture(1)]]) {
    if (f.viewport.z > 0) {
        float2 ndc = 2*p.xy/f.viewport.xy-1;
        auto rows = transpose(f.vp);
        float3 rayDir = normalize(rows[3].xyz + normalize(rows[0].xyz)*ndc.x/length(rows[0].xyz)
                                              - normalize(rows[1].xyz)*ndc.y/length(rows[1].xyz));
        if (f.viewport.z>2.5)
            return half4(half3(harborView(f.eyeTime.xyz,rayDir,f.eyeTime.w,environment)),1);
        return half4(half3(distantView(f.eyeTime.xyz,rayDir,environment)),1);
    }
    return half4(sky(half3(0,0.5-p.y/f.viewport.y,0)),1);
}
