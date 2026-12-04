"""Headless Blender check for tools/export_gltf.py output (StrawberryRE). Run inside Blender:

  blender -b --factory-startup --python tools/blender_check.py -- LEVEL.gltf [--views top,persp,...] [--res 1280x720]
          [--only world|models] [--focus NAME] [--no-blend]
  blender -b --factory-startup --python tools/blender_check.py -- MODEL_ANI.gltf --clips 0,3,14 [--at 0.5]
  blender -b --factory-startup --python tools/blender_check.py -- LEVEL.gltf --game-cam orig_LEVEL.png.txt

Imports the glTF, makes every material show texture x vertex colour x 2 as emission (the .sts/.hsm colours are baked
lighting; the D3D9 path modulates them, most likely 2x, to check in Phase 5), then renders one PNG per view next to
the glTF (LEVEL_<view>.png) and saves LEVEL.blend there for a closer look in the Blender UI.
Views: top (orthographic, whole level), persp (3/4 view of the whole level), models (3/4 view of the models only),
focus (3/4 view of the objects whose name starts with --focus NAME, e.g. model0_ for the player character; only those
objects are rendered in that view).
--clips (for export_gltf.py --anim files): renders the bind pose (<base>_rest.png) and each listed clip (glTF
animation index) at --at times its length (<base>_clipNN.png), all from one camera framed on the bind pose.
--game-cam: the camera of a screenshot of the original (the .txt the d3d9 shim writes, tools/shotcmp.py): renders
LEVEL_game.png at that picture's size, eye, direction and field of view, to lay over the screenshot (--scale is
the export's, default 0.01).
"""
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


def args():
    a = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    opt = {'gltf': None, 'views': 'top,persp', 'res': '1280x720', 'only': None, 'blend': True, 'focus': None,
           'clips': None, 'at': 0.5, 'game_cam': None, 'scale': 0.01}
    i = 0
    while i < len(a):
        if a[i] == '--views':
            opt['views'] = a[i + 1]; i += 1
        elif a[i] == '--res':
            opt['res'] = a[i + 1]; i += 1
        elif a[i] == '--only':
            opt['only'] = a[i + 1]; i += 1
        elif a[i] == '--focus':
            opt['focus'] = a[i + 1]; i += 1
        elif a[i] == '--clips':
            opt['clips'] = [int(x) for x in a[i + 1].split(',')]; i += 1
        elif a[i] == '--at':
            opt['at'] = float(a[i + 1]); i += 1
        elif a[i] == '--game-cam':
            opt['game_cam'] = a[i + 1]; i += 1
        elif a[i] == '--scale':
            opt['scale'] = float(a[i + 1]); i += 1
        elif a[i] == '--no-blend':
            opt['blend'] = False
        else:
            opt['gltf'] = a[i]
        i += 1
    return opt


def rewire(mat):
    """Principled BSDF: base colour black, emission = texture x vertex colour x 2, alpha kept."""
    if not mat.use_nodes:
        return
    nt = mat.node_tree
    bsdf = next((n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if bsdf is None:
        return
    base = bsdf.inputs['Base Color']
    src = base.links[0].from_socket if base.links else None
    vcol = nt.nodes.new('ShaderNodeVertexColor')
    vcol.layer_name = ''                          # the active colour attribute (COLOR_0)
    mul = nt.nodes.new('ShaderNodeVectorMath')
    mul.operation = 'MULTIPLY'
    if src is not None:
        nt.links.new(src, mul.inputs[0])
    else:
        mul.inputs[0].default_value = tuple(base.default_value)[:3]
    nt.links.new(vcol.outputs['Color'], mul.inputs[1])
    x2 = nt.nodes.new('ShaderNodeVectorMath')
    x2.operation = 'SCALE'
    x2.inputs['Scale'].default_value = 2.0
    nt.links.new(mul.outputs[0], x2.inputs[0])
    for l in list(base.links):
        nt.links.remove(l)
    base.default_value = (0, 0, 0, 1)
    nt.links.new(x2.outputs[0], bsdf.inputs['Emission Color'])
    bsdf.inputs['Emission Strength'].default_value = 1.0
    if 'Specular IOR Level' in bsdf.inputs:
        bsdf.inputs['Specular IOR Level'].default_value = 0.0


def bounds(objs):
    lo = Vector((1e30, 1e30, 1e30))
    hi = -lo
    for o in objs:
        for c in o.bound_box:
            w = o.matrix_world @ Vector(c)
            lo = Vector(map(min, lo, w))
            hi = Vector(map(max, hi, w))
    return lo, hi


def under(obj, name_prefix):
    p = obj
    while p is not None:
        if p.name.startswith(name_prefix):
            return True
        p = p.parent
    return False


def set_action(arm, act):
    ad = arm.animation_data or arm.animation_data_create()
    ad.action = act
    if act is not None and hasattr(ad, 'action_slot') and act.slots:
        ad.action_slot = act.slots[0]


def game_camera(opt, scene, cam, cam_data):
    """Place the camera as the original's, from the shim's .txt: right/up/forward and eye are in the game's axes,
    which glTF keeps (export_gltf.py); the glTF importer maps (x, y, z) to Blender's (x, -z, y)."""
    c = {}
    with open(opt['game_cam'], encoding='utf-8') as f:
        for line in f:
            if not line.startswith('#') and line.strip():
                k, _, v = line.strip().partition(' ')
                c[k] = v
    if 'eye' not in c:
        raise SystemExit('blender_check: %s has no camera' % opt['game_cam'])
    vec = {k: [float(x) for x in c[k].split()] for k in ('eye', 'right', 'up', 'forward')}

    def b(v):
        return Vector((v[0], -v[2], v[1]))
    rot = Matrix((b(vec['right']), b(vec['up']), -b(vec['forward']))).transposed()   # columns: camera x, y, z
    cam.matrix_world = Matrix.Translation(b(vec['eye']) * opt['scale']) @ rot.to_4x4()
    cam_data.type = 'PERSP'
    cam_data.sensor_fit = 'VERTICAL'
    cam_data.angle_y = math.radians(float(c['fovy']))
    cam_data.clip_start = float(c['znear']) * opt['scale']
    cam_data.clip_end = float(c['zfar']) * opt['scale']
    w, h = (int(v) for v in c['image'].split('x'))
    scene.render.resolution_x, scene.render.resolution_y = w, h


def render_clips(opt, scene, cam, cam_data, meshes, out_base, w, h):
    arm = next(o for o in scene.objects if o.type == 'ARMATURE')
    ad = arm.animation_data
    if ad is not None:
        for t in list(ad.nla_tracks):                       # the importer stacks the other clips as NLA tracks
            ad.nla_tracks.remove(t)
    acts = sorted(bpy.data.actions, key=lambda a: a.name)
    set_action(arm, None)
    for pb in arm.pose.bones:
        pb.matrix_basis.identity()
    bpy.context.view_layer.update()
    lo, hi = bounds(meshes)
    centre, radius = (lo + hi) / 2, max((hi - lo).length / 2, 0.1)
    cam_data.type, cam_data.lens = 'PERSP', 35
    direction = Vector((math.cos(math.radians(70)), math.sin(math.radians(70)), 0.3)).normalized()
    cam.location = centre + direction * radius * 1.9
    cam.rotation_euler = (centre - cam.location).to_track_quat('-Z', 'Y').to_euler()
    cam_data.clip_start = radius * 0.001
    shots = [('rest', None)] + [('clip%02d' % c, c) for c in opt['clips']]
    for tag, c in shots:
        if c is not None:
            act = next((a for a in acts if a.name.startswith('clip%02d' % c)), None)
            if act is None:
                print('blender_check: no action for clip', c)
                continue
            set_action(arm, act)
            f0, f1 = act.frame_range
            scene.frame_set(int(round(f0 + (f1 - f0) * opt['at'])))
        else:
            scene.frame_set(0)
        scene.render.filepath = '%s_%s.png' % (out_base, tag)
        bpy.ops.render.render(write_still=True)
        print('blender_check: wrote', scene.render.filepath, '' if c is None else act.name)


def main():
    opt = args()
    path = os.path.abspath(opt['gltf'])
    out_base = os.path.splitext(path)[0]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=path)
    for m in bpy.data.materials:
        rewire(m)
    meshes = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    world_objs = [o for o in meshes if under(o, 'world')]
    model_objs = [o for o in meshes if under(o, 'models')]
    if opt['only'] == 'world':
        for o in model_objs:
            o.hide_render = True
    elif opt['only'] == 'models':
        for o in world_objs:
            o.hide_render = True
    print('blender_check: %d mesh objects (%d world, %d model instances), %d materials' % (
        len(meshes), len(world_objs), len(model_objs), len(bpy.data.materials)))

    scene = bpy.context.scene
    try:
        scene.render.engine = 'BLENDER_EEVEE'
    except TypeError:
        scene.render.engine = 'BLENDER_EEVEE_NEXT'
    w, h = (int(v) for v in opt['res'].split('x'))
    scene.render.resolution_x, scene.render.resolution_y = w, h
    scene.render.film_transparent = False
    if scene.world is None:
        scene.world = bpy.data.worlds.new('World')
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes.get('Background')
    if bg:
        bg.inputs['Color'].default_value = (0.08, 0.08, 0.1, 1)
        bg.inputs['Strength'].default_value = 1.0
    scene.view_settings.view_transform = 'Standard'

    cam_data = bpy.data.cameras.new('check_cam')
    cam = bpy.data.objects.new('check_cam', cam_data)
    scene.collection.objects.link(cam)
    scene.camera = cam
    cam_data.clip_end = 100000.0

    if opt['clips'] is not None:
        render_clips(opt, scene, cam, cam_data, meshes, out_base, w, h)
        opt['views'] = ''
    if opt['game_cam']:
        game_camera(opt, scene, cam, cam_data)
        scene.render.filepath = out_base + '_game.png'
        bpy.ops.render.render(write_still=True)
        print('blender_check: wrote', scene.render.filepath)
        opt['views'] = ''
    for view in filter(None, opt['views'].split(',')):
        objs = model_objs if view == 'models' else (world_objs or meshes)
        hidden = []
        if view == 'focus':
            objs = [o for o in meshes if o.name.startswith(opt['focus'] or '<none>')]
            hidden = [o for o in meshes if o not in objs and not o.hide_render]
            for o in hidden:
                o.hide_render = True
        if not objs:
            continue
        lo, hi = bounds(objs)
        centre, size = (lo + hi) / 2, hi - lo
        radius = max(size.length / 2, 0.1)
        if view == 'top':
            cam_data.type = 'ORTHO'
            cam_data.ortho_scale = max(size.x, size.y * w / h) * 1.05
            cam.location = (centre.x, centre.y, hi.z + 10)
            cam.rotation_euler = (0, 0, 0)
        else:
            cam_data.type = 'PERSP'
            cam_data.lens = 35
            d = radius * (2.6 if view == 'focus' else 1.6)
            direction = Vector((math.cos(math.radians(-50)), math.sin(math.radians(-50)), 0.7)).normalized()
            cam.location = centre + direction * d
            cam.rotation_euler = (centre - cam.location).to_track_quat('-Z', 'Y').to_euler()
        cam_data.clip_start = radius * 0.001
        scene.render.filepath = '%s_%s.png' % (out_base, view)
        bpy.ops.render.render(write_still=True)
        print('blender_check: wrote', scene.render.filepath)
        for o in hidden:
            o.hide_render = False
    if opt['blend']:
        bpy.ops.wm.save_as_mainfile(filepath=out_base + '.blend')
        print('blender_check: wrote', out_base + '.blend')


main()
