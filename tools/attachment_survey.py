"""Attachment survey: every crate gun with every grip, optic, magnifier and accessory it can take, checked on the monitor.

    python -E -P tools\\attachment_survey.py <out dir> [--guns U_CBJ-MS,U_M416] [--from U_CBJ-MS] [--parts grips,optics,magnifier,accessories]

Per gun (crate order, src/weapon/gun_traits.cpp) its attachments come from pipe `unlockfind <prefix>` (the kit class, so
grips and accessories are found too; the prefix from the armory table, e.g. U_Mk11_ for U_MK11). Each attachment is
given alone with the gun into slot 0 (`givegun`), then:
- grips: the fake off hand grabs the handguard 6 cm ahead of the game's own hold; the `arms` support line gives the drawn
  off wrist against the game's left hand (gun axes; on a grip it must sit on the game's spot, within 2 cm); an eye shot
  with the head turned to the gun's left side.
- optics: the sighting eye brought onto the sight line (fake hands moved, as tools/optic_shots.ps1); sightstate (optic
  name, reflex/magnified, power), twohand dot_seen, the glass counters (composed in 1.5 s, open_glass, glass_arts) and a
  crop of the sighting eye's image round its centre.
- magnifier: a reflex sight plus the magnifier, folded and flipped (D-pad up): power, glass counters, crops.
- accessories: the gun pointed at the floor, an eye shot as given and after a toggle (D-pad up), and the mean picture
  change between them (a laser dot or a light shows as a change).
Writes <out dir>/survey.json (appended per gun) and the pictures under <out dir>/<gun>/. Needs a campaign level with the
mod loaded and BF4 running; no focus. Sets free_hands 0, use_reach 0, holster zones off for the run and restores them.
"""
import argparse
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from camera_probe import command  # noqa: E402

ROOT = os.path.dirname(HERE)
GRIPS = ('Foregrip_Vertical', 'Foregrip_Angled', 'Foregrip_Folding', 'Foregrip_Stubby', 'Foregrip_Potato', 'Foregrip_Ergo', 'Bipod')
REFLEX = ('RX01', 'RX_01', 'Coyotee', 'Kobra', 'PK-AS', 'EOTech', 'Eotech', 'Holo', 'TruBrite', 'HD33', 'Mini')
MAGNIFIED = ('CP1_Prismatic', 'M145', 'PKA', 'ACOG', 'Acog', 'PSO-1', 'PSO1', 'Compact4X', 'Compact4x', 'CL6X', 'VisionKing', 'Vision_King',
             'VariableZoom', 'Variable', 'Hunter', 'Ballistic_Scope', 'Ballistic_scope', 'PKS-07', 'PKS07', 'Rifle_Scope', 'RifleScope', 'LS06')
NIGHT = ('IRNV', 'ATN_Thor', 'ATN-Thor')
ACCESSORIES = ('Flashlight', 'FlashLight', 'Tactical_Light', 'GreenLaser', 'TargetPointer', 'Targetpointer', 'TriBeam', 'PEQ15', 'PistolCombo',
               'Storm', 'Rangefinder', 'CantedIronSights')

HOLD_LEFT = (0.007, -0.214, -0.600)
HOLD_RIGHT = (0.085, -0.222, -0.300)
AWAY_LEFT = (0.25, -0.45, -0.35)
SIGHT_LEFT = (-0.024, -0.158, -0.60)
SIGHT_RIGHT = (0.054, -0.166, -0.30)


def crate_guns():
    text = open(os.path.join(ROOT, 'src', 'weapon', 'gun_traits.cpp'), encoding='utf-8').read()
    return re.findall(r'\{ "(U_[^"]+)", feed::', text)[:51]


def armory_prefixes():
    text = open(os.path.join(ROOT, 'src', 'weapon', 'armory.cpp'), encoding='utf-8').read()
    out = {}
    for gun, ids in re.findall(r'\{ "(U_[^"]+)", "([^"]*)" \}', text):
        names = ids.split()
        if len(names) >= 2:
            prefix = os.path.commonprefix(names)
            out[gun] = prefix[:prefix.rfind('_') + 1]
    return out


def kind_of(suffix):
    for group, names in (('grip', GRIPS), ('night', NIGHT), ('reflex', REFLEX), ('magnifier', ('Magnifier',)), ('magnified', MAGNIFIED),
                         ('accessory', ACCESSORIES)):
        if any(suffix == n or suffix.startswith(n) for n in names):
            return group
    return None


def attachments(gun, prefix):
    reply = command('unlockfind ' + prefix)
    found = {}
    for line in reply.splitlines():
        line = line.strip()
        if not line.startswith(prefix) or ' ' in line:
            continue
        suffix = line[len(prefix):]
        group = kind_of(suffix)
        if group:
            found.setdefault(group, []).append(line)
    for names in found.values():
        names.sort()
    return found


def fake(left, right, yaw=0.0, pitch=0.0):
    command('fakehand %.1f %.1f %.3f %.3f %.3f %.3f %.3f %.3f' % (yaw, pitch, *left, *right))


def give(gun, *ids):
    reply = command(' '.join(('givegun', gun, '0') + ids)).strip()
    time.sleep(3.0)
    return reply


def sightstate():
    s = command('sightstate')
    m = re.search(r'optic=(\S*) reflex=(\d) magnifier=(\d) magnified=(\d) \(([\d.]+)x\).*?power=([\d.]+)', s)
    sel = re.search(r'selected=(\d+)', s)
    weapon = re.search(r'weapon=(\S+)', s)
    if not m:
        return {'raw': s.strip()[:200]}
    return {'weapon': weapon.group(1) if weapon else '', 'optic': m.group(1), 'reflex': int(m.group(2)), 'has_magnifier': int(m.group(3)),
            'magnified': int(m.group(4)), 'catalog_power': float(m.group(5)), 'power': float(m.group(6)),
            'selected': int(sel.group(1)) if sel else -1}


def eye_off():
    t = command('twohand')
    m = re.search(r'off_line_cm=([-\d.]+)/([-\d.]+) along_cm=([-\d.]+)/([-\d.]+)', t)
    return (float(m.group(2)), float(m.group(4))) if m else (99.0, 0.0)


def align(behind=4.0):
    """The sighting eye onto the sight line, behind cm behind its eye point (tools/optic_shots.ps1)."""
    d = [0.0, 0.0, 0.0]
    held = [time.monotonic()]

    def place():
        if time.monotonic() - held[0] > 6.0:  # the pad grip lasts 9 s; the search takes longer
            command('pad 0 0 0 0 9000 0300')
            held[0] = time.monotonic()
        fake((SIGHT_LEFT[0] + d[0], SIGHT_LEFT[1] + d[1], SIGHT_LEFT[2] + d[2]), (SIGHT_RIGHT[0] + d[0], SIGHT_RIGHT[1] + d[1], SIGHT_RIGHT[2] + d[2]))
        time.sleep(0.3)
        return eye_off()

    command('pad 0 0 0 0 9000 0300')
    e = place()
    for _ in range(3):
        d[2] -= (e[1] + behind) / 100.0
        e = place()
    best = e[0]
    for step in (0.02, 0.01, 0.005, 0.0025, 0.0012):
        for _ in range(12):
            improved = False
            for mx, my in ((step, 0), (-step, 0), (0, step), (0, -step)):
                d[0] += mx
                d[1] += my
                t = place()
                if t[0] < best:
                    best, improved = t[0], True
                    break
                d[0] -= mx
                d[1] -= my
            if not improved:
                break
    e = place()
    command('pad 0 0 0 0 9000 0300')
    return e


def glass_counters():
    sc = command('scope')
    tw = command('twohand')
    out = {}
    for key in ('glass_composed', 'glass_no_picture', 'open_glass', 'glass_arts', 'magnifier', 'reticles'):
        m = re.search(key + r'=(\d+)', sc)
        out[key] = int(m.group(1)) if m else None
    m = re.search(r'power=([\d.]+)', sc)
    out['glass_power'] = float(m.group(1)) if m else None
    m = re.search(r'dot_seen=(\d+)/(\d+)', tw)
    out['dot_seen'] = '%s/%s' % (m.group(1), m.group(2)) if m else None
    m = re.search(r'dot_skip=(\S+)', tw)
    out['dot_skip'] = m.group(1) if m else None
    return out


def eye_crop(path, size=700, eye=2):
    cmd = 'eyeshot2' if eye == 2 else 'eyeshot'
    time.sleep(0.6)
    for _ in range(4):
        command('%s %s' % (cmd, path))
        time.sleep(0.35)
    try:
        from PIL import Image
        im = Image.open(path)
        w, h = im.size
        im.crop((w // 2 - size // 2, h // 2 - size // 2, w // 2 + size // 2, h // 2 + size // 2)).resize((350, 350)).save(path)
    except Exception as error:  # noqa: BLE001 - a picture is a bonus, the numbers are the result
        return str(error)
    return None


def shrink(path, size=520):
    try:
        from PIL import Image
        im = Image.open(path)
        im.resize((size, size)).save(path)
    except Exception:  # noqa: BLE001
        pass


def picture_change(a, b):
    try:
        from PIL import Image, ImageChops
        ia, ib = Image.open(a).convert('L'), Image.open(b).convert('L')
        diff = ImageChops.difference(ia, ib)
        hist = diff.histogram()
        changed = sum(hist[25:]) / float(ia.size[0] * ia.size[1])
        return round(changed * 100, 2)
    except Exception:  # noqa: BLE001
        return None


def support():
    a = command('arms')

    def vec(name):
        m = re.search(name + r'=\(([-\d.]+),([-\d.]+),([-\d.]+)\)', a)
        return [float(m.group(k)) for k in (1, 2, 3)] if m else None

    drawn, game = vec('solved_wrist_in_gun'), vec('game_hand_in_gun')
    line = re.search(r'support .*along_now=.*', a)  # 'support sprint=0 along_now=...' since 2026-12-13
    line = line.group(0) if line else ''
    if not drawn or not game or ' held=1 ' not in line:
        return None, line
    off = [drawn[k] - game[k] for k in range(3)]
    return round(sum(x * x for x in off) ** 0.5 * 100, 1), line


def check_grip(gun, grip, folder):
    r = {'id': grip, 'give': give(gun, grip)[:40]}
    fg = command('foregrip')
    m = re.search(r'gun_grip=(\S+) \((\S+)\)', fg)
    r['read_as'] = m.group(1) if m else None
    r['in_tree'] = m.group(2) if m else None
    command('fakehead 0.064 -15')
    command('pad 0 0 0 0 300 0000')
    fake(AWAY_LEFT, HOLD_RIGHT)
    time.sleep(0.5)
    fake((HOLD_LEFT[0], HOLD_LEFT[1], HOLD_LEFT[2] - 0.06), HOLD_RIGHT)
    time.sleep(0.4)
    command('pad 0 0 0 0 9000 0300')
    time.sleep(1.0)
    dist, line = support()
    r['off_hand_cm_from_game'] = dist
    m = re.search(r'game_hand_in_gun=\(([-\d.,]+)\)', line)
    r['game_hand_in_gun'] = m.group(1) if m else None  # where the game's own animation puts the off hand for this grip
    m = re.search(r'foregrip=(\d) on_grip=(\d) held=(\d)', line)
    r['arms'] = m.group(0) if m else line[:80]
    path = os.path.join(folder, 'grip_%s.png' % grip.split('_')[-1])
    command('shot ' + path)
    time.sleep(0.4)
    command('shot ' + path)
    shrink(path)
    r['picture'] = path
    command('pad 0 0 0 0 300 0000')
    fake(AWAY_LEFT, HOLD_RIGHT)
    command('fakehead 0.064')
    time.sleep(0.4)
    return r


def check_optic(gun, optic, folder, extra=()):
    r = {'id': optic, 'give': give(gun, optic, *extra)[:40]}
    r['state'] = sightstate()
    e = align()
    r['eye_off_cm'], r['eye_along_cm'] = e
    before = glass_counters()
    time.sleep(1.5)
    after = glass_counters()
    r['glass'] = after
    if before.get('glass_composed') is not None and after.get('glass_composed') is not None:
        r['composed_in_1_5s'] = after['glass_composed'] - before['glass_composed']
    path = os.path.join(folder, 'optic_%s.png' % optic.split('_', 2)[-1])
    r['crop_error'] = eye_crop(path)
    r['picture'] = path
    return r


def check_magnifier(gun, reflex, magnifier, folder):
    r = {'reflex': reflex, 'magnifier': magnifier}
    folded = check_optic(gun, reflex, folder, (magnifier,))
    r['folded'] = folded
    command('pad 0 0 0 0 150 0301')
    time.sleep(1.0)
    r['flipped_state'] = sightstate()
    e = align()
    r['flipped_eye_off_cm'] = e[0]
    before = glass_counters()
    time.sleep(1.5)
    after = glass_counters()
    r['flipped_glass'] = after
    if before.get('glass_composed') is not None and after.get('glass_composed') is not None:
        r['flipped_composed_in_1_5s'] = after['glass_composed'] - before['glass_composed']
    path = os.path.join(folder, 'magnifier_flipped.png')
    eye_crop(path)
    r['flipped_picture'] = path
    command('pad 0 0 0 0 150 0301')  # fold it back
    time.sleep(0.6)
    return r


def fp_lights():
    m = re.search(r'first-person (\d+)', command('fplight census'))
    return int(m.group(1)) if m else -1


def lit_pixels(on_path, off_path):
    """Laser (green) and light (much brighter) pixels in the on picture that the off one lacks."""
    try:
        import numpy as np
        from PIL import Image
        on = np.asarray(Image.open(on_path).convert('RGB'), dtype=np.int16)
        off = np.asarray(Image.open(off_path).convert('RGB'), dtype=np.int16)

        def green(rgb):
            return (rgb[..., 1] > rgb[..., 0] + 40) & (rgb[..., 1] > rgb[..., 2] + 40)

        def red(rgb):
            return (rgb[..., 0] > rgb[..., 1] + 60) & (rgb[..., 0] > rgb[..., 2] + 60)

        lum = lambda rgb: rgb @ np.array([0.2126, 0.7152, 0.0722])  # noqa: E731
        return {'green': int((green(on) & ~green(off)).sum()), 'red': int((red(on) & ~red(off)).sum()),
                'brighter': int(((lum(on) - lum(off)) > 60).sum())}
    except Exception as error:  # noqa: BLE001
        return {'error': str(error)}


def check_accessory(gun, accessory, folder):
    """The gun turned 30 degrees right at the curtain; the accessory toggled (pad D-pad up, light_probe.py) once."""
    r = {'id': accessory, 'give': give(gun, accessory)[:40]}
    fake(HOLD_LEFT, HOLD_RIGHT, -30.0, 0.0)
    time.sleep(1.2)
    name = accessory.split('_', 2)[-1]
    paths = [os.path.join(folder, 'acc_%s_%s.png' % (name, tag)) for tag in ('given', 'toggled')]
    counts = []
    for i, path in enumerate(paths):
        counts.append(fp_lights())
        for _ in range(3):
            command('shot ' + path)
            time.sleep(0.3)
        if i == 0:
            command('pad 0 0 0 0 300 0001')
            time.sleep(1.2)
    r['fp_lights_given_toggled'] = counts
    on, off = (paths[0], paths[1]) if counts[0] >= counts[1] else (paths[1], paths[0])
    r['lit_pixels'] = lit_pixels(on, off)
    r['toggles'] = counts[0] != counts[1]
    for path in paths:
        shrink(path)
    r['pictures'] = paths
    fake(HOLD_LEFT, HOLD_RIGHT)
    return r


def survey_gun(gun, prefix, out, parts):
    folder = os.path.join(out, gun)
    os.makedirs(folder, exist_ok=True)
    found = attachments(gun, prefix)
    result = {'gun': gun, 'prefix': prefix, 'attachments': found, 'started': time.strftime('%H:%M:%S')}
    result['bare'] = {'give': give(gun)[:40], 'state': sightstate()}
    if 'grips' in parts:
        result['grips'] = [check_grip(gun, g, folder) for g in found.get('grip', []) if not g.endswith('Bipod')]
    if 'optics' in parts:
        result['optics'] = [check_optic(gun, o, folder) for o in found.get('reflex', []) + found.get('magnified', []) + found.get('night', [])]
        command('pad 0 0 0 0 100 0000')
    if 'magnifier' in parts and found.get('magnifier'):
        reflex = (found.get('reflex') or [None])[0]
        if reflex:
            result['magnifier'] = check_magnifier(gun, reflex, found['magnifier'][0], folder)
    if 'accessories' in parts:
        result['accessories'] = [check_accessory(gun, a, folder) for a in found.get('accessory', [])]
    command('pad 0 0 0 0 100 0000')
    result['ended'] = time.strftime('%H:%M:%S')
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('out')
    parser.add_argument('--guns', default='')
    parser.add_argument('--start', default='U_CBJ-MS')
    parser.add_argument('--parts', default='grips,optics,magnifier,accessories')
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)
    guns = [g for g in args.guns.split(',') if g] or crate_guns()
    if not args.guns and args.start in guns:
        guns = guns[guns.index(args.start):]
    prefixes = armory_prefixes()
    parts = set(args.parts.split(','))
    saved = {}
    for name in ('free_hands', 'use_reach'):
        m = re.search(name + r' = (\S+)', command('setting get ' + name))
        saved[name] = m.group(1) if m else '1'
    command('setting set free_hands 0')
    command('setting set use_reach 0')
    command('holster zones off')
    command('fakehead 0.064')
    log = os.path.join(args.out, 'survey.json')
    try:
        for gun in guns:
            prefix = prefixes.get(gun, gun + '_')
            print('### %s (%s) %s' % (gun, prefix, time.strftime('%H:%M:%S')), flush=True)
            try:
                result = survey_gun(gun, prefix, args.out, parts)
            except Exception as error:  # noqa: BLE001 - one gun's failure must not end the run
                result = {'gun': gun, 'error': repr(error)}
            with open(log, 'a', encoding='utf-8') as f:
                f.write(json.dumps(result) + '\n')
            print('    %s' % json.dumps({k: (len(v) if isinstance(v, list) else v) for k, v in result.get('attachments', {}).items()}), flush=True)
    finally:
        command('pad 0 0 0 0 100 0000')
        command('foregrip auto')
        command('holster zones on')
        for name, value in saved.items():
            command('setting set %s %s' % (name, value))
        command('fakehand off')
        command('fakehead off')
        print('restored', flush=True)


if __name__ == '__main__':
    main()
