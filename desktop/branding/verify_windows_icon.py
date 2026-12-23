"""Verify that every packaged Windows icon equals its authored ICO image bytes."""
import ctypes, struct, sys
from ctypes import wintypes
from pathlib import Path
if sys.platform!='win32': raise SystemExit('This check requires Windows.')
k=ctypes.WinDLL('kernel32', use_last_error=True)
k.LoadLibraryExW.argtypes=[wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
k.LoadLibraryExW.restype=wintypes.HMODULE
k.FindResourceW.argtypes=[wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p]
k.FindResourceW.restype=ctypes.c_void_p
k.SizeofResource.argtypes=[wintypes.HMODULE,ctypes.c_void_p]
k.SizeofResource.restype=wintypes.DWORD
k.LoadResource.argtypes=[wintypes.HMODULE,ctypes.c_void_p]
k.LoadResource.restype=ctypes.c_void_p
k.LockResource.argtypes=[ctypes.c_void_p]
k.LockResource.restype=ctypes.c_void_p
k.FreeLibrary.argtypes=[wintypes.HMODULE]
def blob(module,name,kind):
    h=k.FindResourceW(module,name,kind)
    if not h: raise ctypes.WinError(ctypes.get_last_error())
    return ctypes.string_at(k.LockResource(k.LoadResource(module,h)), k.SizeofResource(module,h))
def main():
    ico=(Path(__file__).resolve().parent/'scrcpy-studio.ico').read_bytes()
    exe=k.LoadLibraryExW(str(Path(sys.argv[1]).resolve()),None,2)
    if not exe: raise ctypes.WinError(ctypes.get_last_error())
    try:
        group=blob(exe,1,14)
        assert ico[:6]==group[:6], 'Group icon count/type mismatch'
        n=struct.unpack_from('<H',ico,4)[0]
        sizes=[]
        for i in range(n):
            g=6+14*i; e=6+16*i
            assert group[g:g+4]==ico[e:e+4]
            l,off=struct.unpack_from('<II',ico,e+8)
            rid=struct.unpack_from('<H',group,g+12)[0]
            assert ico[off:off+l]==blob(exe,rid,3), 'Embedded image mismatch'
            sizes.append(ico[e] or 256)
        print('Windows EXE icon verified at', ', '.join(map(str,sizes)), 'px')
    finally: k.FreeLibrary(exe)
if __name__=='__main__': main()
