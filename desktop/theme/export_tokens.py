"""Export portable CSS tokens from the runtime QML singleton. Stdlib only."""
from pathlib import Path
import re
import sys

ROOT=Path(__file__).resolve().parents[1]
def export():
    qml=(ROOT/'qml'/'GlassTheme.qml').read_text(encoding='utf-8')
    lines=['/* Generated from qml/GlassTheme.qml. Run: python desktop/theme/export_tokens.py */', ':root {']
    for kind,key,val in re.findall(r'readonly property (color|int|real) (\w+): ([^\n]+)',qml):
        name=re.sub(r'(?<!^)([A-Z])',r'-\1',key).lower()
        v=val.strip().strip('"')
        if kind=='color' and len(v)==9: v='#'+v[3:]+v[1:3]
        if key.endswith('Radius') or key=='frostPx': v+='px'
        if key=='motionMs': v+='ms'
        lines.append(f'  --glass-{name}: {v};')
    lines += [
        '  --glass-canvas-gradient: radial-gradient(ellipse at 4% 17%, var(--glass-ambient-cyan), transparent 62%), radial-gradient(ellipse at 70% 18%, var(--glass-ambient-blue), transparent 58%), radial-gradient(ellipse at 89% 77%, var(--glass-ambient-indigo), transparent 65%), linear-gradient(135deg, var(--glass-canvas-start), var(--glass-canvas-end));',
        '  --glass-backdrop: blur(var(--glass-frost-px)) saturate(var(--glass-saturation));',
        '  --glass-bevel: inset 0 1px 1px var(--glass-edge);',
        '  --glass-focus-ring: 0 0 0 2px var(--glass-accent);', '}','']
    return '\n'.join(lines)
if __name__=='__main__':
    p=ROOT/'theme'/'liquid-glass.css'
    if '--check' in sys.argv:
        if not p.exists() or p.read_text(encoding='utf-8')!=export(): raise SystemExit('CSS export is stale')
    else: p.write_text(export(),encoding='utf-8',newline='\n')
