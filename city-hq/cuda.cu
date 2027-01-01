// cuda.cu : the light calculation on an NVIDIA card
#include <cuda_runtime.h>
#include "run.hpp"
using namespace cityhq;
__global__ void points(Tracer t,const Globals*g,int w,int h,float*sums){const int x=int(blockIdx.x*8+threadIdx.x),y=int(blockIdx.y*8+threadIdx.y);if(x>=w||y>=h)return;t.g=g;t.pixel(g->job.x+x,g->job.y+y,g->job.z,g->job.w,sums);}
static void ok(cudaError_t e){if(e!=cudaSuccess)throw Lost(cudaGetErrorString(e));}
struct Cuda:Chip{Tracer t{};void*part[City::PARTS]={};float*sums=nullptr;Globals*globals=nullptr;size_t room=0;
    Cuda(){int n=0;if(cudaGetDeviceCount(&n)!=cudaSuccess||!n)throw std::runtime_error("No NVIDIA card");ok(cudaMalloc(&globals,sizeof(Globals)));}
    string name()override{cudaDeviceProp p;ok(cudaGetDeviceProperties(&p,0));return string(p.name)+" (CUDA)";}
    void scene(const City&c)override{for(int i=0;i<City::PARTS;i++){if(part[i])ok(cudaFree(part[i]));part[i]=nullptr;size_t b=c.part[i].bytes;if(cudaMalloc(&part[i],std::max(b,size_t(64)))!=cudaSuccess)throw std::runtime_error("Not enough memory on the card");if(b)ok(cudaMemcpy(part[i],c.part[i].data,b,cudaMemcpyHostToDevice));}
        t.nd=(const Nd*)part[0];t.tw=(const V4*)part[1];t.vx=(const float*)part[2];t.ix=(const uint*)part[3];t.mt=(const int*)part[4];t.ins=(const In*)part[5];t.ord=(const int*)part[6];t.sty=(const Sty*)part[7];t.road=(const float*)part[8];t.sk=(const V4*)part[9];copies(c);}
    void copies(const City&c)override{ok(cudaMemcpy((Nd*)part[0]+c.topStart,c.top.data(),c.top.size()*sizeof(Nd),cudaMemcpyHostToDevice));ok(cudaMemcpy(part[5],c.copies.data(),c.copies.size()*sizeof(In),cudaMemcpyHostToDevice));ok(cudaMemcpy(part[6],c.order.data(),c.order.size()*4,cudaMemcpyHostToDevice));}
    void clear(size_t n)override{if(n!=room){if(sums)ok(cudaFree(sums));ok(cudaMalloc(&sums,n*80));room=n;}ok(cudaMemset(sums,0,n*80));}
    void draw(const Globals&g,int w,int h)override{ok(cudaMemcpy(globals,&g,sizeof g,cudaMemcpyHostToDevice));points<<<dim3((w+7)/8,(h+7)/8),dim3(8,8)>>>(t,globals,w,h,sums);ok(cudaGetLastError());ok(cudaDeviceSynchronize());}
    void read(vector<float>&o)override{o.resize(room*20);ok(cudaMemcpy(o.data(),sums,room*80,cudaMemcpyDeviceToHost));}};
int main(int c,char**v){return run(c,v,[]{return std::unique_ptr<Chip>(new Cuda);});}
