"""Makes the scans of the Nature tool (Lunex-Editor/assets/nature) out of CC0 photographs.

    python scripts/nature/make_scans.py <folder with the downloads> <output folder> [name...]

A scan is a folder with:
    color.jpg    what is seen, sRGB. Around each cut-out its own colour goes on, so that no mip gets a halo
    normal.jpg   OpenGL normal map
    surface.jpg  R ambient occlusion, G roughness, B height (cut-outs: B is the mask, 1 inside)
    relief.pgm   only of skins: the height once more, small, for the mesh itself
    cuts.txt     only of leaves, petals, twigs: the outline of each one as triangles, in three levels
    scan.yaml    what it is, meters it covers, where it comes from

Image coordinates count from the bottom, as the engine loads its images. A cut-out stands with its base at (0, 0) and its tip at (0, 1); its width is in lengths. SOURCES says what is cut from where.
"""
import os, sys, math
import numpy as np
from PIL import Image, ImageChops, ImageDraw
from scipy import ndimage
from scipy.spatial import Delaunay

Image.MAX_IMAGE_PIXELS = None

def acg(n): return {'color': f'dl/{n}/{n}_2K-JPG_Color.jpg', 'alpha': f'dl/{n}/{n}_2K-JPG_Opacity.jpg', 'normal': f'dl/{n}/{n}_2K-JPG_NormalGL.jpg', 'rough': f'dl/{n}/{n}_2K-JPG_Roughness.jpg',
                    'height': f'dl/{n}/{n}_2K-JPG_Displacement.jpg', 'ao': f'dl/{n}/{n}_2K-JPG_AmbientOcclusion.jpg', 'from': f'ambientCG {n}'}
def ph(n, c='diffuse', a='alpha'): return {'color': f'src/{n}/{c}.jpg', 'alpha': f'src/{n}/{a}.png', 'normal': f'src/{n}/nor_gl.jpg', 'arm': f'src/{n}/arm.jpg', 'from': f'Poly Haven {n}'}
def pt(n): return {'color': f'ph/{n}/Diffuse.jpg', 'normal': f'ph/{n}/nor_gl.jpg', 'arm': f'ph/{n}/arm.jpg', 'height': f'ph/{n}/Displacement.jpg', 'from': f'Poly Haven {n}'}

# base: where the stalk points in the picture, degrees (0 right, 90 down); None: along the longest way, thin end first
# meters: how wide the picture is. depth: from its lowest to its highest place, in meters. tone: (brightness, colour, contrast) of its photograph
SKINS = {
    'OakBark': dict(src=acg('Bark001'), depth=0.045, meters=1.2, tone=(0.8, 1.0, 1.0)),
    'AshBark': dict(src=acg('Bark012'), depth=0.03, meters=1.0, tone=(0.55, 0.9, 1.15)),
    'WillowBark': dict(src=pt('bark_willow'), depth=0.04, meters=1.0),
    'FirBark': dict(src=acg('Bark014'), depth=0.025, meters=1.2),
    'PineBark': dict(src=pt('pine_bark'), depth=0.04, meters=2.0),
    'SequoiaBark': dict(src=pt('metasequoia_bark'), depth=0.05, meters=1.94),
    'CherryBark': dict(src=pt('sakura_bark'), depth=0.006, meters=1.6),
    'PalmBark': dict(src=pt('palm_tree_bark'), depth=0.015, meters=1.3),
    'BirchBark': dict(src=pt('palm_tree_bark'), depth=0.006, meters=0.65, tone=(1.6, 0.35, 1.15)),
    'MossyBark': dict(src=acg('Bark016'), depth=0.03, meters=0.8),
    'SmoothBark': dict(src=acg('Bark005'), depth=0.01, meters=1.0),
    'Granite': dict(src=pt('rock_boulder_dry'), depth=0.05, meters=1.8),
    'Sandstone': dict(src=pt('cliff_side'), depth=0.12, meters=1.83),
    'RockFace': dict(src=pt('rock_face_03'), depth=0.12, meters=2.7),
    'Limestone': dict(src=pt('marble_cliff_01'), depth=0.15, meters=4.3),
    'LichenRock': dict(src=pt('lichen_rock'), depth=0.03, meters=2.0),
    'MossyRock': dict(src=pt('mossy_rock'), depth=0.04, meters=3.0),
    'DarkRock': dict(src=pt('dark_rock'), depth=0.04, meters=2.42),
    'Moss': dict(src=acg('Moss002'), depth=0.01, meters=0.6, size=1024),
}

CUTS = {
    'OakLeaf': dict(src=acg('LeafSet016'), base=90),
    'OakLeafAutumn': dict(src=acg('LeafSet030'), base=None),
    'BirchLeaf': dict(src=acg('LeafSet014'), base=90),
    'BeechLeaf': dict(src=acg('LeafSet024'), base=90),
    'MapleLeaf': dict(src=acg('LeafSet010'), base=90),
    'MapleLeafAutumn': dict(src=acg('LeafSet027'), base=90),
    'IvyLeaf': dict(src=acg('LeafSet017'), base=90),
    'WillowLeaf': dict(src=acg('LeafSet013'), base=None),
    'LindenLeaf': dict(src=acg('LeafSet004'), base=90),
    'LaurelLeaf': dict(src=acg('LeafSet022'), base=90),
    'ShrubLeaf': dict(src=acg('LeafSet001'), base=90),
    'FernFrond': dict(src=ph('fern_02'), base=90),
    'JacarandaFrond': dict(src=ph('jacaranda_tree', 'diff'), base=None),
    'GrassBlade': dict(src=ph('grass_medium_02'), base=90, only=(0, 1, 2, 3, 5)),
    'FirTwig': dict(src=ph('fir_sapling_medium', 'diff'), base=90, mask=True, only=(1, 2, 4, 6, 7)),
    'PineTwig': dict(src=ph('pine_sapling_medium', 'diff'), base=90, mask=True, only=(1, 2), turn={2: 165}),
    'NettleLeaf': dict(src=ph('nettle_plant'), base=0, only=(5, 7, 9, 10), turn={5: 270, 10: 180}),
    'DandelionLeaf': dict(src=acg('LeafSet020'), base=90),
    'LobedLeaf': dict(src=ph('flower_gazania'), base=None, only=(14, 18, 20), turn={14: 155}),
    'FeatheryLeaf': dict(src=ph('flower_ursinia'), base=160, only=(1, 18)),
    'GlossyLeaf': dict(src=ph('periwinkle_plant', a='opacity'), base=180, only=(5, 6, 9, 11, 16, 17, 18), turn={9: 100, 11: -18, 16: 165, 17: 150, 18: 150}),
    'NarrowPetal': dict(src=ph('flower_gazania'), base=None, only=(1, 2, 3, 7, 9, 10)),
    'DarkFootPetal': dict(src=ph('flower_ursinia'), base=None, only=(12, 13, 15, 16)),
    'BroadPetal': dict(src=ph('periwinkle_plant', a='opacity'), base=90, only=(10, 15), split=5),
    'MossSprig': dict(src=ph('moss_01'), base=90, only=(2, 3, 4, 5, 6, 7, 8)),
}

def load(root, path, mode='RGB', size=None):
    im = Image.open(os.path.join(root, path))
    if im.mode.startswith('I'): im = Image.fromarray((np.asarray(im).astype(np.float32) / 257.0).clip(0, 255).astype(np.uint8))
    im = im.convert(mode)
    if size and im.size != size: im = im.resize(size, Image.LANCZOS)
    return np.asarray(im).astype(np.float32) / 255.0

def loops(mask):
    """The borders of a mask, along the edges of its pixels"""
    m = np.pad(mask, 1); nxt = {}
    ys, xs = np.nonzero(m)
    for y, x in zip(ys, xs):   # (inside on the right hand)
        if not m[y-1, x]: nxt.setdefault((x, y), []).append((x+1, y))
        if not m[y, x+1]: nxt.setdefault((x+1, y), []).append((x+1, y+1))
        if not m[y+1, x]: nxt.setdefault((x+1, y+1), []).append((x, y+1))
        if not m[y, x-1]: nxt.setdefault((x, y+1), []).append((x, y))
    out = []
    while nxt:
        start = at = next(iter(nxt)); loop = []
        while True:
            to = nxt[at].pop()
            if not nxt[at]: del nxt[at]
            loop.append(at); at = to
            if at == start or at not in nxt: break
        out.append(np.array(loop, dtype=np.float64) - 1.0)
    return out

def soft(p, times=2):
    for _ in range(times): p = (np.roll(p, 1, 0) + 2 * p + np.roll(p, -1, 0)) / 4
    return p

def simple(p, eps):
    """Douglas and Peucker, of a closed line"""
    def go(a, b):
        if b - a < 2: return []
        d = p[b % len(p)] - p[a]; q = p[a+1:b] - p[a]; l = np.hypot(*d)
        far = np.abs(q[:, 0] * d[1] - q[:, 1] * d[0]) / l if l > 1e-9 else np.hypot(q[:, 0], q[:, 1])
        k = int(np.argmax(far))
        return go(a, a+1+k) + [a+1+k] + go(a+1+k, b) if far[k] > eps else []
    half = int(np.argmax(np.hypot(*(p - p[0]).T)))
    keep = [0] + go(0, half) + [half] + go(half, len(p))
    return p[keep]

def mesh(mask, eps, step):
    """Triangles over a mask: its outline, and points inside so that it can bend"""
    h, w = mask.shape; pts = []
    for loop in loops(mask):
        area = 0.5 * abs(np.sum(loop[:, 0] * np.roll(loop[:, 1], -1) - np.roll(loop[:, 0], -1) * loop[:, 1]))
        if area < (step * 0.35) ** 2 or len(loop) < 8: continue
        line = simple(soft(loop), eps)
        for a, b in zip(line, np.roll(line, -1, 0)):
            n = max(1, int(np.hypot(*(b - a)) / (step * 1.2)))
            pts += [a + (b - a) * i / n for i in range(n)]
    if len(pts) < 3: return None
    edge = np.array(pts); inside = ndimage.distance_transform_edt(np.pad(mask, 1))[1:-1, 1:-1]
    grid = []
    for j, y in enumerate(np.arange(step * 0.5, h, step * 0.87)):
        for x in np.arange(step * (0.5 if j % 2 else 0.0), w, step):
            if inside[min(int(y), h-1), min(int(x), w-1)] > step * 0.42: grid.append((x, y))
    p = np.vstack([edge, np.array(grid)]) if grid else edge
    p = p[np.sort(np.unique(np.round(p, 2), axis=0, return_index=True)[1])]
    tri = []
    try: found = Delaunay(p).simplices
    except Exception: return None   # (all in a line)
    for t in found:
        a, b, c = p[t]; cover = 0
        cross = (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])
        if abs(cross) < 0.05: continue
        for k in ((1/3,1/3), (.6,.2), (.2,.6), (.2,.2), (.45,.45), (.1,.45), (.45,.1)):
            q = a + (b-a)*k[0] + (c-a)*k[1]; cover += mask[min(max(int(q[1]), 0), h-1), min(max(int(q[0]), 0), w-1)]
        if cover >= 4: tri.append(t if cross > 0 else t[[0, 2, 1]])
    if not tri: return None
    used, inv = np.unique(np.array(tri), return_inverse=True)
    return p[used], inv.reshape(-1, 3)

def cut_out(root, name, spec, size=1024):
    src = spec['src']; color = load(root, src['color']); hw = color.shape[:2]; wh = (hw[1], hw[0])
    alpha = load(root, src['alpha'], 'L', wh); normal = load(root, src['normal'], 'RGB', wh) * 2 - 1
    if 'arm' in src: arm = load(root, src['arm'], 'RGB', wh); rough, ao = arm[..., 1], arm[..., 0]
    else: rough, ao = load(root, src['rough'], 'L', wh), np.ones(hw, np.float32)
    solid = alpha > 0.5
    # (a twig is one thing though its needles are loose)
    label, n = ndimage.label(ndimage.binary_dilation(solid, iterations=6) if spec.get('mask') else solid, structure=np.ones((3, 3)))
    found = []
    for i, box in enumerate(ndimage.find_objects(label)):
        me = (label[box] == i + 1) & solid[box]; area = me.sum()
        if area < hw[0] * hw[1] * spec.get('least', 0.0012): continue
        found.append((i, box, area))
    pieces = []
    for number, (i, box, area) in enumerate(found):
        if 'only' in spec and number not in spec['only']: continue
        full = np.zeros(hw, bool); full[box] = (label[box] == i + 1) & solid[box]
        ys, xs = np.nonzero(full); mid = np.array([xs.mean(), ys.mean()]); q = np.stack([xs, ys], 1) - mid
        if 'split' in spec:   # a flower into its petals: between two of them it is nearest to its middle
            round_ = np.degrees(np.arctan2(q[:, 1], q[:, 0])) % 360; far = np.zeros(360); np.maximum.at(far, round_.astype(int), np.hypot(q[:, 0], q[:, 1]))
            far = ndimage.gaussian_filter1d(far, 4, mode='wrap'); k = spec['split']
            first = min(range(360 // k), key=lambda a: sum(far[(a + j * 360 // k) % 360] for j in range(k)))
            for j in range(k):
                near_ = lambda a: min(range(a - 14, a + 15), key=lambda b: far[b % 360])
                a, b = near_(first + j * 360 // k), near_(first + (j + 1) * 360 // k); turn = math.radians((a + b) / 2)
                mine = ((round_ - a) % 360 < b - a) & (np.hypot(q[:, 0], q[:, 1]) > far.max() * 0.07); one = np.zeros(hw, bool); one[ys[mine], xs[mine]] = True
                down = -np.array([math.cos(turn), math.sin(turn)]); right = np.array([down[1], -down[0]]); s, r = q[mine] @ down, q[mine] @ right
                pieces.append(dict(mid=mid, down=down, right=right, lo=s.min(), hi=s.max(), left=r.min(), rightmost=r.max(), full=one, number=number * 10 + j, foot=0.0))
            continue
        angle = spec.get('turn', {}).get(number, spec['base'])
        if angle is None:
            v = np.linalg.eigh(np.cov(q.T))[1][:, 1]; s = q @ v; side = np.array([-v[1], v[0]]); lo, hi = s.min(), s.max()
            wide = lambda a, b: np.ptp((q @ side)[(s >= a) & (s <= b)]) if ((s >= a) & (s <= b)).any() else 0
            down = -v if wide(lo, lo + (hi-lo)*0.12) < wide(hi - (hi-lo)*0.12, hi) else v
        else: down = np.array([math.cos(math.radians(angle)), math.sin(math.radians(angle))])
        right = np.array([down[1], -down[0]])   # (of the leaf seen with its tip up)
        s, r = q @ down, q @ right
        pieces.append(dict(mid=mid, down=down, right=right, lo=s.min(), hi=s.max(), left=r.min(), rightmost=r.max(), full=full, number=number, foot=r[s > s.max() - max(3, np.ptp(s) * 0.025)].mean()))
    if not pieces: raise SystemExit(name + ': nothing cut')
    # On shelves, all with the same scale, the largest that fits
    H = W = size
    pieces.sort(key=lambda p: -(p['hi'] - p['lo']))
    pad = 10
    def shelves(k):
        x = y = pad; tall = 0; at = []
        for p in pieces:
            w, h = int((p['rightmost'] - p['left']) * k) + 2, int((p['hi'] - p['lo']) * k) + 2
            if x + w + pad > W: x = pad; y += tall + 2 * pad; tall = 0
            if x + w + pad > W or y + h + pad > H: return None
            at.append((x, y, w, h)); x += w + 2 * pad; tall = max(tall, h)
        return at
    lo, hi = 0.02, 2.0
    for _ in range(30):
        k = (lo + hi) / 2
        if shelves(k): lo = k
        else: hi = k
    k = lo; at = shelves(k)
    out_c = np.zeros((H, W, 3), np.float32); out_n = np.zeros((H, W, 3), np.float32); out_n[..., 2] = 1; out_s = np.zeros((H, W, 3), np.float32); have = np.zeros((H, W), bool); cuts = []
    for p, (x, y, w, h) in zip(pieces, at):
        near = ndimage.distance_transform_edt(~p['full'], return_distances=False, return_indices=True)
        v, u = np.mgrid[0:h, 0:w].astype(np.float64); s = p['lo'] + v / k; r = p['left'] + u / k
        sx = p['mid'][0] + p['down'][0] * s + p['right'][0] * r; sy = p['mid'][1] + p['down'][1] * s + p['right'][1] * r
        blur = max(0.0, 0.45 / k - 0.45)
        def take(img, spread=True):
            m = img[near[0], near[1]] if spread else img
            if blur > 0: m = ndimage.gaussian_filter(m, blur)
            return ndimage.map_coordinates(m, [sy, sx], order=1, mode='nearest')
        mine = take(np.where(p['full'], alpha, 0).astype(np.float32), False)
        c = np.stack([take(color[..., j]) for j in range(3)], -1)
        nx, ny, nz = (take(normal[..., j]) for j in range(3))   # (x right, y up in the picture)
        right, up = p['right'], -p['down']
        tx, ty = nx * right[0] - ny * right[1], nx * up[0] - ny * up[1]
        sl = (slice(y, y+h), slice(x, x+w))
        out_c[sl] = c; out_n[sl] = np.stack([tx, ty, nz], -1); out_s[sl] = np.stack([take(ao), take(rough), mine], -1); have[sl] |= mine > 0.35
        m = mine > 0.5; length = h; foot = (p['foot'] - p['left']) * k; levels = []
        if spec.get('mask'): m = ndimage.binary_closing(np.pad(m, 24), iterations=20)[24:-24, 24:-24] | m
        for eps, step in spec.get('levels', ((0.006, 0.16), (0.014, 0.3), (0.045, 0.6))):
            made = mesh(m, eps * length, max(step * length * 0.6, 3.0))
            if made is None: break
            q, t = made
            levels.append((np.stack([(q[:, 0] - foot) / length, 1 - q[:, 1] / length, (x + q[:, 0]) / W, 1 - (y + q[:, 1]) / H], 1), t))
        cuts.append((p['number'], w / h, levels))
    # Its colour goes on around it
    near = ndimage.distance_transform_edt(~have, return_distances=False, return_indices=True)
    for img in (out_c, out_n): img[:] = img[near[0], near[1]]
    out_s[..., :2] = out_s[near[0], near[1]][..., :2]
    return out_c, out_n, out_s, cuts

def skin(root, name, spec, size=2048):
    src = spec['src']; color = load(root, src['color']); normal = load(root, src['normal']) * 2 - 1
    if 'arm' in src: arm = load(root, src['arm']); ao, rough = arm[..., 0], arm[..., 1]
    else: ao, rough = load(root, src['ao'], 'L') if os.path.exists(os.path.join(root, src['ao'])) else np.ones(color.shape[:2], np.float32), load(root, src['rough'], 'L')
    height = load(root, src['height'], 'L'); lo, hi = np.percentile(height, (0.5, 99.5)); height = ((height - lo) / max(hi - lo, 1e-3)).clip(0, 1)
    if 'tone' in spec:
        light, hue, contrast = spec['tone']; linear = color ** 2.2; grey = linear @ np.array([0.2126, 0.7152, 0.0722], np.float32); mean = grey.mean()
        linear = grey[..., None] + (linear - grey[..., None]) * hue; linear *= (light * np.maximum(grey / mean, 1e-3) ** (contrast - 1))[..., None]; color = linear.clip(0, 1) ** (1 / 2.2)
    k = size / max(color.shape[:2]); h, w = (int(round(a * k / 8)) * 8 for a in color.shape[:2])
    fit = lambda a, d: np.stack([np.asarray(Image.fromarray(a[..., i]).resize((w // d, h // d), Image.LANCZOS)) for i in range(a.shape[-1])], -1) if a.shape[:2] != (h // d, w // d) else a
    return fit(color.astype(np.float32), 1), fit(normal, 1), fit(np.stack([ao, rough, height], -1), 2)

def mean(color, where=None):
    c = np.clip(color, 0.0, 1.0) ** 2.2; c = c[where] if where is not None else c.reshape(-1, 3)
    return '[%.4f, %.4f, %.4f]' % tuple(c.mean(0))

def cover(cuts, mask):
    # How much of the outlines the picture has something in
    area = 0.0
    for _, _, levels in cuts:
        v, t = levels[0]
        a, b, c = (np.asarray(v)[[k[i] for k in t]][:, 2:4] for i in range(3))
        area += np.abs((b - a)[:, 0] * (c - a)[:, 1] - (b - a)[:, 1] * (c - a)[:, 0]).sum() / 2
    return min(mask.mean() / max(area, 1e-9), 1.0)

def save(folder, c, n, s, quality=88):
    os.makedirs(folder, exist_ok=True)
    n = n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6) * 0.5 + 0.5
    for img, name, q in ((c, 'color', quality), (n, 'normal', quality + 2), (s, 'surface', 86)):
        Image.fromarray((img.clip(0, 1) * 255 + 0.5).astype(np.uint8)).save(f'{folder}/{name}.jpg', quality=q, subsampling=0 if name == 'normal' else 2)

def thumb(folder):
    """The small picture the editor shows to choose it: a corner of a skin, the first cut of the others over dark"""
    im = Image.open(f'{folder}/color.jpg'); dark = (38, 38, 41)
    if not os.path.exists(f'{folder}/cuts.txt'): im = im.crop((0, 0, min(im.size), min(im.size)))
    else:
        W, H = im.size; L = open(f'{folder}/cuts.txt').read().split('\n'); nv, nt = map(int, L[2].split()[1:3])
        at = [(float(u) * W, (1 - float(v)) * H) for _, _, u, v in (x.split() for x in L[3:3 + nv])]
        mask = Image.new('L', im.size, 0); draw = ImageDraw.Draw(mask)
        for x in L[3 + nv:3 + nv + nt]: draw.polygon([at[int(k)] for k in x.split()], fill=255)
        if 'Mask: true' in open(f'{folder}/scan.yaml').read(): mask = ImageChops.multiply(mask, Image.open(f'{folder}/surface.jpg').split()[2].point(lambda v: 255 if v > 127 else 0))
        over = Image.new('RGB', im.size, dark); over.paste(im, (0, 0), mask)
        xs, ys = zip(*at); half = max(max(xs) - min(xs), max(ys) - min(ys)) * 0.54
        box = (max(0, int(min(xs)) - 2), max(0, int(min(ys)) - 2), min(W, int(max(xs)) + 2), min(H, int(max(ys)) + 2))
        im = Image.new('RGB', (int(2 * half),) * 2, dark); im.paste(over.crop(box), (int(box[0] - (min(xs) + max(xs)) / 2 + half), int(box[1] - (min(ys) + max(ys)) / 2 + half)))
    im.convert('RGB').resize((192, 192), Image.LANCZOS).save(f'{folder}/thumb.jpg', quality=86)

if __name__ == '__main__':
    root, out = sys.argv[1], sys.argv[2]; only = sys.argv[3:]
    for name, spec in SKINS.items():
        if only and name not in only: continue
        c, n, s = skin(root, name, spec, spec.get('size', 2048)); save(f'{out}/{name}', c, n, s, quality=84)
        h = Image.fromarray((s[..., 2] * 255).astype(np.uint8)); h = h.resize((max(h.width // 2, 1), max(h.height // 2, 1)), Image.LANCZOS).transpose(Image.FLIP_TOP_BOTTOM)
        with open(f'{out}/{name}/relief.pgm', 'wb') as f: f.write(b'P5 %d %d 255\n' % h.size + h.tobytes())
        with open(f'{out}/{name}/scan.yaml', 'w', newline='\n') as f: f.write(f"Scan: Skin\nDepth: {spec['depth']}\nMean: {mean(c)}\nMeters: [{spec['meters']}, {spec['meters'] * c.shape[0] / c.shape[1]:.3f}]\nSource: {spec['src']['from']}\nLicense: CC0\n")
        thumb(f'{out}/{name}'); print(name)
    for name, spec in CUTS.items():
        if only and name not in only: continue
        c, n, s, cuts = cut_out(root, name, spec, spec.get('size', 1024))
        save(f'{out}/{name}', c, n, s)
        with open(f'{out}/{name}/cuts.txt', 'w', newline='\n') as f:
            f.write(f'cuts {len(cuts)}\n')
            for number, wide, levels in cuts:
                f.write(f'cut {wide:.4f} {len(levels)}\n')
                for v, t in levels:
                    f.write(f'level {len(v)} {len(t)}\n' + ''.join('%.4f %.4f %.4f %.4f\n' % tuple(a) for a in v) + ''.join('%d %d %d\n' % tuple(a) for a in t))
        with open(f'{out}/{name}/scan.yaml', 'w', newline='\n') as f: f.write(f"Scan: Cuts\nMean: {mean(c, s[..., 2] > 0.5)}\nMask: {'true' if spec.get('mask') else 'false'}\n" + (f"Cover: {cover(cuts, s[..., 2] > 0.5):.2f}\n" if spec.get('mask') else '') + f"Source: {spec['src']['from']}\nLicense: CC0\n")
        thumb(f'{out}/{name}'); print(name, [(number, [len(t) for v, t in levels]) for number, wide, levels in cuts])
