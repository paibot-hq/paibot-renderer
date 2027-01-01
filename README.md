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

### Offline path tracing • macOS / Metal

`--hq` requires a Mac with Metal ray tracing support. Render the built-in knot or supply one GLB or OBJ model. GLB materials use the numeric factors and embedded PNG or JPEG images for base color, metalness, roughness, normals and emission. Clearcoat uses its factors only.

```sh
bash export.sh knot.mp4 --hq
bash export.sh model.mp4 --hq model.glb --samples 64 --frames 240 --portrait --4k
./paibot-renderer --hq --frames 600 --start 120 > tail.bgra
```

The subject stands on wet concrete under a low evening sun, and the camera takes ten seconds for one slow oval around it. Light is path traced with up to seven bounces, filtered and graded. The same command always gives the same bytes on the same Mac.

Images may use either of two sets of texture coordinates, any wrap mode and `KHR_texture_transform`. Alpha masks cut holes, and blended surfaces let light through without refraction. Occlusion images are ignored because the path tracer finds those shadows itself. Four 8K images take about 1.5 GB of GPU memory.

The renderer requires `--frames N`. The exporter defaults to 600 frames (10 seconds at 60 fps). `--samples S` sets samples per pixel (default 32, even values from 2 to 1024). `--start K` begins at zero-based frame K and writes through frame N−1, keeping the original timing. `--part LOW HIGH` moves in on a part of the subject's height, from 0 at the ground to 1 at the top: `--part 0.6 1 --portrait` shows the upper body of a statue. The sides may then be cut, and the focus moves to the front of that part. `--turn DEGREES` turns the subject around its vertical axis, counter-clockwise from above (−360 to 360). At 0 the camera sees a model that faces +Z from about 29° to its left; `--turn 29` makes it face the camera.

On a GPU timeout or error, the renderer prints `hq: resume at frame K` to stderr and exits with code 3. The exporter restarts at K and keeps the same FFmpeg process open. Three consecutive failures at the same frame, a missing or invalid resume index, or any other renderer error leave the export incomplete.

### City path tracing • macOS / Metal and Linux / CUDA

`--city-hq` draws a prepared city file with cameras, a ride car and moving traffic. Materials, sky, bounces and random numbers are written once in `city-hq/trace.h` and shared by Metal, CUDA and a slow processor version used for checks. City files are not part of this repository. Open Image Denoise 2 is needed; give its library with `--oidn` if it is not found.

```sh
bash export.sh ride.mp4 --city-hq scene.dmp --cameras cameras.bin --cars cars.npy --exposure exposure.npy --frames 1800 --start 600
bash export.sh ride.mp4 --city-hq film.txt --frames 1800
make city-hq city-hq-cpu && bash tests/city_hq.sh ./paibot-city-hq /tmp/city-hq-test
```

Finished pictures are kept in `ride.mp4.frames`. Run the same command again to continue. Each line of a film list holds the first frame, the samples, and the scene, camera, car and exposure files (`-` for none).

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

One 1080p frame has 8,294,400 bytes. On a Mac, these cover the `--hq` options, the export restart and GLB materials and images:

```sh
bash tests/hq_options.sh
bash tests/export_resume.sh
clang++ -std=c++17 tests/glb_materials.cpp -o /tmp/glb_materials && /tmp/glb_materials
python3 tests/hq_textures.py   # needs numpy
```

For a Blender Workbench comparison, see [performance](docs/PERFORMANCE.md).

## License

Project code uses the MIT license. The bundled cgltf header retains its MIT notice. Scene data and external models have separate terms in [ASSETS.md](docs/ASSETS.md).
