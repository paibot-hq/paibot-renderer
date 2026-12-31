#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "../gltf.hpp"
#include "../gpu_wait.hpp"
#include "textures.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <vector>
#include <unistd.h>

// Offline path tracing of one subject on a concrete apron at sunset.
namespace hq {
using namespace simd;
using scene::Geometry;
using scene::Materials;
using scene::Vertex;

struct Options {
    int width, height;
    int frames, start, samples;
    float low = 0, high = 1;  // the part of the subject's height that fills the picture
    float turn = 0;           // degrees around the vertical axis, counter-clockwise from above
    bool whole() const { return low<=0 && high>=1; }
};

// Keep these structs in step with hq.metal.
struct Surface { float4 base, emission, coat; };
struct Globals {
    float4 sun, sunColor, sunX, sunY;
    float4 eye[2], forward[2], right[2];
    int2 size;
    int frame;
    float tanHalf, aperture, focus, ground, pixelAngle, exposure;
};
struct Job { int row, firstSample, samples, rows; };
struct Blur { int2 size; float sigma; int vertical; };
constexpr size_t halfBytes = 40, colorBytes = 12;
constexpr int skyWidth = 2048, skyHeight = 1024;

// Exit code that tells export.sh to continue from the next frame.
constexpr int gpuFault = 3;

// Upper bounds on the work in one command buffer, so that the desktop stays
// usable and a watchdog has no reason to step in. Samples per buffer are fixed:
// the sums are floats, and regrouping them would change the last bits.
constexpr size_t traceWork = 2'000'000;   // pixels * samples
constexpr size_t filterWork = 300'000;    // pixels
constexpr int samplesPerJob = 8;
constexpr int inFlight = 3;

constexpr float seconds = 10;

// ---- camera

struct Pose { float3 eye, forward, right; };

// The subject as stacked rings around its vertical axis. A turning camera then
// sees the same outline from every side, and the framing stays still.
struct Outline {
    float3 centre;
    float ground, height, radius;
    std::vector<float2> rings;  // radius, height

    explicit Outline(const Geometry& model) {
        float3 lo = model.vertices.front().position, hi = lo;
        for (auto& v : model.vertices) {
            lo = simd_min(lo,v.position);
            hi = simd_max(hi,v.position);
        }
        centre = (lo+hi)*0.5f;
        ground = lo.y;
        height = hi.y-lo.y;
        constexpr int count = 64;
        std::vector<float> reach(count,0.f);
        for (auto& v : model.vertices) {
            int k = std::clamp(int((v.position.y-lo.y)/std::max(height,1e-6f)*count),0,count-1);
            reach[k] = std::max(reach[k],length(v.position.xz-centre.xz));
        }
        radius = *std::max_element(reach.begin(),reach.end());
        for (int k=0;k<count;++k) {
            rings.push_back(float2{reach[k],lo.y+height*k/count});
            rings.push_back(float2{reach[k],lo.y+height*(k+1)/count});
        }
    }

    // Keep only a part of the height in the picture. The sides may be cut, so
    // aim at what stands near the axis of the body: at the head, for example,
    // and not halfway between the head and a raised arm.
    // If the part reaches the top of the subject, its tip stays in the picture too.
    void closeUp(const Geometry& model, float low, float high, float aspect, float azimuth) {
        float bottom = ground+height*low, top = ground+height*high;
        struct Piece { float2 place; float area; };
        std::vector<Piece> pieces;
        float2 aim = {0,0};
        double total = 0;
        for (size_t k=0;k<model.indices.size();k+=3) {
            float3 a = model.vertices[model.indices[k]].position;
            float3 b = model.vertices[model.indices[k+1]].position;
            float3 c = model.vertices[model.indices[k+2]].position, middle = (a+b+c)/3;
            Piece piece = {middle.xz,length(cross(b-a,c-a))};
            aim += piece.place*piece.area;
            total += piece.area;
            // Shoulders at the lower edge would pull the aim away from a head.
            if (fabsf(middle.y-(bottom+top)*0.5f)<=(top-bottom)*0.25f) pieces.push_back(piece);
        }
        aim = total>0 ? aim/float(total) : float2(centre.xz);
        // Compare places as the camera sees them, from left to right.
        float2 right = {cosf(azimuth),-sinf(azimuth)};
        float visible = (top-bottom)*0.5f/0.82f*aspect, reach = 0.8f*visible;
        for (int step=0;step<40 && !pieces.empty();++step) {
            float2 sum = {0,0};
            double area = 0;
            for (auto& piece : pieces) if (fabsf(dot(piece.place-aim,right))<reach) {
                sum += piece.place*piece.area;
                area += piece.area;
            }
            if (area>0) aim = sum/float(area);
            else reach *= 1.3f;
        }
        if (high>=1) {
            float2 tip = {0,0};
            int count = 0;
            for (auto& v : model.vertices) if (v.position.y>ground+height*0.97f) {
                tip += v.position.xz;
                ++count;
            }
            float room = 0.70f*visible, away = dot(tip/float(count)-aim,right);
            aim += right*(away-std::clamp(away,-room,room));
        }
        centre = {aim.x,(bottom+top)*0.5f,aim.y};
        rings = {float2{0,bottom},float2{0,top}};
    }
};

struct Camera {
    float3 target;
    float distance, tanHalf, aspect, elevation;
    static constexpr float azimuth = 0.50f;

    // One slow oval. Position and speed agree at both ends of the shot.
    Pose at(float time) const {
        float phase = 2*float(M_PI)*time/seconds;
        float turn = azimuth+0.20f*sinf(phase);
        float rise = elevation+0.022f*cosf(phase);
        float reach = distance*(1-0.035f*cosf(phase));
        float3 back = {cosf(rise)*sinf(turn),sinf(rise),cosf(rise)*cosf(turn)};
        float3 right = normalize(cross(float3{0,1,0},back));
        return {target+back*reach,-back,right};
    }

    // The distance at which the front of the subject is sharp in a close-up.
    float frontOf(const Geometry& model) const {
        Pose p = at(0);
        float3 up = cross(p.right,p.forward);
        std::vector<float> depth;
        for (auto& v : model.vertices) {
            float3 q = v.position-p.eye;
            float z = dot(q,p.forward), near = 0.35f*z*tanHalf*std::min(aspect,1.f);
            if (z>0 && dot(v.normal,p.forward)<0 && fabsf(dot(q,p.right))<near && fabsf(dot(q,up))<near) depth.push_back(z);
        }
        if (depth.empty()) return distance;
        auto tenth = depth.begin()+depth.size()/10;
        std::nth_element(depth.begin(),tenth,depth.end());
        return *tenth;
    }

    Camera(const Outline& subject, int width, int height, float space=0.03f) {
        aspect = float(width)/height;
        // About a 75 mm lens on full frame, measured on the short side.
        tanHalf = 0.165f*(aspect<1 ? 1/aspect : 1.f);
        // Look down on flat subjects and nearly level at tall ones.
        float slender = std::clamp(subject.height/(2*subject.radius),0.f,1.6f);
        elevation = 0.150f-0.060f*slender;
        target = subject.centre;
        distance = 4*subject.radius+subject.height;
        for (int pass=0;pass<24;++pass) {
            float wide = 0, top = -1e9f, bottom = 1e9f;
            for (int step=0;step<16;++step) {
                Pose p = at(seconds*step/16);
                float3 up = cross(p.right,p.forward);
                for (auto ring : subject.rings) for (int j=0;j<24;++j) {
                    float a = 2*float(M_PI)*j/24;
                    float3 q = {subject.centre.x+ring.x*cosf(a),ring.y,subject.centre.z+ring.x*sinf(a)};
                    q -= p.eye;
                    float z = std::max(dot(q,p.forward),0.05f*distance)*tanHalf;
                    wide = std::max(wide,fabsf(dot(q,p.right))/(z*aspect));
                    top = std::max(top,dot(q,up)/z);
                    bottom = std::min(bottom,dot(q,up)/z);
                }
            }
            // Leave more room below a whole subject than above it, for its shadow.
            target.y += ((top+bottom)*0.5f-space)*distance*tanHalf;
            float fill = std::max(wide/0.80f,(top-bottom)*0.5f/0.82f);
            distance *= 1+0.8f*(fill-1);
        }
        // Stay above the ground.
        float lowest = target.y+distance*sinf(elevation-0.022f)-subject.ground;
        if (lowest<0.12f) target.y += 0.12f-lowest;
    }
};

// ---- GPU work

class Renderer {
    id<MTLDevice> gpu;
    id<MTLCommandQueue> queue;
    id<MTLLibrary> library;
    Options opt;
    int frame = 0;
    double longest = 0;
    std::deque<std::pair<Pending,NSString*>> pending;

    id<MTLBuffer> vertices, triangles, surfaceOf, surfaces;
    id<MTLAccelerationStructure> shape;
    Textures textures;
    id<MTLBuffer> attributes, maps;
    id<MTLBuffer> sky, clear;
    id<MTLBuffer> halves, light, variance, smoothed, image, small[3], pixels;
    id<MTLComputePipelineState> trace, prepare, smooth, denoise, shrink, blur, develop;
    Globals globals{};

    id<MTLBuffer> allocate(size_t bytes, const void *data=nullptr) {
        // Only what the CPU reads or fills has to be shared.
        auto buffer = data ? [gpu newBufferWithBytes:data length:bytes options:MTLResourceStorageModeShared]
                           : [gpu newBufferWithLength:bytes options:MTLResourceStorageModePrivate];
        if (!buffer) fail(@"Allocation failed for --hq");
        return buffer;
    }

    id<MTLComputePipelineState> kernel(NSString *name) {
        NSError *err = nil;
        auto state = [gpu newComputePipelineStateWithFunction:[library newFunctionWithName:name] error:&err];
        if (!state) fail(err.localizedDescription);
        return state;
    }

    // Nothing of the current frame has been written while its jobs are open.
    void settle(size_t keep=0) {
        while (pending.size()>keep) {
            auto& [job,what] = pending.front();
            if (!settled(job,what)) {
                fprintf(stderr,"hq: resume at frame %d\n",frame);
                _exit(gpuFault);
            }
            longest = std::max(longest,job.cmd.GPUEndTime-job.cmd.GPUStartTime);
            pending.pop_front();
        }
    }

    template<class Encode> void compute(id<MTLComputePipelineState> state, MTLSize size, NSString *what, Encode encode) {
        settle(inFlight-1);
        auto cmd = [queue commandBuffer];
        auto enc = [cmd computeCommandEncoder];
        if (!enc) fail(@"Compute encoder unavailable");
        [enc setComputePipelineState:state];
        encode(enc);
        [enc dispatchThreads:size threadsPerThreadgroup:size.height>1 ? MTLSizeMake(8,8,1) : MTLSizeMake(1,1,1)];
        [enc endEncoding];
        pending.push_back({submit(cmd),what});
    }

    // Split an image into bands of whole threadgroups.
    template<class Encode> void bands(id<MTLComputePipelineState> state, int width, int height, size_t work,
                                      Job job, NSString *name, Encode encode) {
        int rows = std::max(8,int(work/width)/8*8);
        for (int row=0;row<height;row+=rows) @autoreleasepool {
            job.row = row;
            job.rows = std::min(rows,height-row);
            auto what = [NSString stringWithFormat:@"%@, frame %d, rows %d-%d",name,frame,row,row+job.rows-1];
            compute(state,MTLSizeMake(width,job.rows,1),what,[&](id<MTLComputeCommandEncoder> enc) {
                [enc setBytes:&globals length:sizeof(globals) atIndex:1];
                [enc setBytes:&job length:sizeof(job) atIndex:2];
                encode(enc);
            });
        }
    }

    void buildShape(size_t triangleCount) {
        auto mesh = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        mesh.vertexBuffer = vertices;
        mesh.vertexFormat = MTLAttributeFormatFloat3;
        mesh.vertexStride = sizeof(Vertex);
        mesh.indexBuffer = triangles;
        mesh.indexType = MTLIndexTypeUInt32;
        mesh.triangleCount = triangleCount;
        mesh.opaque = YES;
        auto desc = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        desc.geometryDescriptors = @[mesh];
        auto sizes = [gpu accelerationStructureSizesWithDescriptor:desc];
        shape = [gpu newAccelerationStructureWithSize:sizes.accelerationStructureSize];
        if (!shape) fail(@"Ray tracing allocation failed");
        auto scratch = allocate(std::max<size_t>(sizes.buildScratchBufferSize,1));
        auto cmd = [queue commandBuffer];
        auto enc = [cmd accelerationStructureCommandEncoder];
        [enc buildAccelerationStructure:shape descriptor:desc scratchBuffer:scratch scratchBufferOffset:0];
        [enc endEncoding];
        pending.push_back({submit(cmd),@"acceleration structure"});
        settle();
    }

    void upload(const Geometry& model, const Materials& materials) {
        std::vector<Surface> list;
        for (auto& m : materials.list) {
            list.push_back({{m.color.x,m.color.y,m.color.z,std::max(m.roughness,0.05f)},
                            {m.emission.x,m.emission.y,m.emission.z,m.metallic},
                            {m.clearcoat,m.clearcoatRoughness,0,0}});
        }
        size_t count = model.indices.size()/3;
        std::vector<uint32_t> table = materials.triangle;
        if (list.empty()) {
            // The house orange as lacquered paint.
            list.push_back({{0.80f,0.150f,0.012f,0.36f},{0,0,0,0},{1,0,1,0}});
            table.assign(count,0);
        }
        if (table.size()!=count) fail(@"Material table does not match the mesh");
        vertices = allocate(model.vertices.size()*sizeof(Vertex),model.vertices.data());
        triangles = allocate(model.indices.size()*sizeof(uint32_t),model.indices.data());
        surfaceOf = allocate(table.size()*sizeof(uint32_t),table.data());
        surfaces = allocate(list.size()*sizeof(Surface),list.data());
        buildShape(count);
        if (materials.images.empty()) return;
        double t0 = clockNow();
        textures.load(gpu,queue,materials);
        attributes = allocate(materials.attributes.size()*sizeof(scene::Attributes),materials.attributes.data());
        maps = allocate(textures.surfaces.size()*sizeof(SurfaceMaps),textures.surfaces.data());
        fprintf(stderr,"hq: %zu textures, %.0f MB, loaded in %.2f s\n",textures.list.size(),textures.bytes/1e6,clockNow()-t0);
    }

    void makeSky() {
        // Low evening sun behind the subject and to one side: a bright rim
        // towards the light and a long shadow that falls forward and across.
        float height = 0.27f, azimuth = Camera::azimuth+1.86f;
        float3 sun = {cosf(height)*sinf(azimuth),sinf(height),cosf(height)*cosf(azimuth)};
        float3 x = normalize(cross(float3{0,1,0},sun)), y = cross(sun,x);
        globals.sun = simd_make_float4(sun,0);
        globals.sunX = simd_make_float4(x,0);
        globals.sunY = simd_make_float4(y,0);
        auto color = [gpu newBufferWithLength:sizeof(float4) options:MTLResourceStorageModeShared];
        compute(kernel(@"sunlight"),MTLSizeMake(1,1,1),@"sunlight",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:color offset:0 atIndex:0];
            [enc setBytes:&globals length:sizeof(globals) atIndex:1];
        });
        settle();
        globals.sunColor = *static_cast<float4*>(color.contents);
        sky = allocate(size_t(skyWidth)*skyHeight*sizeof(float4));
        clear = allocate(size_t(skyWidth)*skyHeight*sizeof(float4));
        bands(kernel(@"skyTable"),skyWidth,skyHeight,filterWork,{},@"sky",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:sky offset:0 atIndex:0];
            [enc setBuffer:clear offset:0 atIndex:3];
        });
        settle();
    }

    void tracePaths() {
        for (int first=0;first<opt.samples;first+=samplesPerJob) {
            Job job = {0,first,std::min(samplesPerJob,opt.samples-first),0};
            bands(trace,opt.width,opt.height,traceWork/job.samples,job,@"light",[&](id<MTLComputeCommandEncoder> enc) {
                [enc setAccelerationStructure:shape atBufferIndex:0];
                [enc setBuffer:vertices offset:0 atIndex:3];
                [enc setBuffer:triangles offset:0 atIndex:4];
                [enc setBuffer:surfaceOf offset:0 atIndex:5];
                [enc setBuffer:surfaces offset:0 atIndex:6];
                [enc setBuffer:sky offset:0 atIndex:7];
                [enc setBuffer:clear offset:0 atIndex:8];
                [enc setBuffer:halves offset:0 atIndex:9];
                if (textures.list.empty()) return;
                [enc setBuffer:attributes offset:0 atIndex:10];
                [enc setBuffer:maps offset:0 atIndex:11];
                [enc setTextures:textures.list.data() withRange:NSMakeRange(0,textures.list.size())];
                [enc setSamplerStates:textures.samplers.data() withRange:NSMakeRange(0,textures.samplers.size())];
            });
        }
    }

    void filter() {
        Job job = {0,0,opt.samples,0};
        bands(prepare,opt.width,opt.height,filterWork*8,job,@"filter setup",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:halves offset:0 atIndex:0];
            [enc setBuffer:light offset:0 atIndex:3];
            [enc setBuffer:variance offset:0 atIndex:4];
        });
        bands(smooth,opt.width,opt.height,filterWork*8,job,@"filter variance",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:variance offset:0 atIndex:0];
            [enc setBuffer:smoothed offset:0 atIndex:3];
        });
        bands(denoise,opt.width,opt.height,filterWork,job,@"filter",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:halves offset:0 atIndex:0];
            [enc setBuffer:light offset:0 atIndex:3];
            [enc setBuffer:smoothed offset:0 atIndex:4];
            [enc setBuffer:image offset:0 atIndex:5];
        });
    }

    void finishLook() {
        int2 size = {opt.width/4,opt.height/4};
        compute(shrink,MTLSizeMake(size.x,size.y,1),@"glow",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:image offset:0 atIndex:0];
            [enc setBytes:&globals length:sizeof(globals) atIndex:1];
            [enc setBuffer:small[0] offset:0 atIndex:2];
        });
        // small[1] is the tight glow, small[2] the wide one.
        float unit = std::min(opt.width,opt.height)/1080.f/4;
        auto temporary = allocate(size_t(size.x)*size.y*colorBytes);
        for (int k : {1,2}) for (int vertical : {0,1}) {
            Blur b = {size,k==1 ? std::max(0.6f,5*unit) : std::max(1.f,34*unit),vertical};
            compute(blur,MTLSizeMake(size.x,size.y,1),@"glow",[&](id<MTLComputeCommandEncoder> enc) {
                [enc setBuffer:vertical ? temporary : small[0] offset:0 atIndex:0];
                [enc setBytes:&b length:sizeof(b) atIndex:1];
                [enc setBuffer:vertical ? small[k] : temporary offset:0 atIndex:2];
            });
        }
        compute(develop,MTLSizeMake(opt.width,opt.height,1),@"develop",[&](id<MTLComputeCommandEncoder> enc) {
            [enc setBuffer:image offset:0 atIndex:0];
            [enc setBytes:&globals length:sizeof(globals) atIndex:1];
            [enc setBuffer:small[1] offset:0 atIndex:2];
            [enc setBuffer:small[2] offset:0 atIndex:3];
            [enc setBuffer:pixels offset:0 atIndex:4];
        });
    }

public:
    Renderer(id<MTLDevice> device, NSString *dir, const Options& options, const Materials& materials) : gpu(device), opt(options) {
        if (!gpu.supportsRaytracing) fail(@"--hq needs a GPU with Metal ray tracing");
        frame = opt.start;
        queue = [gpu newCommandQueue];
        NSError *err = nil;
        auto source = [NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:@"hq/hq.metal"]
                                                encoding:NSUTF8StringEncoding error:&err];
        if (!source) fail(err.localizedDescription);
        MTLCompileOptions *compile = nil;
        if (!materials.images.empty()) {
            compile = [MTLCompileOptions new];
            bool cut = std::any_of(materials.list.begin(),materials.list.end(),[](auto& m) { return m.alphaMode!=scene::Material::opaque; });
            compile.preprocessorMacros = cut ? @{@"TEXTURED":@1,@"CUTOUTS":@1} : @{@"TEXTURED":@1};
        }
        library = [gpu newLibraryWithSource:source options:compile error:&err];
        if (!library) fail(err.localizedDescription);
        trace = kernel(@"tracePaths");
        prepare = kernel(@"filterPrepare");
        smooth = kernel(@"filterVariance");
        denoise = kernel(@"filterLight");
        shrink = kernel(@"shrink");
        blur = kernel(@"blur");
        develop = kernel(@"develop");
        size_t count = size_t(opt.width)*opt.height;
        halves = allocate(count*2*halfBytes);
        light = allocate(count*2*colorBytes);
        variance = allocate(count*colorBytes);
        smoothed = allocate(count*colorBytes);
        image = allocate(count*colorBytes);
        for (auto& b : small) b = allocate(count/16*colorBytes);
        pixels = [gpu newBufferWithLength:count*4 options:MTLResourceStorageModeShared];
        if (!pixels) fail(@"Frame buffer allocation failed");
    }

    void run(const Geometry& model, const Materials& materials) {
        fprintf(stderr,"--hq | %dx%d | %d spp | %zu triangles\n",opt.width,opt.height,opt.samples,model.indices.size()/3);
        upload(model,materials);
        makeSky();
        Outline outline(model);
        if (!opt.whole()) outline.closeUp(model,opt.low,opt.high,float(opt.width)/opt.height,Camera::azimuth);
        Camera camera(outline,opt.width,opt.height,opt.whole() ? 0.03f : 0.f);
        globals.size = {opt.width,opt.height};
        globals.tanHalf = camera.tanHalf;
        globals.ground = outline.ground;
        globals.pixelAngle = 2*camera.tanHalf/opt.height;
        // Focus on the near side of the subject with a gentle falloff behind it.
        globals.focus = opt.whole() ? camera.distance-0.55f*outline.radius : camera.frontOf(model);
        globals.aperture = 0.0030f*camera.distance;
        globals.exposure = 0.66f;
        // Half of the frame interval, but no longer than a film camera would
        // use: a still or a short test strip covers the same ten seconds.
        float interval = seconds/opt.frames, shutter = std::min(interval,1/24.f)*0.5f;
        double began = clockNow(), slowest = 0;
        longest = 0;
        for (frame=opt.start;frame<opt.frames;++frame) @autoreleasepool {
            double t0 = clockNow();
            float time = seconds*(double(frame)/opt.frames);
            for (int k=0;k<2;++k) {
                Pose p = camera.at(time+(k-0.5f)*shutter);
                globals.eye[k] = simd_make_float4(p.eye,0);
                globals.forward[k] = simd_make_float4(p.forward,0);
                globals.right[k] = simd_make_float4(p.right,0);
            }
            globals.frame = frame;
            tracePaths();
            filter();
            finishLook();
            settle();
            // Flush so that a later _exit cannot cut this frame short.
            size_t bytes = size_t(opt.width)*opt.height*4;
            if (fwrite(pixels.contents,1,bytes,stdout)!=bytes || fflush(stdout)) fail(@"Frame output failed");
            double spent = clockNow()-t0;
            slowest = std::max(slowest,spent);
            fprintf(stderr,"hq: frame %d of %d, %.2f s\n",frame+1,opt.frames,spent);
        }
        int count = opt.frames-opt.start;
        fprintf(stderr,"hq: %d frames, mean %.2f s, slowest %.2f s, longest GPU job %.3f s\n",
                count,(clockNow()-began)/count,slowest,longest);
    }
};

static void turnModel(Geometry& model, Materials& materials, float degrees) {
    float a = degrees*float(M_PI)/180, c = cosf(a), s = sinf(a);
    auto turned = [&](float3 v) { return float3{c*v.x+s*v.z,v.y,c*v.z-s*v.x}; };
    for (auto& v : model.vertices) {
        v.position = turned(v.position);
        v.normal = turned(v.normal);
    }
    for (auto& v : materials.attributes) for (auto& t : v.tangent) t = simd_make_float4(turned(t.xyz),t.w);
}

static void render(id<MTLDevice> gpu, Geometry& model, Materials& materials, NSString *dir, const Options& opt) {
    if (isatty(fileno(stdout))) fail(@"Pipe --frames to ffmpeg or use ./export.sh");
    if (opt.turn!=0) turnModel(model,materials,opt.turn);
    Renderer(gpu,dir,opt,materials).run(model,materials);
}
} // namespace hq
