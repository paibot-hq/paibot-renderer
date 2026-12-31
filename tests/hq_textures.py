#!/usr/bin/env python3
"""Checks how --hq reads the images of a GLB (macOS, needs numpy).

Each check renders two files that must show the same thing by different means,
or one file with a colour that is known in advance."""
import json, math, os, struct, subprocess, sys, tempfile, zlib
import numpy as np

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 1920, 1080


def png(pixels, gamma=False):
    """8 or 16 bit, grey, RGB or RGBA."""
    a = np.asarray(pixels)
    a = a[:, :, None] if a.ndim == 2 else a
    depth = 8*a.dtype.itemsize
    kind = {1: 0, 2: 4, 3: 2, 4: 6}[a.shape[2]]
    raw = a.astype(a.dtype.newbyteorder('>')).tobytes()
    stride = len(raw)//a.shape[0]
    rows = b''.join(b'\0'+raw[k*stride:(k+1)*stride] for k in range(a.shape[0]))
    chunk = lambda t, d: struct.pack('>I', len(d))+t+d+struct.pack('>I', zlib.crc32(t+d))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', struct.pack('>IIBBBBB', a.shape[1], a.shape[0], depth, kind, 0, 0, 0))
            + (chunk(b'gAMA', struct.pack('>I', 100000)) if gamma else b'')
            + chunk(b'IDAT', zlib.compress(rows, 1))+chunk(b'IEND', b''))


def glb(path, meshes, materials, images=(), samplers=({},), textures=None, required=()):
    """meshes: dicts with position, normal, index, material and optional uv0, uv1, tangent."""
    blob, views, accessors, primitives = b'', [], [], []

    def view(data):
        nonlocal blob
        blob += b'\0'*(-len(blob) % 4)
        views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(data)))
        blob += data
        return len(views)-1

    def accessor(a, kind):
        a = np.asarray(a, np.uint32 if kind == 'SCALAR' else np.float32)
        d = dict(bufferView=view(a.tobytes()), componentType=5125 if kind == 'SCALAR' else 5126, count=len(a), type=kind)
        if kind == 'VEC3':
            d.update(min=a.min(0).tolist(), max=a.max(0).tolist())
        accessors.append(d)
        return len(accessors)-1

    for m in meshes:
        at = dict(POSITION=accessor(m['position'], 'VEC3'), NORMAL=accessor(m['normal'], 'VEC3'))
        for key, name, kind in (('uv0', 'TEXCOORD_0', 'VEC2'), ('uv1', 'TEXCOORD_1', 'VEC2'), ('tangent', 'TANGENT', 'VEC4')):
            if key in m:
                at[name] = accessor(m[key], kind)
        primitives.append(dict(attributes=at, indices=accessor(np.ravel(m['index']), 'SCALAR'), material=m['material']))
    doc = dict(asset=dict(version='2.0'), scene=0, scenes=[dict(nodes=[0])], nodes=[dict(mesh=0)],
               meshes=[dict(primitives=primitives)], materials=materials)
    if images:
        doc['images'] = [dict(bufferView=view(d), mimeType='image/jpeg' if d[:2] == b'\xff\xd8' else 'image/png') for d in images]
        doc['samplers'] = list(samplers)
        doc['textures'] = textures or [dict(source=k, sampler=0) for k in range(len(images))]
    if required:
        doc['extensionsUsed'] = doc['extensionsRequired'] = list(required)
    doc.update(buffers=[dict(byteLength=len(blob))], bufferViews=views, accessors=accessors)
    head = json.dumps(doc).encode()
    head += b' '*(-len(head) % 4)
    blob += b'\0'*(-len(blob) % 4)
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', 0x46546c67, 2, 28+len(head)+len(blob))+struct.pack('<II', len(head), 0x4e4f534a)
                + head+struct.pack('<II', len(blob), 0x4e4942)+blob)


def board(uv=lambda u, v: (u, v), n=1, material=0, normal=(0, 0, 1), key='uv0', keep=None):
    """An upright square facing +z. u runs right and v runs down, as in the image."""
    s = np.linspace(0, 1, n+1)
    u, v = (a.ravel() for a in np.meshgrid(s, s))
    k = np.arange(n*(n+1)).reshape(n, n+1)[:, :-1].ravel()
    q = np.stack([k, k+n+1, k+n+2, k, k+n+2, k+1], 1)
    if keep is not None:
        q = q[np.repeat(keep, 1).ravel()]
    return {'position': np.stack([2*u-1, 1-2*v, 0*u], 1), 'normal': np.tile(np.float32(normal), (len(u), 1)),
            'index': q, 'material': material, key: np.stack(np.broadcast_arrays(*uv(u, v)), 1)}


def render(path, samples=16):
    p = subprocess.run([root+'/paibot-renderer', '--hq', path, '--frames', '1', '--samples', str(samples)],
                       cwd=root, capture_output=True)
    if p.returncode:
        raise SystemExit(p.stderr.decode())
    return np.frombuffer(p.stdout, np.uint8).reshape(H, W, 4)[:, :, 2::-1].astype(float)


if __name__ == '__main__':
    tmp = tempfile.TemporaryDirectory()
    file = lambda name: os.path.join(tmp.name, name+'.glb')
    failed = 0

    def same(name, a, b, limit=2.0):
        global failed
        d = np.abs(a-b)
        # Averages over 8x8 pixels, because the noise differs.
        d8 = np.abs((a-b).reshape(H//8, 8, W//8, 8, 3).mean((1, 3)))
        ok = d8.max() < limit*4 and d.mean() < limit
        failed += not ok
        print('%s  %-46s mean %.2f, largest block %.2f' % ('ok  ' if ok else 'FAIL', name, d.mean(), d8.max()))

    def differs(name, a, b):
        global failed
        d = np.abs(a-b).mean()
        failed += d < 3
        print('%s  %-46s mean %.2f' % ('ok  ' if d >= 3 else 'FAIL', name+' (must differ)', d))

    # Four coloured quarters with a mark, so that no turn or flip looks the same.
    image = np.zeros((256, 256, 3), np.uint8)
    image[:128, :128], image[:128, 128:], image[128:, :128], image[128:, 128:] = (200, 40, 30), (40, 160, 60), (40, 70, 200), (210, 190, 60)
    image[20:60, 20:110] = 240
    rough = dict(metallicFactor=0, roughnessFactor=.8)
    paint = lambda **k: [dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0, **k), **rough), doubleSided=True)]

    def picture(name, mesh, material, images=(png(image),), **k):
        glb(file(name), mesh if isinstance(mesh, list) else [mesh], material, images, **k)
        return render(file(name))

    plain = picture('plain', board(), paint())
    differs('image flipped', plain, picture('flip', board(lambda u, v: (u, 1-v)), paint()))
    same('TEXCOORD_1', plain, picture('uv1', {**board(lambda u, v: (0*u, 0*v)), 'uv1': board()['uv0']}, paint(texCoord=1)))

    for name in ('png', 'jpeg'):
        path = os.path.join(tmp.name, 'image.'+name)
        if name == 'png':
            open(path, 'wb').write(png(image))
        else:
            subprocess.run(['sips', '-s', 'format', 'jpeg', '-s', 'formatOptions', '100', path[:-4]+'png', '--out', path], check=True, capture_output=True)
            same('JPEG', plain, picture('jpeg', board(), paint(), images=(open(path, 'rb').read(),)), 1)

    move = dict(offset=[.1, 1.2], rotation=.6, scale=[.7, -1.4])
    c, s = math.cos(.6), math.sin(.6)
    same('KHR_texture_transform, required', picture('move', board(), paint(extensions=dict(KHR_texture_transform=move)), required=['KHR_texture_transform']),
         picture('moved', board(lambda u, v: (.1+c*.7*u-s*1.4*v, 1.2-s*.7*u-c*1.4*v)), paint()))

    for mode, wrap in ((33071, lambda x: np.clip(x, 0, 255)), (33648, lambda x: np.where(x % 512 < 256, x % 512, 511-x % 512)), (10497, lambda x: x % 256)):
        k = wrap(np.arange(-256, 512))
        same('wrap %d' % mode, picture('wrap', board(lambda u, v: (3*u-1, 3*v-1)), paint(), samplers=[dict(wrapS=mode, wrapT=mode)]),
             picture('wrapped', board(), paint(), images=(png(image[k][:, k]),)))

    # Values must arrive untouched, whatever the file says about them.
    level = lambda v: (v/255/12.92 if v <= 10 else ((v/255+.055)/1.055)**2.4)
    for v in (60, 188):
        flat = [dict(pbrMetallicRoughness=dict(baseColorFactor=[level(v)]*3+[1], **rough), doubleSided=True)]
        # A second, unused image keeps the same shading path.
        want = picture('want', board(), [dict(flat[0], emissiveTexture=dict(index=0))])
        for name, data in (('RGB', np.full((8, 8, 3), v, np.uint8)), ('grey', np.full((8, 8), v, np.uint8)),
                           ('grey+alpha', np.dstack([np.full((8, 8), v, np.uint8)]*2)), ('RGBA, alpha 40', np.dstack([np.full((8, 8, 3), v, np.uint8), np.full((8, 8), 40, np.uint8)])),
                           ('16 bit', np.full((8, 8, 3), v*257, np.uint16))):
            same('base colour %d, %s' % (v, name), want, picture('level', board(), paint(), images=(png(data),)), 1)
        same('base colour %d, gAMA ignored' % v, want, picture('level', board(), paint(), images=(png(np.full((8, 8, 3), v, np.uint8), True),)), 1)
        orm = np.zeros((8, 8, 3), np.uint8)
        orm[:] = 0, v, 255-v
        for grey in (False, True):
            data = np.full((8, 8), v, np.uint8) if grey else orm
            flat = dict(baseColorFactor=[.6, .3, .1, 1], roughnessFactor=v/255, metallicFactor=(v if grey else 255-v)/255)
            same('roughness %d and metal%s' % (v, ', grey file' if grey else ''),
                 picture('orm0', board(), [dict(pbrMetallicRoughness=flat, emissiveTexture=dict(index=0))], images=(png(data),)),
                 picture('orm1', board(), [dict(pbrMetallicRoughness=dict(baseColorFactor=flat['baseColorFactor'], metallicRoughnessTexture=dict(index=0)))], images=(png(data),)), 1)

    # A tilted normal map against a tilted normal, on plain, turned and mirrored mappings.
    for name, uv, (x, y) in (('upright', lambda u, v: (u, v), (.35, .2)), ('mirrored', lambda u, v: (1-u, v), (-.35, .2)),
                             ('turned', lambda u, v: (v, 1-u), (-.2, .35))):
        # (x, y) is the same lean, (.35, .2) in the world, as the image must store it.
        n = np.float32([x, y, 1])/math.sqrt(x*x+y*y+1)
        tilt = png(np.tile(np.uint8(np.round(n*127.5+127.5)), (8, 8, 1)))
        lean = np.float32([.35, .2, 1])/math.sqrt(.35**2+.2**2+1)
        base = dict(pbrMetallicRoughness=dict(baseColorFactor=[.6]*3+[1], metallicFactor=0, roughnessFactor=.6), emissiveTexture=dict(index=0))
        same('normal map, '+name, picture('lean', board(normal=lean), [base], images=(tilt,)),
             picture('tilt', board(uv, 8), [dict(base, normalTexture=dict(index=0))], images=(tilt,)), 3)
    encode = lambda *n: png(np.tile(np.uint8(np.round(np.float64(n)/np.linalg.norm(n)*127.5+127.5)), (8, 8, 1)))
    half = encode(.6, .3, .8)
    t = np.tile(np.float32([1, 0, 0, 1]), (4, 1))
    maps = [dict(base, normalTexture=dict(index=0, scale=.5))]
    same('given TANGENT and computed one', picture('t0', board(), maps, images=(half,)), picture('t1', {**board(), 'tangent': t}, maps, images=(half,)))
    whole = [dict(base, normalTexture=dict(index=0))]
    want = picture('t2', board(), whole, images=(encode(.3, .15, .8),))
    same('normal scale', want, picture('t3', board(), maps, images=(half,)), 1)
    differs('normal scale left out', want, picture('t4', board(), [dict(base, normalTexture=dict(index=0, scale=-1))], images=(half,)))

    # Holes cut by alpha against holes in the mesh, with their shadows.
    keep = np.add.outer(np.arange(6), np.arange(6)) % 2 == 0
    cut = np.full((384, 384, 4), 255, np.uint8)
    cut[:, :, 3] = np.kron(keep, np.ones((64, 64)))*255
    solid = [dict(pbrMetallicRoughness=dict(baseColorTexture=dict(index=0), **rough), alphaMode=m, doubleSided=True) for m in ('OPAQUE', 'MASK', 'BLEND')]
    holes = picture('holes', board(n=6, keep=keep), solid[:1], images=(png(cut),))
    for m in (1, 2):
        same('alphaMode '+solid[m]['alphaMode'], holes, picture('cut', board(), solid[m:m+1], images=(png(cut),)), 3)
    differs('alphaMode OPAQUE', holes, picture('full', board(), solid[:1], images=(png(cut),)))
    print('%d failed' % failed)
    sys.exit(int(failed > 0))
