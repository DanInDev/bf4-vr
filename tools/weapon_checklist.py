"""Writes the README's weapon checklist (#77) from src/weapon/gun_traits.cpp (each crate gun's handling), the
display names in docs/weapons.md and the headset status below.

python -E -P tools/weapon_checklist.py           rewrites the block between the markers in README.md
python -E -P tools/weapon_checklist.py --check   exit 1 when README.md is out of date

The headset status is kept here by hand: change a gun's mark when a headset check confirms it (docs/HEADSET-TESTS.md).
Owner's colour code (#77, 2026-11-16): green = implemented, fully done in VR; yellow = usable, but generic or with gaps;
no mark = untested in the headset.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BEGIN = '<!-- weapon-checklist:begin (tools/weapon_checklist.py) -->'
END = '<!-- weapon-checklist:end -->'

GREEN, YELLOW, NONE = '\U0001F7E2', '\U0001F7E1', '⚪'

# Unlock name -> (mark, note). Only what a headset session has shown; everything else is untested.
HEADSET = {
    'U_AK12': (GREEN, ''),
    'U_SCAR-H': (YELLOW, 'reload and palming: retest'),
    'U_M416': (YELLOW, 'reflex sight works'),
    'U_UMP45': (YELLOW, 'no red dot in its RX01 [#143]'),
    'U_MagpulPDR': (YELLOW, 'no red dot [#143]'),
    'U_Type88': (YELLOW, 'PKA picture lost after a switch [#164]'),
    'U_MX4': (YELLOW, '[#112]'),
    'U_AK5C': (YELLOW, '[#100]'),
    'U_MK11': (YELLOW, '[#129]'),
    'U_SV98': (YELLOW, '[#131]'),
    'U_MP412Rex': (YELLOW, '[#132]'),
    'U_GalilACE52': (YELLOW, 'magazine in the hand [#141]'),
}

GADGETS = [
    ('M67 grenade', YELLOW, 'thrown by hand; taking it from the belt is fiddly [#84]'),
    ('Knife', YELLOW, 'held and stabbed by hand; the attack twirls it [#76]'),
    ('C4', YELLOW, 'placed and thrown by hand; wonky'),
    ('M320', NONE, 'reloaded by hand; headset check open'),
]

FEED = {'box': 'box magazine', 'rock': 'rock-in magazine', 'top': 'top magazine', 'drum': 'drum', 'tube': 'tube, shell by shell',
        'belt': 'belt and feed cover', 'cylinder': 'cylinder, speedloader'}
CYCLE = {'pump': 'pump', 'bolt': 'bolt action', 'double_action': 'double action', 'none': ''}
RELEASE = {'button': 'release button', 'lever': 'lever', 'none': ''}


def traits():
    text = (ROOT / 'src/weapon/gun_traits.cpp').read_text(encoding='utf-8')
    block = text[text.index('crate[] = {'):text.index('other_rock[]')]
    classes, current = [], None
    for line in block.splitlines():
        line = line.strip()
        m = re.match(r'//\s*(\w[\w ]*)$', line)
        if m:
            current = (m.group(1), [])
            classes.append(current)
            continue
        m = re.match(r'\{\s*"([^"]+)",\s*feed::(\w+),\s*release::(\w+),\s*(\w+),\s*(\w+),\s*cycle::(\w+)', line)
        if m and current:
            current[1].append(m.groups())
    return classes


def names():
    out = {}
    for line in (ROOT / 'docs/weapons.md').read_text(encoding='utf-8').splitlines():
        m = re.match(r'\| ([^|]+?) \| `(U_[^`]+)` \|', line)
        if m:
            out[m.group(2)] = m.group(1)
    return out


def link(note):
    return re.sub(r'\[#(\d+)\]', r'([#\1](https://github.com/DanInDev/bf4-vr/issues/\1))', note)


def block():
    display = names()
    rows = ['%s implemented, fully done in VR | %s usable, with gaps | %s not checked in the headset yet. Every crate gun has its '
            'own handling built (the mechanism below, checked on the monitor); the mark says what the headset has confirmed.'
            % (GREEN, YELLOW, NONE), '', '| Class | Gun | In VR | Handling |', '| --- | --- | --- | --- |']
    for cls, guns in traits():
        for unlock, feed, release, _hold, _ambi, cycle in guns:
            mark, note = HEADSET.get(unlock, (NONE, ''))
            parts = [FEED.get(feed, feed)] + [p for p in (RELEASE.get(release, ''), CYCLE.get(cycle, '')) if p]
            cell = mark + (' ' + link(note) if note else '')
            rows.append('| %s | %s | %s | %s |' % (cls, display.get(unlock, unlock), cell, ', '.join(parts)))
    for name, mark, note in GADGETS:
        rows.append('| Gadget | %s | %s | %s |' % (name, mark + ' ' + link(note), ''))
    return '\n'.join(rows)


def main():
    readme = ROOT / 'README.md'
    text = readme.read_text(encoding='utf-8')
    if BEGIN not in text or END not in text:
        print('README.md has no checklist markers')
        return 1
    head, rest = text.split(BEGIN, 1)
    _, tail = rest.split(END, 1)
    new = head + BEGIN + '\n' + block() + '\n' + END + tail
    if '--check' in sys.argv:
        if new != text:
            print('README.md weapon checklist is out of date: run tools/weapon_checklist.py')
            return 1
        print('README.md weapon checklist matches')
        return 0
    readme.write_text(new, encoding='utf-8', newline='')
    print('README.md weapon checklist written')
    return 0


if __name__ == '__main__':
    sys.exit(main())
