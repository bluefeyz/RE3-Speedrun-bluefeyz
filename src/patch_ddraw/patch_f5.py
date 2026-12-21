"""Patch Classic REbirth ddraw.dll : recherche HD coupee quand l'octet FLAG vaut 1 (bascule par la touche U, voir patch_fps.py)."""
import pefile, keystone, struct, sys, hashlib
SRC, DST = sys.argv[1], sys.argv[2]
pe = pefile.PE(SRC); base = pe.OPTIONAL_HEADER.ImageBase
d = bytearray(open(SRC, "rb").read())
o = lambda va: pe.get_offset_from_rva(va - base)
ks = keystone.Ks(keystone.KS_ARCH_X86, keystone.KS_MODE_32)
def asm(src, va):
    b, _ = ks.asm(src, va); return bytes(b)

FLAG = 0x1096A00C          # octet "HD coupee", dans la section .claude ajoutee par patch_fps.py
HDON = 0x10701194          # octet "HD actif" de la DLL
CAVE_A, CAVE_B = 0x10087DE0, 0x10087DF4  # padding int3 entre deux fonctions
LOOKUP = 0x1008F963        # cmp byte ptr [HDON],0 en tete de la recherche hires\%s\%08X.webp
RET1 = 0x100C1C61          # pop edi / mov eax,1 / pop esi / pop ebp / ret 10h
TABLE_F5 = 0x100c1ec8 + 3 * 4  # F4 (F5 = menu debug du jeu)

assert d[o(0x10087DD6):o(0x10087DD6) + 58] == b"\xcc" * 58
assert d[o(LOOKUP):o(LOOKUP) + 7] == bytes.fromhex("803d9411701000")
assert struct.unpack_from("<I", d, o(TABLE_F5))[0] == 0x100C1E6D  # F4 libre dans la DLL

# code independant de l'adresse (DLL relocalisable) : call/pop pour l'adresse courante
a = asm(f"call n; n: pop eax; xor byte ptr [eax + {FLAG - (CAVE_A + 5)}], 1; jmp {RET1}", CAVE_A)
b = asm(f"call n; n: pop eax; cmp byte ptr [eax + {FLAG - (CAVE_B + 5)}], 0; jne off;"
        f"cmp byte ptr [eax + {HDON - (CAVE_B + 5)}], 0; ret; off: cmp eax, eax; ret", CAVE_B)
assert CAVE_A + len(a) <= CAVE_B and CAVE_B + len(b) <= 0x10087E10, (len(a), len(b))
d[o(CAVE_B):o(CAVE_B) + len(b)] = b
d[o(LOOKUP):o(LOOKUP) + 7] = asm(f"call {CAVE_B}", LOOKUP) + b"\x66\x90"

# la relocation de l'ancien operande [HDON] tomberait sur le nouveau rel32 : on la neutralise
n = 0
for blk in pe.DIRECTORY_ENTRY_BASERELOC:
    for e in blk.entries:
        if e.type == 3 and e.rva == LOOKUP + 2 - base:
            off = pe.get_offset_from_rva(e.struct.get_field_absolute_offset("Data") - 0) if False else e.struct.get_file_offset()
            w = struct.unpack_from("<H", d, off)[0]
            assert w >> 12 == 3
            struct.pack_into("<H", d, off, w & 0x0FFF)  # type 0 = ABSOLUTE (ignore)
            n += 1
        assert not (LOOKUP + 3 - base <= e.rva < LOOKUP + 7 - base and e.type == 3)
        assert not (CAVE_A - base <= e.rva < 0x10087E10 - base and e.type == 3)
assert n == 1, n
open(DST, "wb").write(d)
print("ok", len(a), len(b), hashlib.sha1(d).hexdigest())
