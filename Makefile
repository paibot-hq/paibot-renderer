ifeq ($(shell uname -s),Linux)
paibot-renderer: linux.cpp scene.hpp gltf.hpp liberty.hpp vendor/cgltf.h coaster.hpp train.hpp city.hpp empire.hpp projection.hpp shaders.glsl city.shader
	$(CXX) -std=c++17 -O3 -Wall -Wextra linux.cpp -lSDL2 -lGL -ltinyobjloader -o $@

# Only this file is compiled with nvcc. SDL/OpenGL retain the same display path.
NVCC ?= nvcc
CUDAFLAGS ?= -arch=sm_75
cuda: paibot-renderer-cuda

cuda_lighting.o: cuda_lighting.cu cuda_lighting.hpp
	$(NVCC) -std=c++17 -O3 $(CUDAFLAGS) -c $< -o $@

linux-cuda.o: linux.cpp cuda_lighting.hpp $(wildcard *.hpp) vendor/cgltf.h
	$(CXX) -std=c++17 -O3 -Wall -Wextra -DPAIBOT_CUDA -c $< -o $@

paibot-renderer-cuda: linux-cuda.o cuda_lighting.o
	$(NVCC) $(CUDAFLAGS) $^ -lSDL2 -lGL -ltinyobjloader -o $@
else
CXX = /usr/bin/clang++
FRAMEWORKS = -framework Cocoa -framework Metal -framework MetalKit -framework ModelIO -framework CoreText -framework ImageIO -framework Accelerate

paibot-renderer: main.mm gpu_wait.hpp hq/hq.hpp hq/textures.hpp hq/hq.metal Optics-Nocturne/optics.hpp Optics-Nocturne/optics.metal scene.hpp gltf.hpp liberty.hpp vendor/cgltf.h coaster.hpp train.hpp city.hpp empire.hpp projection.hpp shaders.metal city.shader
	$(CXX) -std=c++17 -O3 -fobjc-arc -Wall -Wextra main.mm $(FRAMEWORKS) -o $@
endif

run: paibot-renderer
	./paibot-renderer

bench: paibot-renderer
	./paibot-renderer --bench

.PHONY: run bench

clean:
	rm -f paibot-renderer paibot-renderer-cuda linux-cuda.o cuda_lighting.o
.PHONY: clean cuda
