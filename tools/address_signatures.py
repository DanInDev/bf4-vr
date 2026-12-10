"""Byte signatures for every engine address the mod uses (local analysis only).

    python -E -P tools/address_signatures.py <reference dump.exe> [--check <other dump.exe>...] [--write]

Reads tools/game_addresses.txt (addresses in the reference build, 179547). For a "code" entry the
signature is the instruction bytes at the address; for a "data" entry it is an instruction that
references the address RIP-relative. RIP displacements and relative branch targets are masked, and
each signature grows until it is unique in the reference image's code. --check finds every signature
in other dumps (it must be unique there too) and prints where each address moved. --write writes
src/core/game_signatures.inc, which src/core/game_addresses.cpp searches in the running game.
Dumps are memory images (file offset = RVA), as pipe `dump` writes them.
"""
import argparse
import os
import struct

import capstone
import numpy as np

BASE = 0x140000000
HERE = os.path.dirname(os.path.abspath(__file__))
MANIFEST = os.path.join(HERE, 'game_addresses.txt')
OUTPUT = os.path.join(HERE, '..', 'src', 'core', 'game_signatures.inc')

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True


def text_range(image):
    pe = struct.unpack_from('<I', image, 0x3C)[0]
    sections = struct.unpack_from('<H', image, pe + 6)[0]
    optional = struct.unpack_from('<H', image, pe + 20)[0]
    table = pe + 24 + optional
    lo = hi = None
    for i in range(sections):
        name = image[table + i * 40:table + i * 40 + 8].rstrip(b'\0')
        size, rva = struct.unpack_from('<II', image, table + i * 40 + 8)
        # .text and the "ctr" section after it (more game code, e.g. getType functions); not the DRM's .ooa.
        if name in (b'.text', b'ctr'):
            lo = rva if lo is None else min(lo, rva)
            hi = rva + size if hi is None else max(hi, rva + size)
    if lo is None:
        raise SystemExit('no .text section')
    return lo, hi


class Image:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        self.text = text_range(self.data)

    def find(self, pattern, mask, limit=2, window=None):
        """Offsets where pattern matches (mask False = any byte), at most `limit`."""
        lo, hi = window or self.text
        lo, hi = max(lo, self.text[0]), min(hi, self.text[1])
        # Anchor: the longest run of fixed bytes.
        best, start, run = (0, 0), None, 0
        for i, fixed in enumerate(list(mask) + [False]):
            if fixed:
                start = i if run == 0 else start
                run += 1
                if run > best[0]:
                    best = (run, start)
            else:
                run = 0
        length, anchor_at = best
        anchor = bytes(pattern[anchor_at:anchor_at + length])
        found = []
        at = self.data.find(anchor, lo + anchor_at, hi)
        while at != -1:
            begin = at - anchor_at
            if begin + len(pattern) <= hi and all(
                    not m or self.data[begin + k] == b for k, (b, m) in enumerate(zip(pattern, mask))):
                found.append(begin)
                if len(found) >= limit:
                    break
            at = self.data.find(anchor, at + 1, hi)
        return found


def instructions(image, offset, count_bytes):
    """(offset, length, masked positions, rip disp position or None) for instructions from offset."""
    out = []
    for ins in md.disasm(image.data[offset:offset + count_bytes + 16], BASE + offset):
        masked = set()
        disp_at = None
        if ins.disp_size == 4 and 'rip' in ins.op_str:
            disp_at = ins.disp_offset
            masked.update(range(ins.disp_offset, ins.disp_offset + 4))
        if (ins.group(capstone.CS_GRP_JUMP) or ins.group(capstone.CS_GRP_CALL)) and ins.imm_size == 4:
            masked.update(range(ins.imm_offset, ins.imm_offset + 4))
        out.append((ins.address - BASE, ins.size, masked, disp_at))
        if ins.address - BASE - offset >= count_bytes:
            break
    return out


def signature(image, offset, minimum=16, maximum=96):
    """(pattern, mask) from offset, grown until unique in the image's code; None if never unique."""
    pattern, mask = bytearray(), []
    for ins_at, size, masked, _ in instructions(image, offset, maximum):
        pattern += image.data[ins_at:ins_at + size]
        mask += [k not in masked for k in range(size)]
        if sum(mask) >= minimum and len(image.find(pattern, mask)) == 1:
            return bytes(pattern), mask
        if len(pattern) >= maximum:
            break
    return None


def references(image, target, limit=40):
    """Instruction offsets with a RIP-relative operand pointing at target, with the disp position."""
    lo, hi = image.text
    raw = np.frombuffer(image.data, dtype=np.uint8)
    sites = []
    for extra in (0, 1, 2, 4):  # immediate bytes after the displacement
        for align in range(4):
            first = lo + align
            count = (hi - first - 4) // 4
            words = raw[first:first + count * 4].view('<i4').astype(np.int64)
            positions = first + np.arange(count, dtype=np.int64) * 4
            hits = positions[positions + 4 + extra + words == target - BASE]
            for p in hits.tolist():
                for back in range(1, 8):
                    start = p - back
                    for ins in md.disasm(image.data[start:start + 16], BASE + start, 1):
                        if ins.disp_size == 4 and 'rip' in ins.op_str and ins.disp_offset == back \
                                and ins.address + ins.size + ins.disp == target:
                            sites.append((start, back, ins.size))
                        elif ins.mnemonic in ('call', 'jmp') and ins.imm_size == 4 and ins.imm_offset == back \
                                and ins.size == back + 4 and ins.operands[0].imm == target:
                            sites.append((start, back, ins.size))
                    if sites and sites[-1][0] == start:
                        break
    sites = sorted(set(sites))
    return sites[:limit]


def load_manifest():
    entries = []
    for line in open(MANIFEST, encoding='utf-8'):
        line = line.split('#', 1)[0].split()
        if len(line) == 3:
            entries.append((line[1], line[0], int(line[2], 0), None))
        elif len(line) == 5 and line[3] == 'via':
            entries.append((line[1], line[0], int(line[2], 0), int(line[4], 0)))
        elif len(line) == 4 and line[0] == 'class':
            entries.append((line[1], 'class', int(line[2], 0), line[3]))
    return entries


def qword(image, address):
    offset = address - BASE
    if offset < 0 or offset + 8 > len(image.data):
        return 0
    return struct.unpack_from('<Q', image.data, offset)[0]


def class_vtable(image, head_global, class_name):
    """The vtable whose slot 0 is the class's getType (lea rax,[TypeInfo]; ret), through the type list
    (TypeInfo +0x00 info -> +0x00 name, +0x08 next). (address or None, note)"""
    wanted = class_name.encode()
    t, steps, typeinfo = qword(image, head_global), 0, None
    while t and steps < 20000:
        name_at = qword(image, qword(image, t)) - BASE
        if 0 <= name_at < len(image.data) and image.data[name_at:name_at + len(wanted) + 1] == wanted + b'\0':
            typeinfo = t
            break
        t, steps = qword(image, t + 8), steps + 1
    if not typeinfo:
        return None, f'{class_name} not in the type list'
    lo, hi = image.text
    functions = []
    at = image.data.find(b'\x48\x8d\x05', lo, hi)
    while at != -1:
        if image.data[at + 7] == 0xC3 and at + 7 + struct.unpack_from('<i', image.data, at + 3)[0] == typeinfo - BASE:
            functions.append(BASE + at)
        at = image.data.find(b'\x48\x8d\x05', at + 1, hi)
    raw = np.frombuffer(image.data[:len(image.data) // 8 * 8], dtype='<u8')
    vtables = []
    for fn in functions:
        for index in np.nonzero(raw == fn)[0].tolist():
            if not (lo <= index * 8 < hi):
                vtables.append(BASE + index * 8)
    if len(vtables) != 1:
        return None, f'{class_name}: {len(vtables)} vtables'
    return vtables[0], 'unique'


def resolve(image, entry, head_global=None):
    """Where an entry lands in an image: (address or None, note)."""
    if entry['kind'] == 'class':
        if head_global is None:
            return None, 'no type list head'
        return class_vtable(image, head_global, entry['class'])
    hits = image.find(entry['pattern'], entry['mask'], limit=2)
    if len(hits) != 1:
        return None, f'{len(hits)} matches'
    at = hits[0]
    if entry['kind'] == 'code':
        return BASE + at + entry['delta'], 'unique'
    disp = struct.unpack_from('<i', image.data, at + entry['disp_at'])[0]
    return BASE + at + entry['ins_end'] + disp + entry['delta'], 'unique'


def build(reference):
    entries, problems = [], []
    for name, kind, address, extra in load_manifest():
        entry = dict(name=name, kind=kind, address=address, pattern=b'', mask=[], delta=0, disp_at=-1, ins_end=0, site=0, cls='')
        if kind == 'class':
            entry.update(cls=extra, **{'class': extra})
            entries.append(entry)
            continue
        anchor = extra if extra is not None else address
        entry['delta'] = address - anchor
        if kind == 'code':
            sig = signature(reference, anchor - BASE)
            if not sig:
                problems.append(f'{name}: no unique signature at {anchor:#x}')
                continue
            entry.update(pattern=sig[0], mask=sig[1], site=anchor)
            entries.append(entry)
            continue
        for start, back, size in references(reference, anchor):
            sig = signature(reference, start)
            if sig:
                entry.update(pattern=sig[0], mask=sig[1], disp_at=back, ins_end=size, site=BASE + start)
                entries.append(entry)
                break
        else:
            problems.append(f'{name}: no referencing instruction with a unique signature for {anchor:#x}')
    return entries, problems


def write(entries):
    lines = ['// Generated by tools/address_signatures.py from tools/game_addresses.txt and the 179547 dump: do not edit.',
             '// name, kind (0 code, 1 RIP operand or call target, 2 class vtable), address in 179547, signature (?? = any',
             '// byte) or class name, what to add to the place found, disp offset, instruction length, the signature\'s place in 179547.']
    for e in entries:
        if e['kind'] == 'class':
            text, kind = e['cls'], 2
        else:
            text = ' '.join(f'{b:02X}' if m else '??' for b, m in zip(e['pattern'], e['mask']))
            kind = 0 if e['kind'] == 'code' else 1
        lines.append(f'{{ "{e["name"]}", {kind}, 0x{e["address"]:X}, "{text}", {e["delta"]}, {e["disp_at"]}, {e["ins_end"]}, 0x{e["site"]:X} }},')
    with open(OUTPUT, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('reference')
    parser.add_argument('--check', nargs='*', default=[])
    parser.add_argument('--write', action='store_true')
    args = parser.parse_args()
    reference = Image(args.reference)
    entries, problems = build(reference)
    head_entry = next((e for e in entries if e['name'] == 'type_list_head'), None)
    images = [('reference', reference)] + [(os.path.basename(path), Image(path)) for path in args.check]
    heads = {}
    for label, image in images:
        heads[label] = resolve(image, head_entry)[0] if head_entry else None
    failed = len(problems)
    for e in entries:
        line = f'{e["name"]:32} {e["kind"]:5} {e["address"]:#x}'
        for label, image in images:
            moved, note = resolve(image, e, heads[label])
            if label == 'reference':
                if moved != e['address']:
                    line += f'  REFERENCE MISMATCH ({note})'
                    failed += 1
            elif moved is None:
                line += f'  {label}: {note}'
                failed += 1
            else:
                line += f'  -> {moved:#x} ({moved - e["address"]:+d})'
        print(line)
    for problem in problems:
        print('PROBLEM', problem)
    print(f'{len(entries)} entries, {failed} problems')
    if args.write:
        write(entries)
        print('written', os.path.normpath(OUTPUT))
    raise SystemExit(1 if failed else 0)


if __name__ == '__main__':
    main()
