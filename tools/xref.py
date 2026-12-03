"""Find the calls/jumps to an address (or the instructions that use an immediate) in Flight.exe and print the few
instructions before each one, so register arguments that Ghidra loses (ecx/edx) can be read.

Usage: python tools/xref.py <hex target> [before=8]
"""
import struct
import sys

import capstone

from disasm import load


def main():
    target = int(sys.argv[1], 16)
    before = int(sys.argv[2]) if len(sys.argv) > 2 else 8
    d, base, secs = load()
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    for name, vsize, vaddr, rsize, raw in secs:
        if not name.startswith(b'.text'):
            continue
        code = d[raw:raw + rsize]
        start = base + vaddr
        # call rel32 / jmp rel32 and push/mov imm32 hits
        hits = []
        for i in range(len(code) - 5):
            op = code[i]
            if op in (0xE8, 0xE9) and (start + i + 5 + struct.unpack_from('<i', code, i + 1)[0]) & 0xFFFFFFFF == target:
                hits.append(i)
            elif struct.unpack_from('<I', code, i)[0] == target and i > 0:
                hits.append(i - 1)
        for h in hits:
            lo = max(0, h - before * 7)
            insns = list(md.disasm(code[lo:h + 16], start + lo))
            idx = next((k for k, ins in enumerate(insns) if ins.address >= start + h), len(insns))
            print('----', hex(start + h))
            for ins in insns[max(0, idx - before):idx + 1]:
                print(f'  {ins.address:08x}  {ins.mnemonic} {ins.op_str}')


if __name__ == '__main__':
    main()
