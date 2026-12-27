"""Корпус и ручки Drum/IT в темном варианте (Blender Cycles). Единица сцены = 100 px окна 960x908.

python dark.py <файл.png> [масштаб] [сэмплы]; CROP=x0,y0,x1,y1 - область в px окна.
Ручки неподвижны: метка, дуга и шкала рисуются вектором поверх, блики остаются на месте.
"""
import bpy, math, sys, os
from mathutils import Vector
out = sys.argv[1]; scale = float(sys.argv[2]) if len(sys.argv) > 2 else 1; spp = int(sys.argv[3]) if len(sys.argv) > 3 else 32
W, H = 9.6, 9.08
AMOUNT = (480, 318, 1.0); MACRO = [(x, 318, .52) for x in (138, 280, 680, 822)]; TRIM = [(63, 565, .235), (897, 565, .235)]   # x, y, радиус
bpy.ops.wm.read_factory_settings(use_empty=True); sc = bpy.context.scene
X = lambda px: px / 100 - W / 2
Y = lambda py: H / 2 - py / 100

def mat(name, color, metal=0., rough=.5, aniso=0., radial=False):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree
    b = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs['Base Color'].default_value = (*color, 1); b.inputs['Metallic'].default_value = metal; b.inputs['Roughness'].default_value = rough
    if aniso:
        b.inputs['Anisotropic'].default_value = aniso
        if radial: t = nt.nodes.new('ShaderNodeTangent'); t.direction_type = 'RADIAL'; t.axis = 'Z'
        else: t = nt.nodes.new('ShaderNodeCombineXYZ'); t.inputs[1].default_value = 1
        nt.links.new(t.outputs[0], b.inputs['Tangent'])
    return m, nt, b
def bump(nt, b, src, strength, dist):
    p = nt.nodes.new('ShaderNodeBump'); p.inputs['Strength'].default_value = strength; p.inputs['Distance'].default_value = dist
    nt.links.new(src, p.inputs['Height']); nt.links.new(p.outputs[0], b.inputs['Normal'])
def noise(nt, sx, sy, sz, detail=4):
    c = nt.nodes.new('ShaderNodeTexCoord'); m = nt.nodes.new('ShaderNodeMapping'); n = nt.nodes.new('ShaderNodeTexNoise')
    m.inputs['Scale'].default_value = (sx, sy, sz); n.inputs['Scale'].default_value = 1; n.inputs['Detail'].default_value = detail
    nt.links.new(c.outputs['Object'], m.inputs[0]); nt.links.new(m.outputs[0], n.inputs['Vector']); return n.outputs[0]
# корпус: темная бронза, тонкая горизонтальная шлифовка
plate, nt, b = mat('plate', (.050, .045, .042), .75, .50, .6); bump(nt, b, noise(nt, .8, 240, 1), .13, .003)
def turned(name, color, rough):
    """Точеный торец: едва заметные кольцевые риски, луч блика вдоль радиуса."""
    m, nt, b = mat(name, color, 1, rough, .965, True); b.inputs['Anisotropic Rotation'].default_value = .25
    c = nt.nodes.new('ShaderNodeTexCoord'); s = nt.nodes.new('ShaderNodeSeparateXYZ'); l = nt.nodes.new('ShaderNodeVectorMath'); l.operation = 'LENGTH'
    f = nt.nodes.new('ShaderNodeVectorMath'); f.operation = 'MULTIPLY'; f.inputs[1].default_value = (1, 1, 0)
    nt.links.new(c.outputs['Object'], f.inputs[0]); nt.links.new(f.outputs[0], l.inputs[0])
    n = nt.nodes.new('ShaderNodeTexNoise'); n.noise_dimensions = '1D'; n.inputs['Scale'].default_value = 60; n.inputs['Detail'].default_value = 6
    nt.links.new(l.outputs['Value'], n.inputs['W']); bump(nt, b, n.outputs[0], .22, .002); nt.nodes.remove(s); return m
gold_face = turned('gface', (1.0, .765, .575), .25); gold_rim, *_ = mat('grim', (1.0, .80, .62), 1, .30); gold_side, *_ = mat('gside', (.60, .47, .355), 1, .27)
dark_face = turned('dface', (.165, .147, .136), .26); dark_rim, *_ = mat('drim', (.74, .70, .66), 1, .12); dark_side, *_ = mat('dside', (.17, .152, .14), 1, .28)
dark_knurl, *_ = mat('dknurl', (.62, .58, .54), 1, .36)
black, *_ = mat('black', (.006, .0055, .005), 0, .6)

def finish(o, m, sharp=30):
    o.data.materials.append(m)
    for p in o.data.polygons: p.use_smooth = True
    o.data.set_sharp_from_angle(angle=math.radians(sharp)); return o
def lathe(x, y, prof, m, n=256):
    v, f = [], []
    for r, h in prof: v += [(r * math.cos(2 * math.pi * i / n), r * math.sin(2 * math.pi * i / n), h) for i in range(n)]
    for k in range(len(prof) - 1): f += [(k * n + i, k * n + (i + 1) % n, (k + 1) * n + (i + 1) % n, (k + 1) * n + i) for i in range(n)]
    me = bpy.data.meshes.new('l'); me.from_pydata(v, [], f); me.update(); o = bpy.data.objects.new('l', me); sc.collection.objects.link(o); o.location = (x, y, 0); return finish(o, m)
def knurl(x, y, r0, z0, r1, z1, n, depth, twist, m):
    """Косая накатка на скошенном поясе: видна и при взгляде в лоб."""
    N, v, f, rows = n * 4, [], [], 7
    for k in range(rows):
        t = k / (rows - 1); r, z = r0 + (r1 - r0) * t, z0 + (z1 - z0) * t
        for i in range(N):
            a = 2 * math.pi * (i / N + twist * t / n); q = r - depth * (0, .5, 1, .5)[i % 4]; v.append((q * math.cos(a), q * math.sin(a), z))
    for k in range(rows - 1): f += [(k * N + i, k * N + (i + 1) % N, (k + 1) * N + (i + 1) % N, (k + 1) * N + i) for i in range(N)]
    me = bpy.data.meshes.new('k'); me.from_pydata(v, [], f); me.update(); o = bpy.data.objects.new('k', me); sc.collection.objects.link(o); o.location = (x, y, 0); return finish(o, m, 80)
def knob(px, py, R, face, rim, side, teeth):
    x, y, h = X(px), Y(py), .30 + .26 * R                                              # высота
    lathe(x, y, [(R * 1.012, .0), (R * 1.012, .03), (R * .97, .035)], black)            # щель у корпуса
    lathe(x, y, [(R * .985, .03), (R, .06), (R, h - .040 * R - .01)], side)
    knurl(x, y, R, h - .040 * R - .01, R * .948, h - .002, teeth, R * .013, 1.6, rim if face is gold_face else dark_knurl)
    lathe(x, y, [(R * .949, h - .006), (R * .946, h + .006 * R), (R * .938, h + .012 * R), (R * .930, h + .008 * R), (R * .927, h - .004 * R)], rim)      # полированный кант
    lathe(x, y, [(R * .9275, h), (.0004, h + .055 * R)], face)                          # строгий конус: лучи прямые
if not os.environ.get('PLAIN'): knob(*AMOUNT, gold_face, gold_rim, gold_side, 150)      # PLAIN=1 - корпус без больших ручек
for k in [] if os.environ.get('PLAIN') else MACRO: knob(*k, dark_face, dark_rim, dark_side, 110)
for k in TRIM: knob(*k, dark_face, dark_rim, dark_side, 64)
bpy.ops.mesh.primitive_plane_add(size=1); p = bpy.context.object; p.scale = (W + 1, H + 1, 1); bpy.ops.object.transform_apply(scale=True); p.data.materials.append(plate)

# свет: ключевой сверху слева, узкие боковые рисуют лучи на торцах
wd = bpy.data.worlds.new('w'); sc.world = wd; wd.use_nodes = True; bg = next((n for n in wd.node_tree.nodes if n.type == 'BACKGROUND'), None)
bg.inputs[0].default_value = (1, .93, .86, 1); bg.inputs[1].default_value = float(os.environ.get('AMB', .10))
def area(az, el, dist, power, sx, sy, color):
    a, e = math.radians(az), math.radians(el); loc = Vector((dist * math.cos(e) * math.cos(a), dist * math.cos(e) * math.sin(a) + 1.36, dist * math.sin(e)))
    l = bpy.data.lights.new('a', 'AREA'); l.shape = 'RECTANGLE'; l.size, l.size_y = sx, sy; l.energy = power; l.color = color
    o = bpy.data.objects.new('a', l); sc.collection.objects.link(o); o.location = loc; o.rotation_euler = (Vector((0, 1.36, 0)) - loc).to_track_quat('-Z', 'Y').to_euler()
knobs, body = bpy.data.collections.new('knobs'), bpy.data.collections.new('body')
for o in list(sc.objects):
    if o.type == 'MESH': (body if o == p else knobs).objects.link(o)
def last(c): [o for o in sc.objects if o.type == 'LIGHT' and not o.light_linking.receiver_collection][0].light_linking.receiver_collection = c
area(100, 62, 26, 2300, 3.4, 3.4, (1, .94, .88)); last(body)      # корпус: ровный свет и мягкая тень вниз
area(90, 80, 26, 900, 12, 5, (1, .93, .87)); last(body)
area(90, 86, 26, float(os.environ.get('TOP', 130)), 14, 14, (1, .93, .86)); last(knobs)          # общий тон торцов
for az, el, power, w, c in ((122, 54, 2300, 2.6, (1, .97, .92)), (84, 50, 520, 1.5, (1, .92, .83)), (40, 50, 620, 1.7, (1, .90, .80)), (178, 48, 300, 1.6, (1, .87, .76)), (262, 48, 560, 2.2, (1, .89, .79)), (330, 46, 260, 1.4, (1, .86, .74))):
    area(az, el, 26, power * 2.6, w * 1.7, w * 1.7, c); last(knobs)
cam = bpy.data.cameras.new('c'); cam.type = 'ORTHO'; cam.ortho_scale = W; co = bpy.data.objects.new('c', cam); sc.collection.objects.link(co); co.location = (0, 0, 20); sc.camera = co
r = sc.render; r.engine = 'CYCLES'; cy = sc.cycles; cy.samples = spp; cy.use_denoising = True; cy.max_bounces = 6; cy.use_adaptive_sampling = True; cy.adaptive_threshold = .02
r.threads_mode = 'FIXED'; r.threads = int(os.environ.get('THREADS', 18)); r.resolution_x = round(960 * scale); r.resolution_y = round(908 * scale); r.resolution_percentage = 100
sc.view_settings.view_transform = 'AgX'; sc.view_settings.look = 'AgX - Medium High Contrast'; sc.view_settings.exposure = float(os.environ.get('EXPO', 0))
if os.environ.get('CROP'):
    a = [float(q) for q in os.environ['CROP'].split(',')]; r.use_border = r.use_crop_to_border = True
    r.border_min_x, r.border_max_x, r.border_min_y, r.border_max_y = a[0] / 960, a[2] / 960, 1 - a[3] / 908, 1 - a[1] / 908
r.image_settings.file_format = 'PNG'; r.filepath = out; bpy.ops.render.render(write_still=True)
