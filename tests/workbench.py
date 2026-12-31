import bpy, math, os, time
from mathutils import Vector
from pathlib import Path
s=time.perf_counter
begin=s()
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=str(Path('liberty.glb').resolve()))
bpy.context.view_layer.update()
meshes=[o for o in bpy.context.scene.objects if o.type=='MESH']
pts=[o.matrix_world@Vector(p) for o in meshes for p in o.bound_box]
lo=Vector(min(p[i] for p in pts) for i in range(3))
hi=Vector(max(p[i] for p in pts) for i in range(3))
target=(lo+hi)*.5
scale=max(hi-lo)/3
scene=bpy.context.scene
scene.render.engine='BLENDER_WORKBENCH'
scene.display.render_aa='OFF'
scene.display.shading.light='STUDIO'
scene.display.shading.color_type='SINGLE'
scene.display.shading.show_cavity=False
scene.display.shading.show_shadows=False
scene.render.resolution_x=1920
scene.render.resolution_y=1080
scene.render.resolution_percentage=100
scene.render.use_file_extension=True
scene.render.image_settings.file_format='PNG'
bpy.ops.object.camera_add()
cam=bpy.context.object
scene.camera=cam
cam.data.sensor_fit='VERTICAL'
cam.data.sensor_height=24
cam.data.lens=27.0
cam.data.clip_start=0.08*scale
cam.data.clip_end=90*scale
def pose(i,n):
    phase=math.tau*i/n
    ang=phase*2
    pitch=.34+.17*math.sin(phase)
    d=Vector((math.cos(pitch)*math.sin(ang),-math.cos(pitch)*math.cos(ang),math.sin(pitch)))
    cam.location=target+d*scale*6.3
    cam.rotation_euler=(-d).to_track_quat('-Z','Y').to_euler()
    bpy.context.view_layer.update()
pose(0,120)
imported=s()
bpy.ops.render.render(write_still=False)
warmed=s()
bpy.data.images["Render Result"].save_render(filepath=str(Path("checkBench.png").resolve()))
print("BLENDER_METRICS",bpy.app.version_string,len(meshes),sum(len(m.data.polygons) for m in meshes),imported-begin,warmed-imported,flush=True)
for repeat in range(3):
    t=s()
    for i in range(120):
        pose(i,120)
        bpy.ops.render.render(write_still=False)
    print("BENCH_WORKBENCH",repeat,s()-t,flush=True)
