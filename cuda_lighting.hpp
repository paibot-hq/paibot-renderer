#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace scene {
// A packed ABI independent of GLM, SIMD and the CUDA built-in vector types.
struct LightPoint { float x,y,z,finish; };
std::vector<float> cudaHeights(const std::vector<LightPoint>& points,
                              const std::vector<uint32_t>& triangles,
                              int side,bool overhead);
}
