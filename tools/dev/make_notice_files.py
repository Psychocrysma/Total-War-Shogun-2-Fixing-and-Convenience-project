#!/usr/bin/env python3
"""Rebuild the ready-made files in for_modders/update_notice after changing add_notice.py (texts, sizes).
Usage: make_notice_files.py [MAIN]     MAIN: the game's ui\\frontend ui\\main; default: the one inside tws2fix_notice.pack"""
import os, struct, sys
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'for_modders', 'update_notice')
sys.path.insert(0, D)
sys.dont_write_bytecode = True
import add_notice as A

def write_pack(out, files):
    idx = b''.join(struct.pack('<I', len(files[n])) + n.encode('latin-1') + b'\0' for n in sorted(files))
    with open(out, 'wb') as o:
        o.write(b'PFH3' + struct.pack('<5I', 3, 0, 0, len(files), len(idx)) + struct.pack('<Q', A.PACK_DATE) + idx)      # type 3: mod
        for n in sorted(files): o.write(files[n])

main = open(sys.argv[1], 'rb').read() if len(sys.argv) > 1 else A.strip_boxes(A.Pack(A.READY_PACK).get(A.LAYOUT))[0]
assert len(main) == 79348, 'not the main menu of the May 2023 build'
both = {'install': A.INSTALL_TEXT.format(title=A.INSTALL_TITLE), 'update': A.UPDATE_TEXT}
for name, texts in (('tws2fix_notice', both), ('tws2fix_notice_update_only', {'update': A.UPDATE_TEXT})):
    files, blob = A.build(main, texts)
    write_pack(os.path.join(D, name + '.pack'), files)
    open(os.path.join(D, name + '_boxes.bin'), 'wb').write(blob)
    print(name, len(blob), 'bytes of boxes,', len(files), 'files')
