"""Enforce the layer rule (DESIGN.md §5.1) on #include lines.

  common/   may include: std only
  engine/   may include: std, common, its own headers
  ui/       may include: std, common, engine, its own headers
  platform/ may include: std, SDL, RtMidi, common, engine, its own headers
  app/      may include: std, everything in tracker/*; SDL only via <SDL3/SDL_main.h>

Usage: python tools/check_layers.py [repo_root]   (exit code 1 on violation)
"""
import pathlib, re, sys

INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)

# layer -> (forbidden include prefixes, allowed exceptions)
RULES = {
    'common':   (['SDL', 'RtMidi', 'tracker/engine/', 'tracker/ui/', 'tracker/platform/', 'tracker/app/'], []),
    'engine':   (['SDL', 'RtMidi', 'tracker/ui/', 'tracker/platform/', 'tracker/app/'], []),
    'ui':       (['SDL', 'RtMidi', 'tracker/platform/', 'tracker/app/'], []),
    'platform': (['tracker/ui/', 'tracker/app/'], []),
    'app':      (['SDL', 'RtMidi'], ['SDL3/SDL_main.h']),
}
EXTS = {'.h', '.hpp', '.c', '.cpp', '.inl'}

def main(root: pathlib.Path) -> int:
    bad = []
    for layer, (forbidden, allowed) in RULES.items():
        base = root / layer
        if not base.is_dir():
            continue
        for f in sorted(base.rglob('*')):
            if f.suffix not in EXTS:
                continue
            for inc in INCLUDE.findall(f.read_text(encoding='utf-8', errors='replace')):
                if inc in allowed:
                    continue
                if any(inc.startswith(p) for p in forbidden):
                    bad.append(f'{f.relative_to(root)}: {layer}/ must not include <{inc}>')
    for line in bad:
        print(line)
    print(f'layer check: {"FAILED" if bad else "OK"} ({len(bad)} violation(s))')
    return 1 if bad else 0

if __name__ == '__main__':
    sys.exit(main(pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else '.').resolve()))
