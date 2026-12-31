# Orbit benchmark

Apple M2 Pro, 1920 × 1080, 120 poses in each of three runs. Both renderers import the same Statue Of Liberty Bronze Model GLB. No FFmpeg or image files in the timed loop.

| Path | Run times (seconds) | Median |
| --- | --- | --- |
| Metal raster, 4× MSAA | 0.64, 0.63, 0.62 | 0.63 s |
| Blender Workbench, AA off | 1.088, 1.069, 1.065 | 1.069 s |

Metal includes process startup, import, GPU readback and raw output redirected to /dev/null. Blender runs in an already open background process after import and a warm-up frame, including camera updates and the Python render operator. Shading, sample counts and camera framing can differ. The Workbench loop took about 1.7× as long in this test. The result applies to this static mesh preview. The city ride, ray tracing, GI and Cycles need separate measurements.

## Reproduce

Place the model credited in ASSETS.md at liberty.glb in the project root. Run from that directory on macOS.

```sh
make
for i in 1 2 3; do
    /usr/bin/time -p ./paibot-renderer --plain liberty.glb --frames 120 > /dev/null
done
/Applications/Blender.app/Contents/MacOS/Blender --background --factory-startup -noaudio --python-exit-code 1 --python tests/workbench.py
```

The script also saves a single check frame before timing. Use --bench separately for GPU timing. Startup and pixel transfer are excluded from that counter.
