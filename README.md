# paibot-renderer

A C++17 renderer for static meshes and scripted POV rides. Run a live preview or pipe deterministic BGRA frames to FFmpeg. The core shares camera paths, mesh construction and lighting code between macOS and Linux.

## Build and run

Run commands in this directory. Keep the shader files beside the executable. The built-in knot and your own models work with the source package alone.

### macOS • Metal

Install Xcode Command Line Tools, then run

```sh
make
./paibot-renderer
./paibot-renderer model.glb
```

The Objective-C++ backend uses Metal, MetalKit and Model I/O. On compatible Macs use `--rt` for city shadows and reflections, or `--gi` for the additional diffuse lighting bake in the sunset scenes. `--4k` doubles each output dimension during export.

### NOCTURNE • macOS / Metal

A ten-second camera-lens study. Render from the project root, with no city assets. A Metal compute kernel traces the glass interfaces and animates the iris. Portrait gets its own camera framing. The exporter writes silent video.

```sh
bash export.sh nocturne.mp4 --nocturne
bash export.sh nocturne-portrait.mp4 --nocturne --portrait --4k --smooth
```

See [NOCTURNE](Optics-Nocturne/README.md) for shot timing and sample counts.

### Linux • SDL2 and OpenGL

```sh
sudo apt install build-essential libsdl2-dev libgl1-mesa-dev libglm-dev libtinyobjloader-dev
make
./paibot-renderer
```

For the optional NVIDIA path, install the CUDA toolkit and choose a GPU architecture supported by your toolkit and hardware. With the city assets present, an example for SM 86 is

```sh
make cuda CUDAFLAGS=-arch=sm_86
./paibot-renderer-cuda --coaster --cuda
```

CUDA builds visibility maps for shadows and rooftops during scene setup. The final image uses OpenGL. Without `--cuda` the CPU builds these maps. Linux uses raster lighting. Metal ray tracing and the GI bake are Mac features.

## Blender workflow

Export a static triangle mesh as a self-contained glTF 2.0 binary (.glb), apply modifiers and bake any deformations. The loader reads mesh positions, normals, triangle indices and node transforms from the active scene. It computes missing normals and fits the model to an orbit camera. Use standard uncompressed data. Material textures, animation, cameras, skins, morph targets and required extensions are outside this importer. OBJ meshes are also supported.

```sh
./paibot-renderer model.glb --bench
bash export.sh orbit.mp4 model.glb
bash export.sh vertical.mp4 model.glb --portrait
```

FFmpeg with libx264 writes silent MP4 at 60 fps. `--frames N` sends N evenly spaced frames of one camera cycle to stdout at 1920×1080 or 1080×1920 with `--portrait`. Add `--smooth` for temporal supersampling. Use a fresh output filename. Movie sound, titles and color finishing are separate post-production steps.

## Optional New York demo

Extract the separate local demo pack beside the executable. See [data credits](docs/ASSETS.md). The city and harbor are artistic approximations. Routes are fictional.

| Scene | Camera | Duration |
| --- | --- | --- |
| --coaster | Midtown ride | 48 s |
| --liberty | Liberty Island ride | 24 s |
| --photo | Sunset orbit | 24 s |
| --nyc | City | 10 s |
| --dolly | Projected view | 10 s |

```sh
bash export.sh midtown.mp4 --coaster --portrait --smooth
bash export.sh liberty.mp4 --liberty --smooth
```

## Tests and benchmarks

```sh
make
./paibot-renderer --frames 1 > frame.bgra
wc -c frame.bgra
```

One 1080p frame has 8,294,400 bytes. For a Blender Workbench comparison, see [performance](docs/PERFORMANCE.md).

## License

Project code uses the MIT license. The bundled cgltf header retains its MIT notice. Scene data and external models have separate terms in [ASSETS.md](docs/ASSETS.md).
