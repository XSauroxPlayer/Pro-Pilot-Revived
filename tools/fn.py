# Prints the decompiled function(s) from decomp/it/all.c: python tools/fn.py FUN_00401000 [...]
import re, sys, os
src = open(os.path.join(os.path.dirname(__file__), '..', 'decomp', 'it', 'all.c'), encoding='utf-8', errors='replace').read()
for name in sys.argv[1:]:
    m = re.search(r'// ===== %s @ [0-9a-f]+ =====' % re.escape(name), src)
    if not m: print('not found', name); continue
    e = src.find('\n// =====', m.end())
    print(src[m.start():e])
