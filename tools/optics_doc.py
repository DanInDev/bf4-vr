"""Writes the optic catalog table of docs/optics.md from src/weapon/optic_catalog.cpp (O1).

python -E -P tools/optics_doc.py          rewrites the table between the markers in docs/optics.md
python -E -P tools/optics_doc.py --check  exit 1 when docs/optics.md is out of date (the gate's habit)
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / "src" / "weapon" / "optic_catalog.cpp"
DOC = ROOT / "docs" / "optics.md"
BEGIN = "<!-- optic catalog: tools/optics_doc.py -->"
END = "<!-- end of optic catalog -->"
FIELDS = ["key", "name", "kind", "power", "power_known", "sp_power", "clear_at_hip", "field", "exit_pupil", "eye_relief", "eyepiece",
          "eyepiece_radius", "eyepiece_known", "glass", "glass_known", "zoom_card", "zoom_card_known", "evidence", "vision"]


def split_top(text):
    parts, depth, quote, current = [], 0, False, ""
    for i, ch in enumerate(text):
        if ch == '"' and (i == 0 or text[i - 1] != "\\"):
            quote = not quote
        if not quote and ch == "," and depth == 0:
            parts.append(current.strip())
            current = ""
            continue
        current += ch
    if current.strip():
        parts.append(current.strip())
    return parts


def records():
    text = SOURCE.read_text(encoding="utf-8")
    body = text[text.index("catalog[] = {") + len("catalog[] = {"):text.index("// clang-format on")]
    body = "\n".join(line for line in body.splitlines() if not line.strip().startswith("//"))
    out = []
    for block in re.findall(r"\{\s*(\"[^{}]*?)\}\s*,", body, re.S):
        values = split_top(" ".join(block.split()))
        # Adjacent string literals ("a" "b") are one string.
        values = [re.sub(r'"\s+"', "", v) for v in values]
        if len(values) == len(FIELDS) - 1:
            values.append("optic_vision::day")
        if len(values) != len(FIELDS):
            raise SystemExit(f"optic_catalog.cpp: a row with {len(values)} fields: {values[:2]}")
        out.append(dict(zip(FIELDS, values)))
    return out


def number(value, unit=1.0, digits=2):
    value = value.rstrip("f")
    try:
        v = float(value) * unit
    except ValueError:
        return value
    return "-" if v == 0 else f"{v:.{digits}f}".rstrip("0").rstrip(".")


def table():
    rows = ["| Optic | Kind | Power (nominal) | Campaign zoom data | Field | Exit pupil mm | Eye relief cm | Eyepiece cm ahead / radius | Glass in the eye render | Zoom model | Evidence |",
            "| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |"]
    for r in records():
        known = lambda k: r[k].split("::")[-1] if "::" in r[k] else r[k]
        kind = r["kind"].split("::")[-1]
        vision = r["vision"].split("::")[-1]
        if vision != "day":
            kind += ", " + {"night": "night vision", "thermal": "thermal"}.get(vision, vision)
        eyepiece = "-" if known("eyepiece_known") == "open" else f"{number(r['eyepiece'], 100, 1)} / {number(r['eyepiece_radius'], 100, 2)} ({known('eyepiece_known')})"
        glass = r["glass"].strip('"') or "-"
        zoom = "-" if known("zoom_card_known") == "open" else ("a black card: the hip model is drawn" if r["zoom_card"] == "true" else "the optic") + f" ({known('zoom_card_known')})"
        rows.append(f"| {r['name'].strip(chr(34))} (`{r['key'].strip(chr(34))}`) | {kind}{', clear at the hip' if r['clear_at_hip'] == 'true' else ''} | "
                    f"{number(r['power'])} ({known('power_known')}) | {number(r['sp_power'])} | {number(r['field'], 1, 2)} | {number(r['exit_pupil'], 2000, 1)} | {number(r['eye_relief'], 100, 1)} | "
                    f"{eyepiece} | {glass} ({known('glass_known')}) | {zoom} | {r['evidence'].strip(chr(34)) or '-'} |")
    return "\n".join(rows)


def main():
    doc = DOC.read_text(encoding="utf-8")
    start, stop = doc.index(BEGIN) + len(BEGIN), doc.index(END)
    new = doc[:start] + "\n" + table() + "\n" + doc[stop:]
    if "--check" in sys.argv:
        if new != doc:
            print("docs/optics.md is out of date: run python -E -P tools/optics_doc.py")
            return 1
        print("docs/optics.md matches the catalog")
        return 0
    DOC.write_text(new, encoding="utf-8", newline="\n")
    print(f"docs/optics.md: {len(records())} optics")
    return 0


if __name__ == "__main__":
    sys.exit(main())
