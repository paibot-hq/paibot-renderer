// cpu.cpp : the same light calculation without a graphics chip, to check the others
#include "run.hpp"
using namespace cityhq;
struct Cpu:Chip{Tracer t{};const City*city=nullptr;vector<Nd> nodes;vector<float> sums;
    string name()override{return "processor";}
    void scene(const City&c)override{city=&c;auto p=[&](int k){return c.part[k].data;};
        nodes.assign((const Nd*)p(City::NODES),(const Nd*)(p(City::NODES)+c.part[City::NODES].bytes));t.nd=nodes.data();
        t.tw=(const V4*)p(City::TRIANGLES);t.vx=(const float*)p(City::POINTS);t.ix=(const uint*)p(City::CORNERS);t.mt=(const int*)p(City::MATERIALS);
        t.sty=(const Sty*)p(City::STYLES);t.road=(const float*)p(City::ROADS);t.sk=(const V4*)p(City::SKY);copies(c);}
    void copies(const City&c)override{std::copy(c.top.begin(),c.top.end(),nodes.begin()+c.topStart);t.ins=c.copies.data();t.ord=c.order.data();}
    void clear(size_t n)override{sums.assign(n*20,0.f);}
    void draw(const Globals&g,int w,int h)override{parallel(h,[&](int j){Tracer q=t;q.g=&g;for(int i=0;i<w;i++)q.pixel(g.job.x+i,g.job.y+j,g.job.z,g.job.w,sums.data());});}
    void read(vector<float>&o)override{o.swap(sums);}};
int main(int c,char**v){return run(c,v,[]{return std::unique_ptr<Chip>(new Cpu);});}
