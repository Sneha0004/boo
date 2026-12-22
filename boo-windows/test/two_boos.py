"""Two real Boos and the real server on this computer. Usage: two_boos.py <folder for pictures>"""
import ctypes as C, os, pathlib, shutil, subprocess, sys, time
from ctypes import wintypes as W
from PIL import Image
u, g, k = C.WinDLL('user32', use_last_error=True), C.windll.gdi32, C.windll.kernel32
u.SetProcessDpiAwarenessContext(C.c_void_p(-4))
for f, r, a in [(u.FindWindowW, W.HWND, [W.LPCWSTR]*2), (u.FindWindowExW, W.HWND, [W.HWND, W.HWND, W.LPCWSTR, W.LPCWSTR]), (u.SendMessageW, C.c_ssize_t, [W.HWND, W.UINT, W.WPARAM, C.c_void_p]),
                (u.PostMessageW, W.BOOL, [W.HWND, W.UINT, W.WPARAM, W.LPARAM]), (u.GetWindowDC, W.HDC, [W.HWND]), (u.PrintWindow, W.BOOL, [W.HWND, W.HDC, W.UINT]),
                (g.CreateCompatibleDC, W.HDC, [W.HDC]), (g.CreateCompatibleBitmap, W.HBITMAP, [W.HDC, C.c_int, C.c_int]), (g.SelectObject, W.HGDIOBJ, [W.HDC, W.HGDIOBJ]),
                (g.GetDIBits, C.c_int, [W.HDC, W.HBITMAP, W.UINT, W.UINT, C.c_void_p, C.c_void_p, W.UINT])]: f.restype, f.argtypes = r, a
root = pathlib.Path(__file__).resolve().parents[2]; out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
TRY = pathlib.Path(os.environ['LOCALAPPDATA']) / 'Boo try' / 'Test A-Test B'; A, B = 'Test A', 'Test B'; SEND, AGAIN, QUIT = 12, 13, 11
def pid(w): p = W.DWORD(); u.GetWindowThreadProcessId(w, C.byref(p)); return p.value
def main(n): return u.FindWindowW('BooMain', 'Boo ' + n)
def windows(n, cls):
    p, w, r = pid(main(n)), None, []
    while w := u.FindWindowExW(None, w, cls, None):
        if pid(w) == p and u.IsWindowVisible(w): r.append(w)
    return r
def wait(what, f, limit=12):
    t = time.time()
    while time.time() - t < limit:
        if r := f(): return r
        time.sleep(.02)
    raise AssertionError('never happened: ' + what)
def rect(w): r = W.RECT(); u.GetWindowRect(w, C.byref(r)); return r.left, r.top, r.right, r.bottom
def picture(w, name):
    l, t, r, b = rect(w); W_, H = r-l, b-t; dc = u.GetWindowDC(w); m = g.CreateCompatibleDC(dc); bm = g.CreateCompatibleBitmap(dc, W_, H); g.SelectObject(m, bm)
    assert u.PrintWindow(w, m, 2)
    head = (C.c_uint32*10)(40, W_, (-H) & 0xffffffff, 1 | 32 << 16); buf = C.create_string_buffer(W_*H*4); g.GetDIBits(m, bm, 0, H, buf, head, 0)
    im = Image.frombuffer('RGBA', (W_, H), buf, 'raw', 'BGRA', 0, 1); im.convert('RGB').save(out / (name + '.png')); return im
def write(n, text, shot=None):
    u.PostMessageW(main(n), 0x111, SEND, 0)
    p = wait('message window', lambda: windows(n, 'BooPrompt'))[0]; f = u.FindWindowExW(p, None, 'RICHEDIT50W', None)
    u.SendMessageW(f, 0xC, 0, C.cast(C.c_wchar_p(text), C.c_void_p)); time.sleep(.3)
    if shot: picture(p, shot)
    u.PostMessageW(f, 0x100, 13, 0); wait('message window closing', lambda: not windows(n, 'BooPrompt'))
def bubble(n, limit=12): return wait('bubble at ' + n, lambda: windows(n, 'BooBubble'), limit)[0]
def click(n): time.sleep(.8); u.PostMessageW(windows(n, 'BooBubble')[0], 0x202, 0, 0)
def gone(n): wait('bubble closing', lambda: not windows(n, 'BooBubble'))
def cpu(n):
    h = k.OpenProcess(0x1000, False, pid(main(n))); t = [C.c_ulonglong() for _ in range(4)]; k.GetProcessTimes(W.HANDLE(h), *map(C.byref, t)); k.CloseHandle(W.HANDLE(h)); return (t[2].value + t[3].value) / 1e7
for n in (A, B): shutil.rmtree(pathlib.Path(os.environ['LOCALAPPDATA']) / ('Boo ' + n), ignore_errors=True)
shutil.rmtree(TRY, ignore_errors=True)
run = subprocess.Popen(['node', str(root / 'try-messages.mjs'), A, B])
try:
    wait('both Boos', lambda: main(A) and main(B), 30); time.sleep(2.5)
    start = time.time(); write(A, 'Good morning! 👻❤️ सुप्रभात\nDid you sleep well?', '1-writing')
    w = bubble(B); print(f'arrived and shown {time.time()-start:.1f} s after opening the message window'); time.sleep(.3); picture(w, '2-bubble')
    time.sleep(3); ghost = rect(windows(B, 'BooPicture')[0]); b = rect(w); print('Boo', ghost, 'bubble', b)
    assert b[0] < ghost[2] + 40 and b[2] > ghost[0] - 40, 'bubble is not beside Boo'
    p = windows(B, 'BooPicture')[0]; a, c = picture(p, 'boo'), picture(w, '2-bubble'); r, b = rect(p), rect(w); l, t = min(r[0], b[0]), min(r[1], b[1])
    both = Image.new('RGBA', (max(r[2], b[2]) - l, max(r[3], b[3]) - t), (96, 120, 140, 255)); both.alpha_composite(a, (r[0]-l, r[1]-t)); both.alpha_composite(c, (b[0]-l, b[1]-t)); both.convert('RGB').save(out / 'together.png')
    click(B); gone(B); picture(bubble(A), '3-read'); print('sender was told'); gone(A)
    u.PostMessageW(main(B), 0x111, AGAIN, 0); bubble(B); click(B); gone(B); print('shown again on request')
    old = main(B); u.PostMessageW(old, 0x111, QUIT, 0); wait('B quitting', lambda: not main(B))
    write(A, 'You were away. ' * 30); write(A, 'second')
    subprocess.Popen([str(root / 'boo-windows/build/Boo.exe'), '--profile', B]); wait('B back', lambda: main(B))
    w = bubble(B); time.sleep(.3); picture(w, '4-long-one-more'); click(B)
    time.sleep(.6); w = bubble(B); time.sleep(.3); picture(w, '5-second'); click(B); gone(B); print('both waited for B, remembered without pairing again')
    time.sleep(8); c = [cpu(A), cpu(B)]; time.sleep(12); d = [cpu(A), cpu(B)]; print('CPU at rest', [f'{(y-x)/12*100:.2f}% of one core' for x, y in zip(c, d)])
    print('ALL OK')
finally:
    for n in (A, B):
        if main(n): u.PostMessageW(main(n), 0x111, QUIT, 0)
    try: run.wait(15)
    except subprocess.TimeoutExpired: print('launcher did not end'); subprocess.run(['taskkill', '/PID', str(run.pid), '/T', '/F'])
