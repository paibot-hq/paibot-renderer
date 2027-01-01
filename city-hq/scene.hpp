// scene.hpp : the city file, the camera and car for each picture, and the cars that drive
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "trace.h"
namespace cityhq {
using std::string; using std::vector;
struct Box{float lo[3]={1e30f,1e30f,1e30f},hi[3]={-1e30f,-1e30f,-1e30f};
    void add(const Box& b){for(int i=0;i<3;i++){lo[i]=std::min(lo[i],b.lo[i]);hi[i]=std::max(hi[i],b.hi[i]);}}
    float area()const{float a=hi[0]-lo[0],b=hi[1]-lo[1],c=hi[2]-lo[2];return a<0?0:a*b+b*c+c*a;}};

// Two boxes to a node, split where the least work is expected. Leaves are ~(first<<3 | count-1).
struct Tree{
    vector<Nd> nodes;vector<int> order;int root=0;
    void make(const vector<Box>& b){boxes=&b;int n=int(b.size());order.resize(n);mid.resize(n*3);nodes.clear();
        for(int i=0;i<n;i++){order[i]=i;for(int d=0;d<3;d++)mid[i*3+d]=(b[i].lo[d]+b[i].hi[d])*.5f;}
        root=build(0,n,0);}
private:
    const vector<Box>* boxes=nullptr;vector<float> mid;
    static int leaf(int a,int b){return ~((a<<3)|(b-a-1));}
    Box around(int a,int b)const{Box r;for(int i=a;i<b;i++)r.add((*boxes)[order[i]]);return r;}
    int build(int a,int b,int depth){
        const int m=b-a,N=16;if(m<=1)return leaf(a,b);
        float L[3]={1e30f,1e30f,1e30f},H[3]={-1e30f,-1e30f,-1e30f};
        for(int i=a;i<b;i++)for(int d=0;d<3;d++){float c=mid[order[i]*3+d];L[d]=std::min(L[d],c);H[d]=std::max(H[d],c);}
        auto slot=[&](int i,int d){float k=N/(H[d]-L[d])*.9999f;return std::min(N-1,std::max(0,int((mid[i*3+d]-L[d])*k)));};
        int axis=-1,cut=0;float best=1e30f,all=around(a,b).area();
        if(depth<44)for(int d=0;d<3;d++){
            if(H[d]-L[d]<1e-7f*std::max(1.f,std::fabs(H[d])))continue;
            Box bins[N];int count[N]={};for(int i=a;i<b;i++){int j=slot(order[i],d);count[j]++;bins[j].add((*boxes)[order[i]]);}
            float right[N]={};Box r;int c=0;for(int j=N-1;j>0;j--){r.add(bins[j]);c+=count[j];right[j]=c?r.area()*c:0;}
            r=Box();c=0;for(int j=0;j<N-1;j++){r.add(bins[j]);c+=count[j];if(!c||c==m)continue;float s=r.area()*c+right[j+1];if(s<best){best=s;axis=d;cut=j;}}}
        if(m<=4&&(axis<0||best>=all*(m-1.f)))return leaf(a,b);
        int half;
        if(axis>=0)half=int(std::partition(order.begin()+a,order.begin()+b,[&](int i){return slot(i,axis)<=cut;})-order.begin());
        else{int d=0;for(int i=1;i<3;i++)if(H[i]-L[i]>H[d]-L[d])d=i;half=(a+b)/2;
            std::nth_element(order.begin()+a,order.begin()+half,order.begin()+b,[&](int i,int j){return mid[i*3+d]<mid[j*3+d];});}
        const int q=int(nodes.size());nodes.emplace_back();Box p=around(a,half),s=around(half,b);Nd n{};
        n.a=V4(p.lo[0],p.hi[0],p.lo[1],p.hi[1]);n.b=V4(p.lo[2],p.hi[2],s.lo[0],s.hi[0]);n.c=V4(s.lo[1],s.hi[1],s.lo[2],s.hi[2]);
        n.k.x=build(a,half,depth+1);n.k.y=build(half,b,depth+1);n.k.z=n.k.w=0;nodes[q]=n;return q;}
};

// Just enough of the .npy format: little-endian numbers in rows.
struct Table{vector<float> v;size_t rows=0,cols=1;
    void read(const string& path){std::ifstream f(path,std::ios::binary);char m[10];if(!f.read(m,10)||memcmp(m,"\x93NUMPY",6))throw std::runtime_error("Not a .npy file: "+path);
        uint32_t n=uint8_t(m[8])|uint32_t(uint8_t(m[9]))<<8;if(m[6]>1){char e[2];f.read(e,2);n|=uint32_t(uint8_t(e[0]))<<16|uint32_t(uint8_t(e[1]))<<24;}
        string h(n,' ');f.read(&h[0],n);bool d=h.find("<f8")!=string::npos;if((!d&&h.find("<f4")==string::npos)||h.find("'fortran_order': True")!=string::npos)throw std::runtime_error("Unsupported .npy file: "+path);
        size_t p=h.find('(',h.find("shape"));char*e=nullptr;rows=strtoull(h.c_str()+p+1,&e,10);while(*e==','||*e==' ')e++;if(*e!=')')cols=strtoull(e,nullptr,10);
        v.resize(rows*cols);if(d){vector<double> q(v.size());f.read((char*)q.data(),q.size()*8);for(size_t i=0;i<q.size();i++)v[i]=float(q[i]);}else f.read((char*)v.data(),v.size()*4);
        if(!f)throw std::runtime_error("Short .npy file: "+path);}};

// One line of a film list, or the options of a single scene.
struct Source{int first=0,samples=0;string scene,cameras,cars,exposure;};
inline vector<Source> filmList(const string& path){
    std::ifstream f(path);if(!f)throw std::runtime_error("Cannot open "+path);
    string dir=path.find('/')==string::npos?"":path.substr(0,path.rfind('/')+1),line;vector<Source> r;
    auto in=[&](string s){return s=="-"?string():s[0]=='/'?s:dir+s;};
    while(std::getline(f,line)){if(line.empty()||line[0]=='#')continue;std::istringstream s(line);Source q;
        if(!(s>>q.first>>q.samples>>q.scene>>q.cameras>>q.cars>>q.exposure))throw std::runtime_error("Bad line in film list: "+line);
        if(!r.empty()&&q.first<=r.back().first)throw std::runtime_error("Film list is not in order: "+line);
        q.scene=in(q.scene);q.cameras=in(q.cameras);q.cars=in(q.cars);q.exposure=in(q.exposure);r.push_back(q);}
    if(r.empty())throw std::runtime_error("Empty film list");return r;}

struct City{
    enum{NODES,TRIANGLES,POINTS,CORNERS,MATERIALS,COPIES,ORDER,STYLES,ROADS,SKY,PARTS};
    struct Part{const char* data;size_t bytes;} part[PARTS];
    Globals g{};vector<Nd> top;vector<In> copies;vector<int> order;int topStart=0,topRoom=0;
    City(const string& path){
        int f=open(path.c_str(),O_RDONLY);struct stat s;if(f<0||fstat(f,&s))throw std::runtime_error("Cannot open "+path);
        size=size_t(s.st_size);map=mmap(nullptr,size,PROT_READ,MAP_PRIVATE,f,0);close(f);if(map==MAP_FAILED)throw std::runtime_error("Cannot read "+path);
        const size_t head=448;if(size<head)throw std::runtime_error("Short scene file");
        const int*h=(const int*)map,*bl=h+16;const float*gl=(const float*)(h+80);
        const size_t n[PARTS]={size_t(h[0])*64,size_t(h[1])*48,size_t(h[2])*52,size_t(h[3])*4,size_t(h[4])*4,size_t(h[5])*128,size_t(h[5])*4,size_t(h[6])*64,size_t(h[7]+h[8])*4,size_t(2048)*1024*16};
        size_t at=head;for(int i=0;i<PARTS;i++){part[i]={(const char*)map+at,n[i]};at+=n[i];}if(at>size)throw std::runtime_error("Short scene file");
        memcpy(&g.sun,gl,80);g.be=V4(gl[20],gl[21],0,0);memcpy(g.bl,bl,256);g.n.x=h[6];g.n.y=h[7];g.n.z=h[8];g.n.w=h[9]?1:0;
        topStart=bl[60];topRoom=h[0]-topStart;
        copies.resize(h[5]);memcpy((void*)copies.data(),part[COPIES].data,n[COPIES]);start=copies;order.assign((const int*)part[ORDER].data,(const int*)part[ORDER].data+h[5]);
        top.assign((const Nd*)part[NODES].data+topStart,(const Nd*)part[NODES].data+h[0]);points=h[2];}
    ~City(){munmap(map,size);}
    City(const City&)=delete;
    void cameras(const string& path){std::ifstream f(path,std::ios::binary);int n=0;if(!f.read((char*)&n,4)||n<=0)throw std::runtime_error("Cannot read cameras: "+path);
        frames=n;shots.resize(size_t(n)*56);if(!f.read((char*)shots.data(),shots.size()*4))throw std::runtime_error("Short camera file: "+path);}
    void cars(const string& path){if(path.empty())return;moving.read(path);if(moving.cols<4)throw std::runtime_error("Cars need four columns");
        const int*bl=g.bl;const float*p=(const float*)part[POINTS].data;Box kind[9];
        for(int k=0;k<9;k++){size_t a=bl[(k+1)*6+2],b=k<8?size_t(bl[(k+2)*6+2]):size_t(points);for(size_t i=a;i<b;i++)for(int d=0;d<3;d++){kind[k].lo[d]=std::min(kind[k].lo[d],p[i*13+d]);kind[k].hi[d]=std::max(kind[k].hi[d],p[i*13+d]);}}
        boxes.resize(copies.size());
        for(size_t i=0;i<copies.size();i++){const In& q=copies[i];int k=asint(q.x.w);if(k<0||k>8)throw std::runtime_error("Bad copy in scene");const Box& b=kind[k];
            for(int e=0;e<8;e++){V3 c=xyz(q.o)+xyz(q.x)*(e&1?b.hi[0]:b.lo[0])+xyz(q.y)*(e&2?b.hi[1]:b.lo[1])+xyz(q.z)*(e&4?b.hi[2]:b.lo[2]);Box w;w.lo[0]=w.hi[0]=c.x;w.lo[1]=w.hi[1]=c.y;w.lo[2]=w.hi[2]=c.z;boxes[i].add(w);}}}
    int frames=0;
    // True when the copies moved, so that they have to be sent again.
    bool set(int frame,int w,int h){
        if(frame<0||frame>=frames)throw std::runtime_error("No camera for this frame");
        for(int k=0;k<2;k++){const float*a=&shots[(size_t(frame)*2+k)*28];for(int j=0;j<4;j++){g.cam[k*4+j]=V4(a[j*3],a[j*3+1],a[j*3+2],0);g.car[k*4+j]=V4(a[16+j*3],a[17+j*3],a[18+j*3],0);}}
        g.sz.x=w;g.sz.y=h;g.sz.z=frame;g.sz.w=0;if(!moving.rows)return false;
        for(size_t i=0;i<moving.rows;i++){const float*m=&moving.v[i*moving.cols];int j=int(m[0]);if(j<0||j>=int(copies.size()))throw std::runtime_error("Bad car number");
            double span=double(m[3])-m[2],y=std::fmod(double(start[j].o.y)-m[2]+double(m[1])*frame/30.,span);if(y<0)y+=span;
            float d=float(m[2]+y-copies[j].o.y);copies[j].o.y+=d;boxes[j].lo[1]+=d;boxes[j].hi[1]+=d;}
        Tree t;t.make(boxes);if(int(t.nodes.size())>topRoom)throw std::runtime_error("No room for the tree of copies");
        top=t.nodes;order=t.order;g.bl[61]=t.root;return true;}
private:
    void*map=nullptr;size_t size=0;int points=0;vector<float> shots;Table moving;vector<Box> boxes;vector<In> start;
};
}
