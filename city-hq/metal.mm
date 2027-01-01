// metal.mm : the light calculation on a Mac
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "run.hpp"
using namespace cityhq;
static string text(NSString*dir,NSString*name){NSError*e=nil;NSString*s=[NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:name] encoding:NSUTF8StringEncoding error:&e];if(!s)throw std::runtime_error(string("Missing ")+name.UTF8String);string r;std::istringstream in(s.UTF8String);for(string l;std::getline(in,l);)if(l.find("#include \"")&&l.find("#pragma once"))r+=l+"\n";return r;}
struct Metal:Chip{id<MTLDevice> dev;id<MTLCommandQueue> queue;id<MTLComputePipelineState> pipe;id<MTLBuffer> part[City::PARTS];id<MTLBuffer> sums;size_t room=0;double limit=25;
    Metal(NSString*dir){dev=MTLCreateSystemDefaultDevice();if(!dev)throw std::runtime_error("Metal is not available on this Mac");queue=[dev newCommandQueue];if(const char*s=getenv("CITY_HQ_LIMIT"))limit=atof(s);
        string s=text(dir,@"port.h")+text(dir,@"trace.h")+text(dir,@"trace.metal");NSError*e=nil;auto lib=[dev newLibraryWithSource:@(s.c_str()) options:nil error:&e];if(!lib)throw std::runtime_error(e.localizedDescription.UTF8String);
        pipe=[dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"points"] error:&e];if(!pipe)throw std::runtime_error(e.localizedDescription.UTF8String);}
    string name()override{char b[200];snprintf(b,sizeof b,"%s (Metal), ray tracing %s, largest buffer %.1f GB",dev.name.UTF8String,dev.supportsRaytracing?"yes":"no",dev.maxBufferLength/1e9);return b;}
    void scene(const City&c)override{for(int i=0;i<City::PARTS;i++){part[i]=nil;size_t b=std::max(c.part[i].bytes,size_t(64));if(b>dev.maxBufferLength||!(part[i]=[dev newBufferWithLength:b options:MTLResourceStorageModeShared]))throw std::runtime_error("The scene does not fit on this chip");memcpy(part[i].contents,c.part[i].data,c.part[i].bytes);}copies(c);}
    void copies(const City&c)override{memcpy((Nd*)part[City::NODES].contents+c.topStart,c.top.data(),c.top.size()*sizeof(Nd));memcpy(part[City::COPIES].contents,c.copies.data(),c.copies.size()*sizeof(In));memcpy(part[City::ORDER].contents,c.order.data(),c.order.size()*4);}
    void clear(size_t n)override{if(n!=room){sums=[dev newBufferWithLength:n*80 options:MTLResourceStorageModeShared];if(!sums)throw std::runtime_error("No memory for the picture");room=n;}memset(sums.contents,0,n*80);}
    void draw(const Globals&g,int w,int h)override{@autoreleasepool{auto b=[queue commandBuffer];auto e=[b computeCommandEncoder];[e setComputePipelineState:pipe];[e setBytes:&g length:sizeof g atIndex:0];for(int i=0;i<City::PARTS;i++)[e setBuffer:part[i] offset:0 atIndex:i+1];[e setBuffer:sums offset:0 atIndex:11];
        [e dispatchThreads:MTLSizeMake(w,h,1) threadsPerThreadgroup:MTLSizeMake(8,8,1)];[e endEncoding];auto done=dispatch_semaphore_create(0);[b addCompletedHandler:^(id<MTLCommandBuffer>){dispatch_semaphore_signal(done);}];[b commit];
        if(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,int64_t(limit*1e9))))throw Lost("time limit");if(b.status!=MTLCommandBufferStatusCompleted)throw Lost(b.error?b.error.localizedDescription.UTF8String:"unknown error");}}
    void read(vector<float>&o)override{const float*p=(const float*)sums.contents;o.assign(p,p+room*20);}};
int main(int c,char**v){@autoreleasepool{NSString*dir=[[NSProcessInfo.processInfo.arguments.firstObject stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"city-hq"];return run(c,v,[&]{return std::unique_ptr<Chip>(new Metal(dir));});}}
