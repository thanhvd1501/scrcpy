"""Resample only, preserving the complete supplied square artwork and alpha."""
from pathlib import Path
from PIL import Image

d=Path(__file__).resolve().parent
with Image.open(d/'scrcpy-studio-original.png') as src:
    if src.width!=src.height or src.width<256: raise ValueError("Expected square source of at least 256 px")
    icon=src.convert("RGBA")
    small=icon.resize((256,256),Image.Resampling.LANCZOS)
    small.save(d/'scrcpy-studio-256.png',optimize=True)
    small.save(d/'scrcpy-studio.ico',sizes=[(n,n) for n in (16,20,24,32,40,48,64,96,128,256)])
