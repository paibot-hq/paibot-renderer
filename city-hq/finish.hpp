// finish.hpp : noise filter (Open Image Denoise, loaded only when used) and the film look
#pragma once
#include <atomic>
#include <cmath>
#include <functional>
#include <thread>
#include <dlfcn.h>
#include "scene.hpp"
namespace cityhq {
inline void parallel(int n,const std::function<void(int)>& f){std::atomic<int> next(0);vector<std::thread> t;int c=std::max(1,int(std::thread::hardware_concurrency()));if(const char*e=getenv("CITY_HQ_THREADS"))c=std::max(1,atoi(e));
    for(int i=0;i<c;i++)t.emplace_back([&]{for(int q;(q=next++)<n;)f(q);});for(auto&x:t)x.join();}
struct Denoiser{
    explicit Denoiser(const string& path,int device){
        const char*usual[]={"libOpenImageDenoise.so.2","libOpenImageDenoise.so","libOpenImageDenoise.dylib","/opt/homebrew/lib/libOpenImageDenoise.dylib"};
        if(!path.empty())lib=dlopen(path.c_str(),RTLD_NOW);else for(auto p:usual)if((lib=dlopen(p,RTLD_NOW)))break;
        if(!lib)throw std::runtime_error("Open Image Denoise not found. Give its library with --oidn FILE");
        get(newDevice,"oidnNewDevice");get(commitDevice,"oidnCommitDevice");get(error,"oidnGetDeviceError");get(newBuffer,"oidnNewBuffer");get(write,"oidnWriteBuffer");get(readBack,"oidnReadBuffer");
        get(freeBuffer,"oidnReleaseBuffer");get(newFilter,"oidnNewFilter");get(image,"oidnSetFilterImage");get(flag,"oidnSetFilterBool");get(commit,"oidnCommitFilter");get(execute,"oidnExecuteFilter");get(freeFilter,"oidnReleaseFilter");
        dev=newDevice(device);if(!dev)throw std::runtime_error("No such denoiser device");commitDevice(dev);check();}
    // albedo and normal are cleaned first, then used as clean guides
    vector<V3> run(vector<V3>& colour,vector<V3>& albedo,vector<V3>& normal,int w,int h){
        const size_t b=colour.size()*12;void*c=buffer(colour,b),*a=buffer(albedo,b),*n=buffer(normal,b),*o=newBuffer(dev,b);check();
        pass({{"albedo",a},{"output",a}},w,h,false);pass({{"normal",n},{"output",n}},w,h,false);pass({{"color",c},{"albedo",a},{"normal",n},{"output",o}},w,h,true);
        vector<V3> r(colour.size());readBack(o,0,b,r.data());check();for(void*q:{c,a,n,o})freeBuffer(q);return r;}
private:
    void*lib=nullptr,*dev=nullptr;
    void*(*newDevice)(int);void(*commitDevice)(void*);int(*error)(void*,const char**);void*(*newBuffer)(void*,size_t);void(*write)(void*,size_t,size_t,const void*);void(*readBack)(void*,size_t,size_t,void*);void(*freeBuffer)(void*);
    void*(*newFilter)(void*,const char*);void(*image)(void*,const char*,void*,int,size_t,size_t,size_t,size_t,size_t);void(*flag)(void*,const char*,bool);void(*commit)(void*);void(*execute)(void*);void(*freeFilter)(void*);
    template<class T>void get(T&f,const char*name){f=(T)dlsym(lib,name);if(!f)throw std::runtime_error(string("Old Open Image Denoise, missing ")+name);}
    void check(){const char*m=nullptr;if(error(dev,&m))throw std::runtime_error(string("Open Image Denoise: ")+(m?m:"error"));}
    void*buffer(const vector<V3>&v,size_t b){void*q=newBuffer(dev,b);check();write(q,0,b,v.data());check();return q;}
    void pass(const vector<std::pair<const char*,void*>>&v,int w,int h,bool main){void*f=newFilter(dev,"RT");for(auto&q:v)image(f,q.first,q.second,3,w,h,0,0,0);if(main){flag(f,"hdr",true);flag(f,"cleanAux",true);}commit(f);check();execute(f);check();freeFilter(f);}
};
inline float grain(int a,int b,int c){uint32_t x=uint32_t(a)*73856093u^uint32_t(b)*19349663u^uint32_t(c)*83492791u;x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x*(1.f/4294967296.f);}
// glow, exposure, curve, falloff to the corners, a little grain
inline vector<uint8_t> film(const vector<V3>& O,int W,int H,float ex){
    auto big=[](V3 a){return std::max(a.x,std::max(a.y,a.z));};
    auto blur=[](vector<V3>& I,int w,int h,float s){int n=int(std::ceil(s*2.6f));vector<float>k(n+1);float t=0;for(int i=0;i<=n;i++){k[i]=expf(-i*i/(2*s*s));t+=i?2*k[i]:k[i];}vector<V3>q(size_t(w)*h);
        parallel(h,[&](int y){for(int x=0;x<w;x++){V3 a(0.f);for(int i=-n;i<=n;i++)a+=I[y*w+std::min(std::max(x+i,0),w-1)]*k[std::abs(i)];q[y*w+x]=a/t;}});
        parallel(h,[&](int y){for(int x=0;x<w;x++){V3 a(0.f);for(int i=-n;i<=n;i++)a+=q[std::min(std::max(y+i,0),h-1)*w+x]*k[std::abs(i)];I[y*w+x]=a/t;}});};
    vector<V3> glow(size_t(W)*H,V3(0.f));const int q=4,a=W/q,b=H/q;
    if(a>8&&b>8){vector<V3>s(size_t(a)*b);for(int y=0;y<b;y++)for(int x=0;x<a;x++){V3 k(0.f);for(int j=0;j<q;j++)for(int i=0;i<q;i++){V3 e=O[size_t(y*q+j)*W+x*q+i];float m=big(e);if(m>30)e=e*(30/m);k+=e;}s[size_t(y)*a+x]=k/float(q*q);}
        float u=H/1080.f/q;vector<V3>n=s,f=s;blur(n,a,b,std::max(.6f,5*u));blur(f,a,b,std::max(1.f,34*u));
        parallel(H,[&](int y){for(int x=0;x<W;x++){float X=clamp((x+.5f)/q-.5f,0.f,a-1.001f),Y=clamp((y+.5f)/q-.5f,0.f,b-1.001f);int i=int(X),j=int(Y);float s=X-i,t=Y-j;int i1=std::min(i+1,a-1),j1=std::min(j+1,b-1);
            auto at=[&](const vector<V3>&p){return mix(mix(p[j*a+i],p[j*a+i1],s),mix(p[j1*a+i],p[j1*a+i1],s),t);};glow[size_t(y)*W+x]=at(n)*.55f+at(f)*.45f;}});}
    vector<uint8_t> o(size_t(W)*H*3);
    parallel(H,[&](int y){for(int x=0;x<W;x++){V3 c=mix(O[size_t(y)*W+x],glow[size_t(y)*W+x],.080f)*V3(1.045f,1.f,.885f)*ex;float u=(x+.5f)/W-.5f,v=(y+.5f)/H-.5f;c=c*(1-.42f*(u*u+v*v));
        float r[3]={.59719f*c.x+.35458f*c.y+.04823f*c.z,.076f*c.x+.90834f*c.y+.01566f*c.z,.0284f*c.x+.13383f*c.y+.83777f*c.z};for(float&p:r)p=(p*(p+.0245786f)-.000090537f)/(p*(.983729f*p+.432951f)+.238081f);
        float z[3]={1.60475f*r[0]-.53108f*r[1]-.07367f*r[2],-.10208f*r[0]+1.10813f*r[1]-.00605f*r[2],-.00327f*r[0]-.07276f*r[1]+1.07602f*r[2]},g=(grain(x,y,7)+grain(x,y,8)-1)*.012f;
        for(int k=0;k<3;k++)o[(size_t(y)*W+x)*3+k]=uint8_t(clamp(powf(clamp(z[k],0.f,1.f),1/2.2f)+g,0.f,1.f)*255+.5f);}});
    return o;}
}
