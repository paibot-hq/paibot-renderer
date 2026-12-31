#import <Cocoa/Cocoa.h>
#import <MetalKit/MetalKit.h>
#import <ModelIO/ModelIO.h>
#include "scene.hpp"
#include "gltf.hpp"
#include "liberty.hpp"
#include "city.hpp"
#include "projection.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>
#include <unistd.h>

using namespace simd;
using namespace scene;
using namespace std;
constexpr MTLPixelFormat format = MTLPixelFormatBGRA8Unorm_sRGB;
struct Mesh {
    id<MTLBuffer> vertices, indices;
    NSUInteger count;
};

static void fail(NSString *reason) {
    fprintf(stderr, "%s\n", reason.UTF8String);
    exit(1);
}

#include "Optics-Nocturne/optics.hpp"
#include "hq/hq.hpp"

static Mesh upload(id<MTLDevice> gpu, const vector<Vertex>& vertices, const vector<uint32_t>& indices) {
    if (vertices.empty() || indices.empty()) fail(@"No triangles found");
    auto vb = [gpu newBufferWithBytes:vertices.data() length:vertices.size()*sizeof(Vertex)
                              options:MTLResourceStorageModeShared];
    auto ib = [gpu newBufferWithBytes:indices.data() length:indices.size()*sizeof(uint32_t)
                              options:MTLResourceStorageModeShared];
    if (!vb || !ib) fail(@"Mesh allocation failed");
    return {vb, ib, indices.size()};
}

static Geometry readOBJ(NSString *path) {
    NSURL *url = [NSURL fileURLWithPath:path];
    if (![url.pathExtension.lowercaseString isEqualToString:@"obj"] ||
        ![[NSFileManager defaultManager] fileExistsAtPath:path]) fail(@"Expected an existing .obj file");
    MDLAsset *asset = [[MDLAsset alloc] initWithURL:url];
    Geometry model;
    auto& vertices = model.vertices;
    auto& indices = model.indices;
    for (MDLMesh *mesh in [asset childObjectsOfClass:MDLMesh.class]) {
        if (![mesh vertexAttributeDataForAttributeNamed:MDLVertexAttributeNormal])
            [mesh addNormalsWithAttributeNamed:MDLVertexAttributeNormal creaseThreshold:0.5];
        auto positions = [mesh vertexAttributeDataForAttributeNamed:MDLVertexAttributePosition asFormat:MDLVertexFormatFloat3];
        auto normals = [mesh vertexAttributeDataForAttributeNamed:MDLVertexAttributeNormal asFormat:MDLVertexFormatFloat3];
        if (!positions || !normals) fail(@"Missing vertex data");
        uint32_t base = vertices.size();
        for (NSUInteger i=0; i<mesh.vertexCount; ++i) {
            Vertex v;
            memcpy(&v.position, (char*)positions.dataStart+i*positions.stride, 12);
            memcpy(&v.normal, (char*)normals.dataStart+i*normals.stride, 12);
            vertices.push_back(v);
        }
        for (MDLSubmesh *part in mesh.submeshes) {
            if (part.geometryType != MDLGeometryTypeTriangles) fail(@"Expected triangular mesh");
            auto buffer = [part indexBufferAsIndexType:MDLIndexBitDepthUInt32];
            auto map = buffer.map;
            auto data = (uint32_t*)map.bytes;
            for (NSUInteger i=0; i<part.indexCount; ++i) {
                if (data[i] >= mesh.vertexCount) fail(@"Invalid mesh index");
                indices.push_back(base+data[i]);
            }
        }
    }
    if (vertices.empty()) fail(@"Empty OBJ");
    float3 lo = vertices.front().position, hi = lo;
    for (const auto& v : vertices) {
        lo = simd_min(lo,v.position);
        hi = simd_max(hi,v.position);
    }
    float size = simd_reduce_max(hi-lo);
    if (!(size > 0)) fail(@"Invalid model bounds");
    for (auto& v : vertices) v.position = (v.position-(hi+lo)*0.5f)*(3.f/size);
    if (indices.empty()) fail(@"No triangles found");
    return model;
}

static Geometry readModel(NSString *path, Materials *materials=nullptr) {
    if (!path) return knot();
    if ([path.pathExtension.lowercaseString isEqualToString:@"glb"])
        return loadGLB(path.fileSystemRepresentation,true,materials);
    return readOBJ(path);
}

struct Scene : World {
    id<MTLDevice> gpu;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> solid, background;
    id<MTLDepthStencilState> depth;
    Mesh subject, tiles, train;
    id<MTLTexture> shadows, rooftops;
    id<MTLTexture> environment;
    id<MTLTexture> appearance;
    id<MTLAccelerationStructure> buildings;

    // Each primary triangle resolves to a world-space irradiance grid.
    // Triangle pairs on one wall share their grid. Index zero means that
    // the surface is outside the bake or uses a different material.
    id<MTLBuffer> triangleGrid, charts, radiance;
    void bakeLighting(id<MTLLibrary> lib, const Geometry& model) {
        struct Chart { float4 origin, across, rise, normal; };
        vector<Chart> patches(1);
        vector<uint32_t> table(model.indices.size()/3,0);
        size_t texels = 0;
        auto point = [&](size_t i) { return model.vertices[model.indices[i]].position; };
        for (size_t k=0;k<model.indices.size();k+=3) {
            const auto& first = model.vertices[model.indices[k]];
            float3 normal=first.normal;
            bool wall=normal.y>=10000.f || normal.y==Empire::Stone;
            if (!wall && (normal.y!=1.f || first.position.y<=0)) continue;
            float3 p=point(k), a=point(k+1), b=point(k+2);
            float radius=length(p.xz);
            if (radius>16.f) continue;
            float3 x=a-p, y=b-p;
            if (wall) {
                normal.y=0;
            } else {
                float3 hi=simd::max(p,simd::max(a,b));
                p=simd::min(p,simd::min(a,b));
                x={hi.x-p.x,0,0};
                y={0,0,hi.z-p.z};
            }
            float w=length(x), h=length(y);
            if (w<0.00001f || h<0.00001f) continue;
            // Metre-scale samples by the ride, progressively coarser in
            // the distance. A fixed atlas avoids new random noise each frame.
            float spacing=radius<6.f ? (wall ? 0.046f : 0.028f) : radius<10.f ? 0.082f : 0.16f;
            int cols=std::clamp(int(ceilf(w/spacing))+1,2,72);
            int rows=std::clamp(int(ceilf(h/spacing))+1,2,92);
            if (texels+cols*rows>16000000) fail(@"Too many irradiance samples");
            table[k/3]=uint32_t(patches.size());
            if (wall) {
                if (k+5>=model.indices.size() || model.indices[k+3]!=model.indices[k+2] ||
                    model.indices[k+4]!=model.indices[k+1]) fail(@"Expected two adjacent facade triangles");
                table[k/3+1]=table[k/3];
                k+=3;
            }
            float3 dx=x/(cols-1.f), dy=y/(rows-1.f);
            patches.push_back({{p.x,p.y,p.z,float(texels)},
                               {dx.x,dx.y,dx.z,float(cols)},
                               {dy.x,dy.y,dy.z,float(rows)},
                               {normal.x,normal.y,normal.z,0}});
            texels+=cols*rows;
        }
        if (!texels) fail(@"No building surfaces to illuminate");
        triangleGrid = [gpu newBufferWithBytes:table.data() length:table.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
        charts = [gpu newBufferWithBytes:patches.data() length:patches.size()*sizeof(Chart) options:MTLResourceStorageModeShared];
        radiance = [gpu newBufferWithLength:texels*8 options:MTLResourceStorageModePrivate];
        if (!triangleGrid || !charts || !radiance) fail(@"Cannot allocate diffuse lighting");
        NSError *error=nil;
        auto kernel = [gpu newComputePipelineStateWithFunction:[lib newFunctionWithName:@"bounceLight"] error:&error];
        if (!kernel) fail(error.localizedDescription);
        fprintf(stderr,"GI: %zu surfaces, %zu samples, 2 diffuse bounces\n",patches.size()-1,texels);
        // Yield the GPU between chunks during a long bake. The kernel
        // skips the sentinel chart, so a relative group i still reads the
        // original chart at first+i+1, with an absolute radiance offset.
        constexpr size_t chunk = 1024;
        for (size_t first=0; first<patches.size()-1; first+=chunk) @autoreleasepool {
            size_t count = std::min(chunk,patches.size()-1-first);
            auto cmd = [queue commandBuffer];
            auto enc = [cmd computeCommandEncoder];
            [enc setComputePipelineState:kernel];
            [enc setAccelerationStructure:buildings atBufferIndex:0];
            [enc setBuffer:subject.vertices offset:0 atIndex:1];
            [enc setBuffer:subject.indices offset:0 atIndex:2];
            [enc setBuffer:charts offset:first*sizeof(Chart) atIndex:3];
            [enc setBuffer:radiance offset:0 atIndex:4];
            [enc dispatchThreadgroups:MTLSizeMake(count,1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)];
            [enc endEncoding];
            [cmd commit];
            [cmd waitUntilCompleted];
            if (cmd.error) fail(cmd.error.localizedDescription);
        }
    }

    void buildAccelerationStructure() {
        auto triangles = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
        triangles.vertexBuffer = subject.vertices;
        triangles.vertexFormat = MTLAttributeFormatFloat3;
        triangles.vertexStride = sizeof(Vertex);
        triangles.indexBuffer = subject.indices;
        triangles.indexType = MTLIndexTypeUInt32;
        triangles.triangleCount = subject.count/3;
        triangles.opaque = YES;
        auto desc = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
        desc.geometryDescriptors = @[triangles];
        auto sizes = [gpu accelerationStructureSizesWithDescriptor:desc];
        buildings = [gpu newAccelerationStructureWithSize:sizes.accelerationStructureSize];
        auto scratch = [gpu newBufferWithLength:sizes.buildScratchBufferSize options:MTLResourceStorageModePrivate];
        if (!buildings || !scratch) fail(@"Ray tracing allocation failed");
        auto cmd = [queue commandBuffer];
        auto encoder = [cmd accelerationStructureCommandEncoder];
        [encoder buildAccelerationStructure:buildings descriptor:desc scratchBuffer:scratch scratchBufferOffset:0];
        [encoder endEncoding];
        [cmd commit];
        [cmd waitUntilCompleted];
        if (cmd.error) fail(cmd.error.localizedDescription);
    }
    array<id<MTLBuffer>,3> buffers;
    dispatch_semaphore_t available = dispatch_semaphore_create(3);
    size_t slot = 0;
    Scene(id<MTLDevice> device, NSString *obj, bool nyc, bool rt, bool projected, bool golden, bool coaster, bool gi, bool island) : gpu(device) {
        liberty=island;
        if (island) course=Coaster(true);
        queue = [gpu newCommandQueue];
        NSString *dir = NSProcessInfo.processInfo.arguments.firstObject.stringByDeletingLastPathComponent;
        NSString *file = [dir stringByAppendingPathComponent:@"shaders.metal"];
        NSError *err = nil;
        NSString *source = [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:&err];
        if (!source) fail(err.localizedDescription);
        NSString *lighting = [NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:@"city.shader"]
                                                     encoding:NSUTF8StringEncoding error:&err];
        if (!lighting) fail(err.localizedDescription);
        source = [source stringByReplacingOccurrencesOfString:@"#include \"city.shader\"" withString:lighting];
        auto options = [MTLCompileOptions new];
        options.preprocessorMacros = @{@"TRACE_CITY": @(int(rt)), @"GOLDEN": @(int(golden)), @"DIFFUSE_GI": @(int(gi))};
        id<MTLLibrary> lib = [gpu newLibraryWithSource:source options:options error:&err];
        if (!lib) fail(err.localizedDescription);
        auto pipeline = [&](NSString *vs, NSString *fs) {
            auto desc = [MTLRenderPipelineDescriptor new];
            desc.vertexFunction = [lib newFunctionWithName:vs];
            desc.fragmentFunction = [lib newFunctionWithName:fs];
            desc.colorAttachments[0].pixelFormat = format;
            desc.rasterSampleCount = samples;
            desc.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            NSError *error = nil;
            auto state = [gpu newRenderPipelineStateWithDescriptor:desc error:&error];
            if (!state) fail(error.localizedDescription);
            return state;
        };
        solid = pipeline(@"transform",@"shade");
        background = pipeline(@"backdrop",@"gradient");
        auto desc = [MTLDepthStencilDescriptor new];
        desc.depthCompareFunction = MTLCompareFunctionLessEqual;
        desc.depthWriteEnabled = YES;
        depth = [gpu newDepthStencilStateWithDescriptor:desc];
        city = nyc || golden;
        sunset = golden;
        ride = coaster;
        photo = projected;
        resetCamera();
        int side = city && !rt ? shadowSize : 1;
        auto texture = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float
                                                                          width:side height:side mipmapped:NO];
        texture.storageMode = MTLStorageModeShared;
        shadows = [gpu newTextureWithDescriptor:texture];
        if (!shadows) fail(@"Shadow map allocation failed");
        if (city || photo) {
            NSString *name = photo ? @"midtown-projection.rgba" : sunset ? @"orbit-materials.rgba" : @"materials.rgba";
            auto pixels = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:name]];
            NSUInteger w = photo ? 1800 : sunset ? 3232 : 2508, h = photo ? 941 : sunset ? 2172 : 1254;
            if (pixels.length != w*h*4) fail([@"Invalid texture: " stringByAppendingString:name]);
            auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB
                                                                           width:w height:h mipmapped:!photo];
            desc.storageMode = MTLStorageModeShared;
            appearance = [gpu newTextureWithDescriptor:desc];
            if (!appearance) fail(@"Texture allocation failed");
            [appearance replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0 withBytes:pixels.bytes bytesPerRow:w*4];
            if (!photo) {
                auto cmd = [queue commandBuffer];
                auto blit = [cmd blitCommandEncoder];
                [blit generateMipmapsForTexture:appearance];
                [blit endEncoding];
                [cmd commit];
                [cmd waitUntilCompleted];
                if (cmd.error) fail(cmd.error.localizedDescription);
            }
        }
        if (photo) {
            try {
                auto model = skylineMesh([dir stringByAppendingPathComponent:@"midtown.depth"].fileSystemRepresentation);
                subject = upload(gpu,model.vertices,model.indices);
            } catch (const std::exception& error) {
                fail(@(error.what()));
            }
        } else if (city) {
            try {
                NSUInteger skyW = sunset ? 8688 : 2048, skyH = sunset ? 724 : 512;
                NSString *skyFile = sunset ? @"horizon.rgba" : @"evening.rgba";
                NSData *sky = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:skyFile]];
                if (sky.length != skyW*skyH*4) fail([@"Invalid sky: " stringByAppendingString:skyFile]);
                auto skyDesc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:(sunset ? MTLPixelFormatRGBA8Unorm_sRGB : MTLPixelFormatRGBA8Unorm)
                                                                                  width:skyW height:skyH mipmapped:NO];
                skyDesc.storageMode = MTLStorageModeShared;
                environment = [gpu newTextureWithDescriptor:skyDesc];
                if (!environment) fail(@"Sky texture allocation failed");
                [environment replaceRegion:MTLRegionMake2D(0,0,skyW,skyH) mipmapLevel:0
                                  withBytes:sky.bytes bytesPerRow:skyW*4];
                auto model = liberty ? libertyIsland([dir stringByAppendingPathComponent:@"liberty.glb"].fileSystemRepresentation) :
                             midtown([dir stringByAppendingPathComponent:@"midtown.txt"].fileSystemRepresentation,sunset);
                auto heights = cityHeights(model,true);
                auto roofDesc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Float
                                                                                    width:roofSize height:roofSize mipmapped:NO];
                roofDesc.storageMode = MTLStorageModeShared;
                rooftops = [gpu newTextureWithDescriptor:roofDesc];
                if (!rooftops) fail(@"Roof height map allocation failed");
                [rooftops replaceRegion:MTLRegionMake2D(0,0,roofSize,roofSize) mipmapLevel:0
                              withBytes:heights.data() bytesPerRow:roofSize*sizeof(float)];
                if (ride) {
                    course.addRails(model);
                    auto car = leadCar();
                    train = upload(gpu,car.vertices,car.indices);
                }
                subject = upload(gpu,model.vertices,model.indices);
                if (rt) {
                    buildAccelerationStructure();
                    if (gi) bakeLighting(lib,model);
                }
                else {
                    auto map = cityHeights(model,false);
                    [shadows replaceRegion:MTLRegionMake2D(0,0,side,side) mipmapLevel:0
                                 withBytes:map.data() bytesPerRow:side*sizeof(float)];
                }
            } catch (const std::exception& error) {
                fail(@(error.what()));
            }
        } else {
            try {
                auto model = readModel(obj);
                subject = upload(gpu,model.vertices,model.indices);
            } catch (const std::exception& e) { fail(@(e.what())); }
        }
        auto tile = column();
        tiles = upload(gpu,tile.vertices,tile.indices);
        for (auto& buf : buffers) {
            buf = [gpu newBufferWithLength:(capacity+1)*sizeof(Instance) options:MTLResourceStorageModeShared];
            if (!buf) fail(@"Instance allocation failed");
        }
    }

    id<MTLCommandBuffer> draw(MTLRenderPassDescriptor *pass, id<MTLDrawable> drawable, float t, uint2 disc={0,1}) {
        dispatch_semaphore_wait(available, DISPATCH_TIME_FOREVER);
        auto instances = buffers[slot++ % buffers.size()];
        auto data = (Instance*)instances.contents;
        auto target = pass.colorAttachments[0].texture;
        Frame frame = prepare(data,target.width,target.height,t);
        auto cmd = [queue commandBuffer];
        auto enc = [cmd renderCommandEncoderWithDescriptor:pass];
        [enc setDepthStencilState:depth];
        [enc setFrontFacingWinding:MTLWindingCounterClockwise];
        [enc setRenderPipelineState:solid];
        [enc setFragmentTexture:shadows atIndex:0];
        [enc setFragmentTexture:rooftops ?: shadows atIndex:3];
        [enc setFragmentTexture:city ? environment : shadows atIndex:1];
        [enc setFragmentTexture:appearance ?: shadows atIndex:2];
        if (buildings) {
            [enc setFragmentBytes:&disc length:sizeof(disc) atIndex:9];
            [enc setFragmentAccelerationStructure:buildings atBufferIndex:3];
            [enc setFragmentBuffer:subject.vertices offset:0 atIndex:4];
            [enc setFragmentBuffer:subject.indices offset:0 atIndex:5];
        }
        if (radiance) {
            [enc setFragmentBuffer:triangleGrid offset:0 atIndex:6];
            [enc setFragmentBuffer:charts offset:0 atIndex:7];
            [enc setFragmentBuffer:radiance offset:0 atIndex:8];
        }
        [enc setVertexBytes:&frame length:sizeof(frame) atIndex:2];
        [enc setFragmentBytes:&frame length:sizeof(frame) atIndex:2];
        auto drawMesh = [&](const Mesh& mesh, NSUInteger offset, NSUInteger count) {
            [enc setVertexBuffer:mesh.vertices offset:0 atIndex:0];
            [enc setVertexBuffer:instances offset:offset*sizeof(Instance) atIndex:1];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:mesh.count
                             indexType:MTLIndexTypeUInt32 indexBuffer:mesh.indices indexBufferOffset:0
                         instanceCount:count];
        };
        drawMesh(subject,0,1);
        if (ride) drawMesh(train,0,1);
        [enc setCullMode:MTLCullModeBack];
        if (visible) drawMesh(tiles,1,visible);
        [enc setCullMode:MTLCullModeNone];
        [enc setRenderPipelineState:background];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        if (drawable) [cmd presentDrawable:drawable];
        dispatch_semaphore_t gate = available;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> result) {
            if (result.error) fail(result.error.localizedDescription);
            dispatch_semaphore_signal(gate);
        }];
        [cmd commit];
        return cmd;
    }
};

static MTLRenderPassDescriptor *offscreen(id<MTLDevice> gpu, int scale = 1, bool portrait=false) {
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:(portrait?height:width)*scale height:(portrait?width:height)*scale mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget;
    desc.storageMode = MTLStorageModeShared;
    pass.colorAttachments[0].resolveTexture = [gpu newTextureWithDescriptor:desc];
    desc.textureType = MTLTextureType2DMultisample;
    desc.sampleCount = samples;
    desc.storageMode = MTLStorageModePrivate;
    pass.colorAttachments[0].texture = [gpu newTextureWithDescriptor:desc];
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    desc.pixelFormat = MTLPixelFormatDepth32Float;
    desc.storageMode = MTLStorageModePrivate;
    pass.depthAttachment.texture = [gpu newTextureWithDescriptor:desc];
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 1;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    if (!pass.depthAttachment.texture || !pass.colorAttachments[0].texture ||
        !pass.colorAttachments[0].resolveTexture) fail(@"Texture allocation failed");
    return pass;
}

static void benchmark(Scene& scene, MTLRenderPassDescriptor *pass) {
    constexpr int frames = 360;
    for (bool enabled : {false,true}) {
        scene.cull = enabled;
        for (int i=0; i<30; ++i) [scene.draw(pass,nil,0) waitUntilCompleted];
        vector<id<MTLCommandBuffer>> commands;
        commands.reserve(frames);
        size_t submitted = 0;
        auto start = chrono::steady_clock::now();
        for (int i=0; i<frames; ++i) {
            commands.push_back(scene.draw(pass,nil,tau*i/frames));
            submitted += scene.visible;
        }
        [commands.back() waitUntilCompleted];
        double seconds = chrono::duration<double>(chrono::steady_clock::now()-start).count();
        vector<double> times;
        for (auto cmd : commands) times.push_back(1000*(cmd.GPUEndTime-cmd.GPUStartTime));
        sort(times.begin(),times.end());
        if (scene.city || scene.photo || !scene.showGrid) {
            fprintf(stderr,"Scene %s  1920x1080  %.1f fps  GPU median %.3f ms  p95 %.3f ms\n",
                    scene.photo ? "projection" : scene.buildings ? "RT" : "raster",frames/seconds,times[frames/2],times[frames*95/100]);
            break;
        }
        fprintf(stderr,"%s  1920x1080  %zu columns/frame  %.1f fps  GPU median %.3f ms  p95 %.3f ms\n",
                enabled ? "culled" : "full  ",submitted/frames,frames/seconds,times[frames/2],times[frames*95/100]);
    }
}

// Fixed timestamps keep every frame even when the encoder applies back pressure.
static void renderFrames(Scene& scene, MTLRenderPassDescriptor *pass, int frames, bool smooth) {
    if (isatty(fileno(stdout))) fail(@"Pipe --frames to ffmpeg or use ./export.sh");
    auto texture = pass.colorAttachments[0].resolveTexture;
    auto w = texture.width, h = texture.height;
    vector<uint8_t> pixels(w*h*4);
    Shutter shutter(pixels.size(),smooth);
    for (int i=0; i<frames; ++i) @autoreleasepool {
        for (int j=0; j<shutter.count; ++j) @autoreleasepool {
            auto cmd = scene.draw(pass,nil,shutter.timeAt(i,frames,j),uint2{uint(j),uint(shutter.count)});
            [cmd waitUntilCompleted];
            if (cmd.error) fail(cmd.error.localizedDescription);
            [texture getBytes:pixels.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
            shutter.collect(pixels,j);
        }
        if (fwrite(pixels.data(),1,pixels.size(),stdout) != pixels.size()) fail(@"Frame output failed");
    }
}

@interface Viewer : MTKView <MTKViewDelegate, NSWindowDelegate>
@property(nonatomic,assign) Scene *scene;
@end

@implementation Viewer {
    double _last, _sample;
    float _time;
    int _frames;
    BOOL _frozen;
}
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)windowShouldClose:(NSWindow *)sender { [NSApp terminate:nil]; return YES; }
- (void)mouseDragged:(NSEvent *)e {
    if (_scene->ride) return;
    _scene->yaw -= e.deltaX*0.009f;
    _scene->pitch = std::clamp(_scene->pitch+float(e.deltaY)*0.006f,-1.44f,1.44f);
}
- (void)scrollWheel:(NSEvent *)e {
    if (_scene->ride) return;
    _scene->distance = std::clamp(_scene->distance*expf(-e.scrollingDeltaY*0.015f),_scene->city ? 0.3f : 3.f,32.f);
}
- (void)keyUp:(NSEvent *)e {
    _scene->hold(e.charactersIgnoringModifiers.lowercaseString.UTF8String,false);
}
- (void)windowDidResignKey:(NSNotification *)notification { _scene->held = 0; }
- (void)keyDown:(NSEvent *)e {
    NSString *key = e.charactersIgnoringModifiers.lowercaseString;
    if (_scene->hold(key.UTF8String,true)) return;
    if ([key isEqualToString:@" "]) { if (!e.isARepeat) _frozen = !_frozen; }
    else if ([key isEqualToString:@"g"] && !_scene->city) _scene->showGrid = !_scene->showGrid;
    else if ([key isEqualToString:@"r"]) {
        _time = 0;
        _scene->resetCamera();
    } else if (e.keyCode == 53) [NSApp terminate:nil];
    else [super keyDown:e];
}
- (void)mtkView:(MTKView *)view drawableSizeWillChange:(CGSize)size {}
- (void)drawInMTKView:(MTKView *)view {
    auto pass = view.currentRenderPassDescriptor;
    auto drawable = view.currentDrawable;
    if (!pass || !drawable) return;
    double now = NSProcessInfo.processInfo.systemUptime;
    if (!_last) _sample = _last = now;
    float dt = std::min(0.1,now-_last);
    _scene->navigate(dt,_time);
    if (!_frozen && !_scene->flying) _time += dt*tau/_scene->seconds();
    _last = now;
    _scene->draw(pass,drawable,_time);
    ++_frames;
    if (now-_sample >= 0.5) {
        NSString *detail = _scene->ride ? @"Midtown • Coaster" :
            _scene->flying ? @"Midtown • Free flight" :
            _scene->sunset ? @"Midtown • Sunset orbit" : _scene->photo ? @"Midtown • Golden hour" : _scene->city ? @"Midtown Manhattan" :
            [NSString stringWithFormat:@"%zu columns",_scene->visible];
        self.window.title = [NSString stringWithFormat:@"paibot-renderer   •   %.1f fps   •   %.0f × %.0f   •   %@",
                             _frames/(now-_sample),view.drawableSize.width,view.drawableSize.height,detail];
        _frames = 0;
        _sample = now;
    }
}
@end

static void preview(Scene& scene, bool smoke) {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    NSRect size = NSMakeRect(0,0,960,540);
    auto window = [[NSWindow alloc] initWithContentRect:size
                      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
                        backing:NSBackingStoreBuffered defer:NO];
    Viewer *view = [[Viewer alloc] initWithFrame:size device:scene.gpu];
    view.scene = &scene;
    view.colorPixelFormat = format;
    view.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
    view.sampleCount = samples;
    view.preferredFramesPerSecond = window.screen.maximumFramesPerSecond;
    if (smoke) {
        view.autoResizeDrawable = NO;
        view.drawableSize = CGSizeMake(width,height);
    }
    view.delegate = view;
    window.contentView = view;
    window.delegate = view;
    window.title = @"paibot-renderer";
    [window center];
    [window makeFirstResponder:view];
    [window makeKeyAndOrderFront:nil];
    [NSApp activate];
    if (smoke) {
        [NSTimer scheduledTimerWithTimeInterval:3 repeats:NO block:^(NSTimer *) {
            fprintf(stderr,"%s\n",window.title.UTF8String);
            [NSApp terminate:nil];
        }];
    }
    [NSApp run];
}

static int integerArgument(const char *value, NSString *option) {
    int number = 0;
    const char *end = value+strlen(value);
    auto parsed = std::from_chars(value,end,number);
    if (parsed.ec!=std::errc{} || parsed.ptr!=end || value[0]=='-')
        fail([NSString stringWithFormat:@"Expected a non-negative integer for %@",option]);
    return number;
}

static float shareArgument(const char *value, NSString *option) {
    char *end = nullptr;
    float number = strtof(value,&end);
    if (!isdigit((unsigned char)value[0]) || *end || !(number>=0 && number<=1))
        fail([NSString stringWithFormat:@"Expected a number from 0 to 1 for %@",option]);
    return number;
}

static float angleArgument(const char *value, NSString *option) {
    char *end = nullptr;
    float number = strtof(value,&end);
    const char *digits = value+(value[0]=='-');
    if (!isdigit((unsigned char)digits[0]) || *end || !(fabsf(number)<=360))
        fail([NSString stringWithFormat:@"Expected degrees from -360 to 360 for %@",option]);
    return number;
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        bool gi = false, island = false;
        bool bench = false, smoke = false, plain = false, nyc = false, rt = false, photo = false, golden = false, coaster = false;
        bool highQuality = false, hasStart = false, hasSamples = false, hasPart = false, hasTurn = false;
        int frames = 0, start = 0, sampleCount = 32;
        float low = 0, high = 1, turn = 0;
        bool smooth = false, portrait = false, lensShot = false;
        int scale = 1;
        NSString *obj = nil;
        for (int i=1; i<argc; ++i) {
            NSString *arg = @(argv[i]);
            if ([arg isEqualToString:@"--hq"]) highQuality = true;
            else if ([arg isEqualToString:@"--nocturne"]) lensShot = true;
            else if ([arg isEqualToString:@"--bench"]) bench = true;
            else if ([arg isEqualToString:@"--smoke"]) smoke = true;
            else if ([arg isEqualToString:@"--plain"]) plain = true;
            else if ([arg isEqualToString:@"--nyc"]) nyc = true;
            else if ([arg isEqualToString:@"--photo"]) golden = true;
            else if ([arg isEqualToString:@"--liberty"]) island = true;
            else if ([arg isEqualToString:@"--coaster"]) coaster = true;
            else if ([arg isEqualToString:@"--dolly"]) photo = true;
            else if ([arg isEqualToString:@"--rt"]) rt = true;
            else if ([arg isEqualToString:@"--gi"]) { rt = true; gi = true; }
            else if ([arg isEqualToString:@"--portrait"]) portrait=true;
            else if ([arg isEqualToString:@"--smooth"]) smooth = true;
            else if ([arg isEqualToString:@"--4k"]) scale = 2;
            else if ([arg isEqualToString:@"--samples"] && i+1<argc) {
                hasSamples = true;
                sampleCount = integerArgument(argv[++i],arg);
                if (sampleCount<2 || sampleCount>1024 || sampleCount%2)
                    fail(@"--samples must be even and between 2 and 1024");
            } else if ([arg isEqualToString:@"--start"] && i+1<argc) {
                hasStart = true;
                start = integerArgument(argv[++i],arg);
            } else if ([arg isEqualToString:@"--part"] && i+2<argc) {
                hasPart = true;
                low = shareArgument(argv[++i],arg);
                high = shareArgument(argv[++i],arg);
                if (high-low<0.0499f) fail(@"--part needs LOW and HIGH at least 0.05 apart");
            } else if ([arg isEqualToString:@"--turn"] && i+1<argc) {
                hasTurn = true;
                turn = angleArgument(argv[++i],arg);
            } else if ([arg isEqualToString:@"--frames"] && i+1<argc) {
                frames = integerArgument(argv[++i],arg);
                if (frames <= 0) fail(@"Expected a positive frame count");
            } else if (![arg hasPrefix:@"--"] &&
                       ([arg.pathExtension.lowercaseString isEqualToString:@"glb"] ||
                        [arg.pathExtension.lowercaseString isEqualToString:@"obj"])) {
                if (obj) fail(@"Choose a single model");
                obj = arg;
            } else {
                fail(@"Usage: ./paibot-renderer [model.glb | model.obj | --nyc | --photo | --coaster | --liberty | --dolly | --nocturne] "
                     "[--rt | --gi] [--plain] [--bench | --frames N [--4k] [--portrait] [--smooth] | --smoke]\n"
                     "       ./paibot-renderer --hq --frames N [model.glb | model.obj] [--portrait] [--4k] [--samples S] [--start K] [--part LOW HIGH] [--turn DEGREES]");
            }
        }
        if (!highQuality && (hasSamples || hasStart || hasPart || hasTurn)) fail(@"--samples, --start, --part and --turn require --hq");
        if (highQuality) {
            if (!frames || bench || smoke || plain || nyc || golden || coaster || island || photo || rt || lensShot || smooth)
                fail(@"Use --hq --frames N [model.glb | model.obj] [--portrait] [--4k] [--samples S] [--start K] [--part LOW HIGH] [--turn DEGREES]");
            if (start>=frames) fail(@"--start must be less than --frames");
        }
        auto gpu = MTLCreateSystemDefaultDevice();
        if (!gpu) fail(@"Metal GPU unavailable");
        fprintf(stderr,"%s\n",gpu.name.UTF8String);
        if (highQuality) {
            try {
                Materials materials;
                auto geometry = readModel(obj,&materials);
                NSString *dir = NSProcessInfo.processInfo.arguments.firstObject.stringByDeletingLastPathComponent;
                int w = width*scale, h = height*scale;
                if (portrait) std::swap(w,h);
                hq::render(gpu,geometry,materials,dir,hq::Options{w,h,frames,start,sampleCount,low,high,turn});
            } catch (const std::exception& e) { fail(@(e.what())); }
            return 0;
        }
        if (lensShot) {
            if (!frames || bench || smoke || plain || nyc || golden || coaster || island || photo || rt || obj)
                fail(@"Use --nocturne --frames N [--portrait] [--4k] [--smooth]");
            nocturne::render(gpu,scale,frames,smooth,portrait);
            return 0;
        }
        if (int(nyc)+int(golden)+int(coaster)+int(island)+int(photo)+int(obj!=nil)>1)
            fail(@"Choose one of --nyc, --photo, --coaster, --dolly or model.obj");
        coaster |= island;
        if (gi && !(golden || coaster)) fail(@"--gi needs --photo or --coaster");
        if (rt && !(nyc || golden || coaster)) fail(@"--rt needs a 3D city");
        if (portrait && (!frames || bench)) fail(@"Use --portrait with --frames");
        if (smooth && (!frames || bench)) fail(@"Use --smooth with --frames");
        if (scale==2 && (!frames || bench)) fail(@"Use --4k with --frames");
        if (rt && !gpu.supportsRaytracingFromRender) fail(@"Ray tracing unavailable on this GPU");
        Scene scene(gpu,obj,nyc,rt,photo,golden || coaster,coaster,gi,island);
        scene.showGrid = !plain && !obj && !scene.city && !scene.photo;
        if (bench) benchmark(scene,offscreen(gpu));
        else if (frames) renderFrames(scene,offscreen(gpu,scale,portrait),frames,smooth);
        else preview(scene,smoke);
    }
    return 0;
}
