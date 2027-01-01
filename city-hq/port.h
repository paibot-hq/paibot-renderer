// port.h : the few words that differ between Metal, CUDA and plain C++, so that trace.h is written only once
#pragma once
#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
#define DF
#define GP(T) device const T*
#define CP(T) constant T*
typedef float2 V2; typedef float3 V3; typedef float4 V4; typedef int4 I4;
inline float rintv(float a){return rint(a);}
template<class T>inline T minv(T a,T b){return min(a,b);}
template<class T>inline T maxv(T a,T b){return max(a,b);}
template<class T>inline T absv(T a){return abs(a);}
inline V3 expv(V3 a){return exp(a);}
inline int asint(float a){return as_type<int>(a);}
inline V3 xyz(V4 a){return a.xyz;}
#else
#include <math.h>
#include <stdint.h>
#include <string.h>
#ifdef __CUDACC__
#define DF __host__ __device__ inline
#else
#define DF inline
#endif
#define GP(T) const T*
#define CP(T) const T*
typedef unsigned int uint;
struct V2{float x,y;V2()=default;DF V2(float a,float b):x(a),y(b){}};
struct V3{float x,y,z;V3()=default;DF V3(float a,float b,float c):x(a),y(b),z(c){}DF explicit V3(float a):x(a),y(a),z(a){}};
struct V4{float x,y,z,w;V4()=default;DF V4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}DF explicit V4(float a):x(a),y(a),z(a),w(a){}DF V4(V3 a,float b):x(a.x),y(a.y),z(a.z),w(b){}};
struct I4{int x,y,z,w;};
DF V3 operator-(V3 a){return V3(-a.x,-a.y,-a.z);}
#define CITY_OP(o) \
DF V3 operator o(V3 a,V3 b){return V3(a.x o b.x,a.y o b.y,a.z o b.z);} \
DF V3 operator o(V3 a,float b){return V3(a.x o b,a.y o b,a.z o b);} \
DF V3 operator o(float a,V3 b){return V3(a o b.x,a o b.y,a o b.z);} \
DF V3&operator o##=(V3&a,V3 b){a=a o b;return a;} \
DF V3&operator o##=(V3&a,float b){a=a o b;return a;}
CITY_OP(+) CITY_OP(-) CITY_OP(*) CITY_OP(/)
#undef CITY_OP
DF float rintv(float a){return rintf(a);}
DF float minv(float a,float b){return a<b?a:b;}
DF float maxv(float a,float b){return a>b?a:b;}
DF int minv(int a,int b){return a<b?a:b;}
DF int maxv(int a,int b){return a>b?a:b;}
DF V3 minv(V3 a,V3 b){return V3(minv(a.x,b.x),minv(a.y,b.y),minv(a.z,b.z));}
DF V3 maxv(V3 a,V3 b){return V3(maxv(a.x,b.x),maxv(a.y,b.y),maxv(a.z,b.z));}
DF float absv(float a){return fabsf(a);}
DF float clamp(float x,float a,float b){return minv(maxv(x,a),b);}
DF int clamp(int x,int a,int b){return minv(maxv(x,a),b);}
DF float mix(float a,float b,float t){return a*(1.f-t)+b*t;}
DF V3 mix(V3 a,V3 b,float t){return a*(1.f-t)+b*t;}
DF float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
DF V3 cross(V3 a,V3 b){return V3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
DF float length(V3 a){return sqrtf(dot(a,a));}
DF float length(V2 a){return sqrtf(a.x*a.x+a.y*a.y);}
DF V3 expv(V3 a){return V3(expf(a.x),expf(a.y),expf(a.z));}
DF V3 xyz(V4 a){return V3(a.x,a.y,a.z);}
DF int asint(float a){
#ifdef __CUDA_ARCH__
 return __float_as_int(a);
#else
 int i;memcpy(&i,&a,4);return i;
#endif
}
#endif
template<class T>DF T pick(T no,T yes,bool c){return c?yes:no;}
DF V3 floorv(V3 a){return V3(floor(a.x),floor(a.y),floor(a.z));}
DF float fmodv(float a,float b){return a-b*trunc(a/b);}
