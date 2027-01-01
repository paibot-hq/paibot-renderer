// run.hpp : options and the loop over pictures. Each chip gives one Chip.
#pragma once
#include <chrono>
#include <cerrno>
#include <memory>
#include "finish.hpp"
namespace cityhq {
struct Lost:std::runtime_error{using std::runtime_error::runtime_error;}; // the chip gave no answer: start again (code 3)
struct Chip{virtual ~Chip()=default;
    virtual string name()=0;                                   // also says what it can do
    virtual void scene(const City&)=0;
    virtual void copies(const City&)=0;                        // the cars have moved
    virtual void clear(size_t points)=0;
    virtual void draw(const Globals&,int w,int h)=0;            // g.job = x, y, first sample, samples
    virtual void read(vector<float>& sums)=0;};
inline V3 clampColour(V3 a){return minv(maxv(a,V3(0.f)),V3(1.f));}
inline double now(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline void save(const string& path,const string& head,const void*data,size_t bytes){string t=path+".part";FILE*f=fopen(t.c_str(),"wb");bool ok=f&&fwrite(head.data(),1,head.size(),f)==head.size()&&fwrite(data,1,bytes,f)==bytes;if(f&&fclose(f))ok=false;if(!ok||rename(t.c_str(),path.c_str()))throw std::runtime_error("Cannot write "+path);}
struct Options{string input,out,cameras,cars,exposure,oidn;int frames=1,start=0,samples=0,width=1920,height=1080,device=0,tile=0,rect[4]={0,0,0,0};float gain=.68f;bool raw=false,check=false;};
inline Options options(int c,char**v){
    Options o;auto need=[&](int&i)->string{if(i+1>=c)throw std::runtime_error(string("Missing value for ")+v[i]);return v[++i];};
    auto number=[&](int&i,int low,int high){string a=v[i],s=need(i);char*e=nullptr;errno=0;long n=strtol(s.c_str(),&e,10);if(s.empty()||*e||errno||n<low||n>high)throw std::runtime_error("Invalid value for "+a);return int(n);};
    for(int i=1;i<c;i++){string a=v[i];
        if(a=="--city-hq")o.input=need(i);else if(a=="--out")o.out=need(i);else if(a=="--cameras")o.cameras=need(i);else if(a=="--cars")o.cars=need(i);else if(a=="--exposure")o.exposure=need(i);else if(a=="--oidn")o.oidn=need(i);
        else if(a=="--frames")o.frames=number(i,1,1<<24);else if(a=="--start")o.start=number(i,0,1<<24);else if(a=="--samples")o.samples=number(i,2,4096);else if(a=="--width")o.width=number(i,16,16384);else if(a=="--height")o.height=number(i,16,16384);
        else if(a=="--oidn-device")o.device=number(i,0,5);else if(a=="--tile")o.tile=number(i,8,16384);else if(a=="--rect")for(int&q:o.rect)q=number(i,0,16384);
        else if(a=="--gain"){string s=need(i);char*e=nullptr;o.gain=strtof(s.c_str(),&e);if(*e||!(o.gain>0))throw std::runtime_error("Invalid value for --gain");}
        else if(a=="--raw")o.raw=true;else if(a=="--check")o.check=true;else throw std::runtime_error("Unknown option "+a);}
    if(o.check)return o;
    if(o.input.empty()||o.out.empty())throw std::runtime_error("Usage: --city-hq SCENE.dmp --cameras FILE [--cars FILE] [--exposure FILE] | --city-hq FILM.txt   --out DIR [--frames N] [--start K] [--samples S] [--width W --height H] [--tile ROWS] [--rect X Y W H] [--gain G] [--oidn FILE] [--oidn-device N] [--raw] [--check]");
    if(o.start>=o.frames)throw std::runtime_error("--start must be less than --frames");
    if(o.rect[2]&&(o.rect[0]+o.rect[2]>o.width||o.rect[1]+o.rect[3]>o.height||!o.rect[3]))throw std::runtime_error("--rect leaves the picture");
    if(o.rect[2]&&!o.raw)throw std::runtime_error("--rect needs --raw");return o;}
inline int run(int argc,char**argv,const std::function<std::unique_ptr<Chip>()>& open){
    try{
        Options o=options(argc,argv);auto chip=open();fprintf(stderr,"%s\n",chip->name().c_str());if(o.check)return 0;
        vector<Source> film;if(o.input.size()>4&&o.input.substr(o.input.size()-4)==".txt")film=filmList(o.input);else{Source s;s.scene=o.input;s.cameras=o.cameras;s.cars=o.cars;s.exposure=o.exposure;film.push_back(s);}
        if(mkdir(o.out.c_str(),0777)&&errno!=EEXIST)throw std::runtime_error("Cannot make "+o.out);
        std::unique_ptr<Denoiser> clean;if(!o.raw)clean.reset(new Denoiser(o.oidn,o.device?o.device:1));
        std::unique_ptr<City> city;string loaded;size_t at=film.size();Table light;
        const int W=o.width,H=o.height,X=o.rect[0],Y=o.rect[1],w=o.rect[2]?o.rect[2]:W,h=o.rect[2]?o.rect[3]:H,rows=o.tile?o.tile:64;const size_t P=size_t(W)*H;
        for(int F=o.start;F<o.frames;F++){
            char nm[32];snprintf(nm,sizeof nm,"/%05d.%s",F,o.raw?"pfm":"ppm");string path=o.out+nm;if(!access(path.c_str(),R_OK))continue;
            size_t k=0;while(k+1<film.size()&&film[k+1].first<=F)k++;const Source& s=film[k];
            if(k!=at){if(!city||s.scene!=loaded||s.cars!=film[at].cars){city.reset();city.reset(new City(s.scene));city->cars(s.cars);chip->scene(*city);loaded=s.scene;}city->cameras(s.cameras);light=Table();if(!s.exposure.empty())light.read(s.exposure);at=k;}
            const double t0=now();if(city->set(F,W,H))chip->copies(*city);const int S=o.samples?o.samples:s.samples?s.samples:16;if(S%2)throw std::runtime_error("Samples must be even");
            chip->clear(P);for(int a=0;a<S;a+=8)for(int y=Y;y<Y+h;y+=rows){Globals g=city->g;g.job.x=X;g.job.y=y;g.job.z=a;g.job.w=std::min(8,S-a);chip->draw(g,w,std::min(rows,Y+h-y));}
            vector<float> q;chip->read(q);const double t1=now();vector<V3> c(size_t(w)*h),al(c.size()),n(c.size());
            for(int y=0;y<h;y++)for(int x=0;x<w;x++){const float*f=&q[(size_t(y+Y)*W+x+X)*20];const size_t i=size_t(y)*w+x;const float m=1.f/S;auto v=[&](int j){return V3(f[j]+f[j+10],f[j+1]+f[j+11],f[j+2]+f[j+12])*m;};c[i]=v(0);al[i]=clampColour(v(3));n[i]=v(6);}
            if(o.raw){vector<V3> up(c.size());for(int y=0;y<h;y++)std::copy_n(&c[size_t(h-1-y)*w],w,&up[size_t(y)*w]);save(path,"PF\n"+std::to_string(w)+" "+std::to_string(h)+"\n-1.0\n",up.data(),up.size()*12);}
            else{c=clean->run(c,al,n,w,h);const float ex=o.gain*(light.v.empty()?1.f:light.v[std::min(size_t(F),light.v.size()-1)]);auto p=cityhq::film(c,w,h,ex);save(path,"P6\n"+std::to_string(w)+" "+std::to_string(h)+"\n255\n",p.data(),p.size());}
            fprintf(stderr,"city-hq: frame %d  %d samples  light %.2f s  finish %.2f s\n",F,S,t1-t0,now()-t1);}
        return 0;
    }catch(const Lost& e){fprintf(stderr,"city-hq: the chip gave no answer: %s\n",e.what());fflush(nullptr);_exit(3);
    }catch(const std::exception& e){fprintf(stderr,"city-hq: %s\n",e.what());return 1;}}
}
