#!/usr/bin/env python3
"""Add the TWS2-Fixing-Project notice boxes to a Total War: SHOGUN 2 mod pack.

    python add_notice.py MyMod.pack                     writes MyMod_with_notice.pack beside it
    python add_notice.py MyMod.pack --name "My Mod"     puts the mod's name in the title of the install box
    python add_notice.py MyMod.pack --update-only       only the "update available" box
    python add_notice.py MyMod.pack --install-text a.txt --update-text b.txt      your own wording
    python add_notice.py MyMod.pack --check             only says what the pack contains, writes nothing

Your pack is never changed; the result is a new file. Needs Python 3.8 or later and nothing else. Keep
tws2fix_notice.pack in the same folder as this script: the game's main menu is taken from it when your
mod does not have a main menu of its own. If your mod has one, the boxes are added to yours.

What it adds (see README.md and HANDOFF_FOR_AI.md):
    tws2fix_hide_notice          "install the DLL" box: visible, and the DLL hides it
    tws2fix_show_update_notice   "update available" box: hidden, and the DLL (0.9.2+) shows it when GitHub has a
                                 newer release than the one installed
"""
import argparse, os, shutil, struct, sys

LAYOUT = 'ui\\frontend ui\\main'
LOC = 'text\\db\\tws2fix_notice.loc'
SKIN_DIR_PACK = 'ui\\frontend ui\\skins\\'
SKIN_DIR_UI = 'UI\\FrontEnd UI\\Skins\\'
LOC_PREFIX = 'ui_component_localisation_localised_string_'
HERE = os.path.dirname(os.path.abspath(__file__))
READY_PACK = os.path.join(HERE, 'tws2fix_notice.pack')

INSTALL_TITLE = 'TWS2 FIXING PROJECT: THE DLL IS NOT INSTALLED'
INSTALL_TEXT = """{title}

A mod you are using needs the TWS2 Fixing and Convenience project DLL.
If you can read this box, the DLL is not installed (or it is older than version 0.9.1).

DOWNLOAD IT FROM GITHUB: tinyurl.com/tws2fix
Click the latest release under "Releases" on the right side.
Under "Assets", download the TWS2-Fixing-Project .zip.
Do NOT use "Source code" or the green "Code" button.

Unzip it and copy dinput8.dll and tws2fix.ini into the game folder, next to Shogun2.exe:
steamapps\\common\\Total War SHOGUN 2
Remove any other dinput8.dll first (ReShade, borderless mods).

Linux (Proton) launch options: WINEDLLOVERRIDES="dinput8=n,b" %command%

This box disappears once the DLL is installed."""
UPDATE_TEXT = """TWS2 FIXING PROJECT: UPDATE AVAILABLE

A newer version of the DLL is out on GitHub:
tinyurl.com/tws2fix

Click the latest release under "Releases", then download
the TWS2-Fixing-Project .zip under "Assets"
(not "Source code"). Copy its dinput8.dll and tws2fix.ini
into the game folder, replacing the old ones.

This box disappears once the DLL is up to date."""

# name, width, height, most lines, longest line, visible in the layout, uid offset, background image
BOXES = {
    'update': dict(name='tws2fix_show_update_notice', w=480, h=230, lines=13, chars=88, visible=False, uid=0x10,
                   skin='tws2fix_update_panel.tga', key='tws2fix_show_update_notice_NewState_Text_fix0002'),
    'install': dict(name='tws2fix_hide_notice', w=480, h=300, lines=18, chars=88, visible=True, uid=0x00,
                    skin='tws2fix_notice_panel.tga', key='tws2fix_hide_notice_NewState_Text_fix0001'),
}
BOX_X, BOX_Y = 780, 100          # in the main menu's 1280x1024 frame
UID_BASE = 0x5EF20000
PACK_DATE = 134430624000000000      # 2026-12-30 as a Windows FILETIME; any real date works


class Problem(Exception):
    pass


# ---------------------------------------------------------------- strings
def s8(s):
    b = s.encode('latin-1')
    return struct.pack('<H', len(b)) + b


def s16(s):
    b = s.encode('utf-16-le')
    return struct.pack('<H', len(b) // 2) + b


# ---------------------------------------------------------------- the layout (format Version054)
END_OF_BOX = s8('text_label_naval2')


def component(name, uid, x, y, w, h, text, lockey, skin, visible, font='bardi_14, Normal'):
    """One text box: a copy of the main menu's own "Single Player" label (sp_tx) with its own identity."""
    u = lambda n: struct.pack('<I', uid + n)
    size = struct.pack('<II', w, h)
    flags = bytes((0, 1, 1, 0, 0, 0, 0, 1 if visible else 0, 0, 0, 0, 0))  # the 8th byte is "visible"
    return b''.join((
        u(0), s8(name), s8(''), struct.pack('<ii', x, y), flags, s8('game_modes_tx'), b'\xff' * 4, bytes(9),
        u(1), bytes(2),
        struct.pack('<I', 1), u(2), s8(SKIN_DIR_UI + skin), size, b'\xff' * 4, bytes(8),           # one image
        struct.pack('<I', 1), u(1), s8('NewState'), size, s16(text),                               # one state
        bytes.fromhex('0000 04000000 00000000 00000000 01000000 01000000 01'), s16(lockey),
        bytes(2), s8(font), bytes.fromhex('02000000 01000000 ffffffff'), s8('main.twui 3'),
        bytes.fromhex('00000000 06000000 00000000 000000'), s8('normal_t0'), bytes(20),
        struct.pack('<I', 1), u(2), bytes(8), size, b'\xff' * 4, bytes(7), b'\x01\x01', bytes(29),
        s8('events_end'), b'\x0f', bytes(14), END_OF_BOX))


def child_count_offset(d):
    """Offset of the child count of the 'main' component."""
    if d[:10] != b'Version054':
        raise Problem('the main menu layout is %r, not Version054; it was not changed' % bytes(d[:10]))
    mark = s8('main') + s8('MainMenuCallbackComponent')
    if d.count(mark) != 1:
        raise Problem("the main menu layout has no single 'main' component (MainMenuCallbackComponent)")
    e = d.index(s8('events_end'), d.index(mark)) + len(s8('events_end'))
    if d[e:e + 8] != bytes(8):
        raise Problem("the 'main' component of this layout has events or animations; add the boxes by hand")
    n, = struct.unpack_from('<I', d, e + 8)
    if not 0 < n < 200:
        raise Problem("the child count of 'main' does not look right (%d)" % n)
    return e + 8


def strip_boxes(d):
    """Remove boxes added earlier in the same way, so the script can be run again. Returns (layout, names)."""
    names = []
    c = child_count_offset(d)
    while True:
        p = c + 4
        ln, = struct.unpack_from('<H', d, p + 4)
        name = bytes(d[p + 6:p + 6 + ln])
        if not name.startswith((b'tws2fix_hide', b'tws2fix_show_update')):
            break
        q = p + 6 + ln + 2 + 8 + 12                  # after the name, empty callback, x, y and flags
        e = d.find(END_OF_BOX, p) + len(END_OF_BOX)
        if d[q:q + len(s8('game_modes_tx'))] != s8('game_modes_tx') or d[p:e].count(s8('events_end')) != 1:
            break                                    # not one of ours: refused below
        n, = struct.unpack_from('<I', d, c)
        d = d[:c] + struct.pack('<I', n - 1) + d[e:]
        names.append(name.decode('latin-1'))
    for prefix in (b'tws2fix_hide', b'tws2fix_show_update'):
        i = d.find(prefix)
        if i >= 0:
            raise Problem('the main menu already has something named %s... that this script did not add; '
                          'remove it first' % prefix.decode())
    return d, names


def insert(d, blob, count):
    c = child_count_offset(d)
    n, = struct.unpack_from('<I', d, c)
    return d[:c] + struct.pack('<I', n + count) + blob + d[c + 4:]


# ---------------------------------------------------------------- the background image and the text file
def panel_tga(w, h):
    """An opaque dark panel with a gold frame, 32-bit TGA."""
    def px(x, y):
        k = min(x, y, w - 1 - x, h - 1 - y)
        return b'\x5c\xa0\xc4\xff' if k in (0, 1, 4) else b'\x0a\x0e\x12\xff'
    head = bytes((0, 0, 2)) + bytes(9) + struct.pack('<HH', w, h) + b'\x20\x08'
    return head + b''.join(px(x, y) for y in range(h) for x in range(w))


def loc_file(entries):
    out = b'\xff\xfeLOC\x00' + struct.pack('<II', 1, len(entries))
    return out + b''.join(s16(k) + s16(t) + b'\x01' for k, t in entries)


# ---------------------------------------------------------------- the pack (PFH3)
def norm(p):
    return p.replace('/', '\\').lower()


class Pack:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.head = f.read(32)
            if self.head[:4] != b'PFH3':
                raise Problem('%s is not a Shogun 2 pack (PFH3)' % os.path.basename(path))
            flags, _, deps, count, index = struct.unpack_from('<5I', self.head, 4)
            if flags & ~0x4F:
                raise Problem('pack flags 0x%x are not supported' % flags)
            self.ts = 8 if flags & 0x40 else 0
            self.deps = f.read(deps)
            idx = f.read(index)
        off, p, self.files = 32 + deps + index, 0, []            # [name, size, timestamp, offset or bytes]
        for _ in range(count):
            size, = struct.unpack_from('<I', idx, p)
            stamp = idx[p + 4:p + 4 + self.ts]
            e = idx.index(b'\0', p + 4 + self.ts)
            self.files.append([idx[p + 4 + self.ts:e].decode('latin-1'), size, stamp, off])
            off, p = off + size, e + 1
        if p != len(idx) or off != os.path.getsize(path):
            raise Problem('%s: the pack index does not add up' % os.path.basename(path))

    def get(self, name):
        for f in self.files:
            if norm(f[0]) == norm(name):
                if isinstance(f[3], bytes):
                    return f[3]
                with open(self.path, 'rb') as h:
                    h.seek(f[3])
                    return h.read(f[1])
        return None

    def put(self, name, data):
        for f in self.files:
            if norm(f[0]) == norm(name):
                f[1], f[3] = len(data), data
                return
        slash = '/' if self.files and '/' in self.files[0][0] else '\\'
        at = next((i for i, f in enumerate(self.files) if norm(f[0]) > norm(name)), len(self.files))
        self.files.insert(at, [name.replace('\\', slash), len(data), bytes(self.ts), data])

    def write(self, out):
        idx = b''.join(struct.pack('<I', f[1]) + f[2] + f[0].encode('latin-1') + b'\0' for f in self.files)
        h = bytearray(self.head)
        struct.pack_into('<II', h, 16, len(self.files), len(idx))
        if not any(h[24:32]):                        # the pack's date: with 0 here the game shows none of its images
            h[24:32] = struct.pack('<Q', PACK_DATE)
        with open(self.path, 'rb') as src, open(out, 'wb') as o:
            o.write(bytes(h) + self.deps + idx)
            for name, size, stamp, where in self.files:
                if isinstance(where, bytes):
                    o.write(where)
                    continue
                src.seek(where)
                left = size
                while left:
                    b = src.read(min(left, 1 << 22))
                    if not b:
                        raise Problem('the pack ended early at ' + name)
                    o.write(b)
                    left -= len(b)


# ---------------------------------------------------------------- putting it together
def check_text(kind, text):
    b, lines = BOXES[kind], text.split('\n')
    if len(lines) > b['lines'] or max(map(len, lines)) > b['chars']:
        raise Problem('the %s text has %d lines, the longest %d characters; the box holds %d lines of %d'
                      % (kind, len(lines), max(map(len, lines)), b['lines'], b['chars']))


def build(layout, texts, x=BOX_X, y=BOX_Y):
    """layout: a main menu without the boxes. texts: {'install': ..., 'update': ...} (one or both).
    Returns ({path in the pack: bytes}, the inserted component bytes)."""
    base = UID_BASE
    while any(struct.pack('<I', base + b['uid'] + n) in layout for b in BOXES.values() for n in range(3)):
        base += 0x100
    blob, files, loc = b'', {}, []
    for kind in ('update', 'install'):               # later children are drawn on top
        if kind not in texts:
            continue
        b, t = BOXES[kind], texts[kind]
        check_text(kind, t)
        blob += component(b['name'], base + b['uid'], x, y, b['w'], b['h'], t, b['key'], b['skin'], b['visible'])
        files[SKIN_DIR_PACK + b['skin']] = panel_tga(b['w'], b['h'])
        loc.append((LOC_PREFIX + b['key'], t))
    files[LOC] = loc_file(loc)
    files[LAYOUT] = insert(layout, blob, len(texts))
    return files, blob


def read_text(path):
    with open(path, encoding='utf-8-sig') as f:
        return f.read().replace('\r', '').strip('\n')


def main():
    a = argparse.ArgumentParser(description='Add the TWS2-Fixing-Project notice boxes to a Shogun 2 mod pack.')
    a.add_argument('pack')
    a.add_argument('--out', help='the new pack (default: <pack>_with_notice.pack)')
    a.add_argument('--name', help="your mod's name, for the title of the install box")
    a.add_argument('--update-only', action='store_true', help='leave out the "install the DLL" box')
    a.add_argument('--install-text', metavar='FILE', help='text file with your own install text')
    a.add_argument('--update-text', metavar='FILE', help='text file with your own update text')
    a.add_argument('--x', type=int, default=BOX_X, help='left edge in the 1280x1024 menu frame (default %d)' % BOX_X)
    a.add_argument('--y', type=int, default=BOX_Y, help='top edge (default %d)' % BOX_Y)
    a.add_argument('--check', action='store_true', help='only report, write nothing')
    a = a.parse_args()

    pack = Pack(a.pack)
    own = pack.get(LAYOUT)
    if a.check:
        if own is None:
            print('This pack has no main menu of its own (%s).' % LAYOUT)
        else:
            _, names = strip_boxes(own)
            print('This pack has its own main menu (%s, %d bytes).' % (LAYOUT, len(own)))
            print('Boxes in it: ' + (', '.join(names) or 'none'))
        return
    if own is None:
        if not os.path.exists(READY_PACK):
            raise Problem('tws2fix_notice.pack must be in the same folder as this script')
        base, _ = strip_boxes(Pack(READY_PACK).get(LAYOUT))
        print("Your mod has no main menu of its own: using the game's, with the boxes added.")
    else:
        base, old = strip_boxes(own)
        print('Your mod has its own main menu: adding the boxes to it'
              + (' (replacing %s).' % ', '.join(old) if old else '.'))
    title = a.name.upper() + ': THE DLL IS REQUIRED' if a.name else INSTALL_TITLE
    texts = {'update': read_text(a.update_text) if a.update_text else UPDATE_TEXT}
    if not a.update_only:
        texts['install'] = read_text(a.install_text) if a.install_text else INSTALL_TEXT.format(title=title)
    files, _ = build(base, texts, a.x, a.y)
    out = a.out or os.path.splitext(a.pack)[0] + '_with_notice.pack'
    if os.path.abspath(out) == os.path.abspath(a.pack):
        raise Problem('choose another name for the new pack')
    if shutil.disk_usage(os.path.dirname(os.path.abspath(out))).free < os.path.getsize(a.pack) + (4 << 20):
        raise Problem('not enough free disk space for the new pack')
    for name, data in files.items():
        pack.put(name, data)
    pack.write(out)
    done = Pack(out)                                 # read it back
    for name, data in files.items():
        if done.get(name) != data:
            raise Problem('the new pack did not read back correctly: ' + name)
    print('Written: ' + out)
    for name in sorted(files):
        print('   ' + name)


if __name__ == '__main__':
    code = 0
    try:
        main()
    except (Problem, OSError) as e:
        print('NOT DONE: %s' % e)
        code = 1
    if os.name == 'nt' and 'PROMPT' not in os.environ:       # dropped on the script in Explorer: keep the window
        input('Press Enter to close.')
    sys.exit(code)
