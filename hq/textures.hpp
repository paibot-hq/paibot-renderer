#pragma once
#import <Accelerate/Accelerate.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#include "../gltf.hpp"
#include <map>
#include <vector>

// The images of a GLB as mipmapped Metal textures.
namespace hq {
constexpr int maxTextures = 96;  // with maps[] in hq.metal

// Keep these structs in step with hq.metal.
struct MapUse {
    int image, set, wrap;
    float strength;
    simd::float4 turn;   // two rows
    simd::float2 shift;
};
struct SurfaceMaps {
    MapUse base, rough, normal, emission;
    float alpha, cutoff;
    int alphaMode, plain;
};

class Textures {
    enum Kind { color, data, normals };
    struct Job { int image; Kind kind; id<MTLTexture> texture; const char *problem; };
    std::vector<Job> jobs;
    std::map<std::pair<int,int>,int> known;

    int request(const scene::Map& map, Kind kind) {
        if (map.image<0) return -1;
        auto [entry,added] = known.insert({{map.image,kind},int(jobs.size())});
        if (added) jobs.push_back({map.image,kind,nil,nullptr});
        return entry->second;
    }

    MapUse use(const scene::Map& map, Kind kind) {
        float c = cosf(map.turn), s = sinf(map.turn);
        return {request(map,kind),map.set,map.wrapU*3+map.wrapV,map.strength,
                {c*map.scale.x,s*map.scale.y,-s*map.scale.x,c*map.scale.y},{map.shift.x,map.shift.y}};
    }

    // Stored values as they are: glTF ignores embedded profiles, and roughness
    // and normals are not colours at all.
    static const char *decode(id<MTLDevice> gpu, const std::vector<unsigned char>& file, Job& job) {
        auto bytes = [NSData dataWithBytesNoCopy:const_cast<unsigned char*>(file.data()) length:file.size() freeWhenDone:NO];
        auto source = CGImageSourceCreateWithData((__bridge CFDataRef)bytes,nullptr);
        if (!source) return "cannot decode an image; use PNG or JPEG";
        CGImageRef image = CGImageSourceCreateImageAtIndex(source,0,nullptr);
        CFRelease(source);
        if (!image) return "cannot decode an image; use PNG or JPEG";
        auto space = CGImageGetColorSpace(image);
        auto model = CGColorSpaceGetModel(space);
        if (model==kCGColorSpaceModelIndexed) model = CGColorSpaceGetModel(space = CGColorSpaceGetBaseColorSpace(space));
        bool gray = model==kCGColorSpaceModelMonochrome;
        size_t width = CGImageGetWidth(image), height = CGImageGetHeight(image);
        const char *problem = nullptr;
        if (!gray && model!=kCGColorSpaceModelRGB) problem = "an image is neither RGB nor grey";
        if (width>16384 || height>16384) problem = "an image is larger than 16384 pixels";
        // The same colour space on both sides leaves the numbers alone.
        std::vector<unsigned char> pixels, single;
        if (!problem) {
            pixels.resize(width*height*4);
            vImage_CGImageFormat format{};
            format.bitsPerComponent = 8;
            format.colorSpace = space;
            format.renderingIntent = kCGRenderingIntentDefault;
            if (gray) {
                single.resize(width*height*2);
                format.bitsPerPixel = 16;
                format.bitmapInfo = kCGImageAlphaLast;
            } else {
                format.bitsPerPixel = 32;
                format.bitmapInfo = kCGImageAlphaLast|kCGBitmapByteOrder32Big;
            }
            vImage_Buffer out = {gray ? single.data() : pixels.data(),height,width,gray ? width*2 : width*4};
            if (vImageBuffer_InitWithCGImage(&out,&format,nullptr,image,kvImageNoAllocate)!=kvImageNoError)
                problem = "cannot convert an image";
            for (size_t k=0;k<single.size();k+=2) {
                auto p = &pixels[k*2];
                p[0] = p[1] = p[2] = single[k];
                p[3] = single[k+1];
            }
        }
        CGImageRelease(image);
        if (problem) return problem;
        if (job.kind==normals) for (size_t k=0;k<pixels.size();k+=4) {
            // Unit length, so that a shorter average tells how much a mip level has smoothed away.
            simd::float3 n = {pixels[k]/127.5f-1,pixels[k+1]/127.5f-1,pixels[k+2]/127.5f-1};
            float size = simd::length(n);
            n = size>1e-3f ? n/size : simd::float3{0,0,1};
            for (int j=0;j<3;++j) pixels[k+j] = (unsigned char)(n[j]*127.5f+128.f);
        }
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:job.kind==color ? MTLPixelFormatRGBA8Unorm_sRGB : MTLPixelFormatRGBA8Unorm
                                                                      width:width height:height mipmapped:YES];
        desc.usage = MTLTextureUsageShaderRead;
        desc.storageMode = MTLStorageModeShared;
        job.texture = [gpu newTextureWithDescriptor:desc];
        if (!job.texture) return "not enough memory for the images";
        [job.texture replaceRegion:MTLRegionMake2D(0,0,width,height) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:width*4];
        return nullptr;
    }

public:
    std::vector<SurfaceMaps> surfaces;
    std::vector<id<MTLTexture>> list;
    std::vector<id<MTLSamplerState>> samplers;  // wrapU*3+wrapV
    size_t bytes = 0;

    void load(id<MTLDevice> gpu, id<MTLCommandQueue> queue, const scene::Materials& materials) {
        for (auto& m : materials.list) {
            SurfaceMaps s = {use(m.baseMap,color),use(m.roughMap,data),use(m.normalMap,normals),use(m.emissionMap,color),
                             m.alpha,m.cutoff,m.alphaMode,0};
            surfaces.push_back(s);
        }
        if (jobs.size()>maxTextures) fail([NSString stringWithFormat:@"GLB: more than %d images",maxTextures]);
        auto work = jobs.data();
        auto files = &materials.images;
        // A few at a time: an 8K image takes 256 MB while it is unpacked.
        for (size_t first=0;first<jobs.size();first+=4)
            dispatch_apply(std::min<size_t>(4,jobs.size()-first),dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^(size_t k) {
                @autoreleasepool { work[first+k].problem = decode(gpu,(*files)[work[first+k].image],work[first+k]); }
            });
        for (auto& job : jobs) {
            if (job.problem) fail([NSString stringWithFormat:@"GLB: image %d: %s",job.image,job.problem]);
            list.push_back(job.texture);
            bytes += job.texture.allocatedSize;
            if (job.texture.mipmapLevelCount<2) continue;
            auto cmd = [queue commandBuffer];
            auto enc = [cmd blitCommandEncoder];
            [enc generateMipmapsForTexture:job.texture];
            [enc endEncoding];
            finish(submit(cmd),@"mipmaps");
        }
        for (int k=0;k<9;++k) {
            auto mode = [](int wrap) {
                return wrap==scene::Map::clamp ? MTLSamplerAddressModeClampToEdge :
                       wrap==scene::Map::mirror ? MTLSamplerAddressModeMirrorRepeat : MTLSamplerAddressModeRepeat;
            };
            auto desc = [MTLSamplerDescriptor new];
            desc.minFilter = desc.magFilter = MTLSamplerMinMagFilterLinear;
            desc.mipFilter = MTLSamplerMipFilterLinear;
            desc.maxAnisotropy = 8;
            desc.sAddressMode = mode(k/3);
            desc.tAddressMode = mode(k%3);
            samplers.push_back([gpu newSamplerStateWithDescriptor:desc]);
        }
    }
};
} // namespace hq
