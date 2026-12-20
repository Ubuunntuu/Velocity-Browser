# Measures what a new tab shows on screen before its page appears (the
# "new tab flash"). Run via scripts/e2e/newtab_flash.sh: X11 inside a
# hidden KWin session, a red page, then a new tab (the developer-build
# switch --velocity-test-new-tab-after, since test input can't press the
# window's Ctrl+T); one pixel of the page area sampled continuously.
# With "ntp" as the second argument the first tab is a new tab page too,
# and a column through its clock and search box is sampled instead: the
# page must not lose its clock, search box or tiles for a moment.
import json, os, subprocess, sys, tempfile, time, threading, http.server, socketserver
from Xlib import display, X, XK
from Xlib.ext import xtest

BIN = os.environ.get('VELOCITY_BIN') or os.path.expanduser('~/chromium/src/out/Velocity/velocity')
FROM_NTP = len(sys.argv) > 2 and sys.argv[2] == 'ntp'
prof = tempfile.mkdtemp(prefix='velocity-flash-')
os.makedirs(prof + '/Default')
json.dump({"velocity": {"ntp": {"background": sys.argv[1] if len(sys.argv) > 1 else "gradient:5"}}},
          open(prof + '/Default/Preferences', 'w'))

class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200); self.send_header('content-type', 'text/html'); self.end_headers()
        self.wfile.write(b'<!doctype html><title>red</title><body style="margin:0;background:#ff0000">')
    def log_message(self, *a): pass
srv = socketserver.TCPServer(('127.0.0.1', 0), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
url = 'velocity://newtab' if FROM_NTP else f'http://127.0.0.1:{srv.server_address[1]}/'

b = subprocess.Popen([BIN, f'--user-data-dir={prof}', '--velocity-test-automation-port=0',
                      '--no-first-run', '--ozone-platform=x11', '--velocity-test-new-tab-after=7000', url],
                     stdout=subprocess.DEVNULL, stderr=open(prof + '.log', 'w'))
d = display.Display()
root = d.screen().root

def find():
    stack = [root]
    while stack:
        w = stack.pop()
        try:
            cls = w.get_wm_class()
            g = w.get_geometry()
            if cls and 'elocity' in ' '.join(cls) and g.width > 400:
                return w
            stack.extend(w.query_tree().children)
        except Exception:
            pass
    return None

win = None
for _ in range(100):
    win = find()
    if win: break
    time.sleep(0.2)
if not win:
    print('no window'); b.kill(); sys.exit(1)
time.sleep(4)  # page loaded
g = win.get_geometry()
x, y = g.width // 2, g.height * 3 // 4

def px():
    if FROM_NTP:  # a column through the clock, search box and tiles
        top = g.height // 5
        raw = win.get_image(x, top, 1, g.height * 4 // 5 - top, X.ZPixmap, 0xffffffff).data
        return 'col:%08x' % (hash(bytes(raw)) & 0xffffffff)
    raw = win.get_image(x, y, 1, 1, X.ZPixmap, 0xffffffff).data
    return '#%02x%02x%02x' % (raw[2], raw[1], raw[0])

print('window', g.width, g.height, 'sample at', x, y, 'before:', px())
samples = []
start = time.perf_counter()
while time.perf_counter() - start < 4.0:
    samples.append((time.perf_counter() - start, px()))
runs = []
for ts, c in samples:
    if not runs or runs[-1][1] != c:
        runs.append([ts, c, 1])
    else:
        runs[-1][2] += 1
print(f'{len(samples)} samples in 3 s')
for ts, c, n in runs:
    print(f'  {ts*1000:7.1f} ms  {c}  x{n}')
b.terminate(); b.wait(10)

colors = [c for _, c, _ in runs]
name = sys.argv[1] if len(sys.argv) > 1 else 'gradient:5'
if FROM_NTP:
    # Pass: nothing drawn goes away and comes back (A -> B -> A).
    ok = all(c not in colors[:i - 1] for i, c in enumerate(colors) if i > 1 and colors[i - 1] != c)
    print(('PASS' if ok else 'FAIL') + f'  New tab from a new tab keeps its clock and search box ({name})  — {len(colors)} distinct frames')
else:
    # Pass: the old page's color, then the new tab page's, nothing between.
    ok = len(colors) == 2 and colors[0] == '#ff0000'
    print(('PASS' if ok else 'FAIL') + f'  New tab opens with no flash ({name})  — ' + ' -> '.join(colors))
sys.exit(0 if ok else 1)
