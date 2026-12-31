#import <Foundation/Foundation.h>
#import <CoreText/CoreText.h>
#import <Metal/Metal.h>
#include <simd/simd.h>
#include <cstdio>
#include <cmath>
#include <vector>
#include <chrono>

#pragma once
namespace nocturne {
using namespace std;

struct Args {
    int width,height,samples,frame;
    float time,shutter,exposure,variant;
};
static id<MTLTexture> engrave(id<MTLDevice> gpu) {
    int w=8192,h=2048;
    vector<unsigned char> ink(w*h);
    auto cs=CGColorSpaceCreateDeviceGray();
    auto c=CGBitmapContextCreate(ink.data(),w,h,8,w,cs,kCGImageAlphaNone);
    CGContextSetGrayFillColor(c,1,1);
    auto put=[&](NSString* word,float x,float y,float fontSize,float tracking,NSString* name=@"AvenirNext-DemiBold"){
        auto font=CTFontCreateWithName((__bridge CFStringRef)name,fontSize,nullptr);
        NSDictionary *attr=@{(__bridge id)kCTFontAttributeName:(__bridge id)font,
          (__bridge id)kCTKernAttributeName:@(tracking),
          (__bridge id)kCTForegroundColorFromContextAttributeName:@YES};
        auto string=[[NSAttributedString alloc] initWithString:word attributes:attr];
        auto line=CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)string);
        auto box=CTLineGetBoundsWithOptions(line,kCTLineBoundsUseGlyphPathBounds);
        CGContextSetTextPosition(c,x-CGRectGetMidX(box),h-y-CGRectGetMidY(box));
        CTLineDraw(line,c);
        CFRelease(line); CFRelease(font);
    };
    NSString* brand=@"paibot-renderer";
    put(brand,4096,190,148,13);
    put(@"65 mm     1 : 1.4     Ø 95",4096,505,104,11);
    put(@"NOCTURNE",4096,783,76,19);
    put(@"P L    /    0 1",4096,969,60,10);
    NSArray *feet=@[@"∞",@"60",@"40",@"25",@"18",@"13",@"10",@"8",@"7",@"6",@"5",@"4",@"3",@"2.5",@"2",@"1.8"];
    NSArray *meters=@[@"∞",@"20",@"12",@"8",@"6",@"4",@"3",@"2.5",@"2.1",@"1.8",@"1.5",@"1.2",@"0.9",@"0.75",@"0.6",@"0.55"];
    for(int j=0;j<16;j++){
        put(feet[j],256+512*j,1179,90,3);
        put(meters[j],256+512*j,1372,88,3);
    }
    NSArray *stop=@[@"T1.4",@"2",@"2.8",@"4",@"5.6",@"8",@"11",@"16"];
    for(int j=0;j<16;j++)put(stop[j%8],256+512*j,1553,94,3);
    put(@"65",4096,1820,294,4,@"AvenirNext-Bold");
    CGContextRelease(c); CGColorSpaceRelease(cs);
    auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm width:w height:h mipmapped:YES];
    d.storageMode=MTLStorageModeShared;
    auto tex=[gpu newTextureWithDescriptor:d];
    [tex replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0 withBytes:ink.data() bytesPerRow:w];
    return tex;
}
static double clockNow(){return chrono::duration<double>(chrono::steady_clock::now().time_since_epoch()).count();}

// A fixed 10 s shot. Each worker buffer stays on the GPU until the
// corresponding command has completed and the CPU has written its bytes.
static void render(id<MTLDevice> gpu, int scale, int frames, bool smooth, bool vertical) {
    if (isatty(fileno(stdout))) fail(@"Pipe --frames to ffmpeg or use ./export.sh");
    int w=1920*scale, h=1080*scale;
    if (vertical) std::swap(w,h);
    int samples=smooth?(vertical ? 36:48):4;
    const double dt=10.0/frames;
    auto queue=[gpu newCommandQueue];
    fprintf(stderr,"%s | %dx%d | %d spp\n",gpu.name.UTF8String,w,h,samples);
    NSError *err=nil;
    auto src=[NSString stringWithContentsOfFile:@"Optics-Nocturne/optics.metal" encoding:NSUTF8StringEncoding error:&err];
    if (!src) fail(err.localizedDescription);
    auto lib=[gpu newLibraryWithSource:src options:nil error:&err];
    if (!lib) fail(err.localizedDescription);
    auto job=[gpu newComputePipelineStateWithFunction:[lib newFunctionWithName:@"expose"] error:&err];
    if (!job) fail(err.localizedDescription);
    auto atlas=engrave(gpu);
    if (!atlas) fail(@"Failed to allocate the engraving atlas");
    auto init=[queue commandBuffer];
    auto blit=[init blitCommandEncoder];
    [blit generateMipmapsForTexture:atlas];
    [blit endEncoding];[init commit];[init waitUntilCompleted];
    if (init.error) fail(init.error.localizedDescription);
    constexpr int slots=3;
    id<MTLBuffer> images[slots];
    id<MTLCommandBuffer> cmds[slots];
    size_t bytes=size_t(w)*h*4;
    for(int i=0;i<slots;i++) {
          images[i]=[gpu newBufferWithLength:bytes options:MTLResourceStorageModeShared];
          if(!images[i]) fail(@"Frame buffer allocation failed");
    }
    double began=clockNow();
    for(int i=0;i<frames+slots;i++)@autoreleasepool{
        int slot=i%slots;
        if(i>=slots){
            [cmds[slot] waitUntilCompleted];
            if(cmds[slot].error)fail(cmds[slot].error.localizedDescription);
            if(fwrite(images[slot].contents,1,bytes,stdout)!=bytes) fail(@"Frame output failed");
            if((i-slots+1)%60==0)fprintf(stderr,"%d/%d  %.2f fps\n",i-slots+1,frames,(i-slots+1)/(clockNow()-began));
        }
        if(i>=frames)continue;
        double t=dt*i;
        Args a={w,h,samples,i,float(t),float(dt*.43),1,0};
        auto cmd=[queue commandBuffer];
        auto enc=[cmd computeCommandEncoder];
        if (!enc) fail(@"Compute encoder unavailable");
        [enc setComputePipelineState:job];[enc setTexture:atlas atIndex:0];
        [enc setBuffer:images[slot] offset:0 atIndex:0];
        [enc setBytes:&a length:sizeof(a) atIndex:1];
        [enc dispatchThreads:MTLSizeMake(w,h,1) threadsPerThreadgroup:MTLSizeMake(16,8,1)];
        [enc endEncoding];[cmd commit];cmds[slot]=cmd;
    }
}
} // namespace nocturne
