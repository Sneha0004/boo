"""Builds Boo.exe, on Windows, Mac or Linux.   pip install ziglang   then   python build.py"""
import subprocess, sys, pathlib
here = pathlib.Path(__file__).parent; out = here / 'build'; out.mkdir(exist_ok=True)
zig = [sys.executable, '-m', 'ziglang']
subprocess.check_call(zig + ['rc', '/:auto-includes', 'gnu', '/fo', str(out/'Boo.res'), str(here/'res'/'Boo.rc')])
subprocess.check_call(zig + ['c++', '-target', 'x86_64-windows-gnu', '-std=c++20', '-Os', '-s', '-municode', '-Wall',
    '-DUNICODE', '-D_UNICODE', '-DNTDDI_VERSION=0x0A000006', '-fno-exceptions', '-fno-rtti',
    *map(str, sorted((here/'src').glob('*.cpp'))), str(out/'Boo.res'), '-o', str(out/'Boo.exe'), '-Wl,--subsystem,windows',
    *('-l'+l for l in 'user32 gdi32 shell32 ole32 oleaut32 advapi32 dwmapi shcore wtsapi32 uuid winhttp crypt32 d2d1 dwrite'.split())])
print('Built', out/'Boo.exe', (out/'Boo.exe').stat().st_size // 1024, 'KB')
