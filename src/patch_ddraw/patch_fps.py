"""Ajoute a ddraw.dll (deja passe par patch_f5.py) une section .claude :
- touche U : HD on/off ; touche I : overlay d'infos (comme F6 : off / debug / vie-munitions-boss)
- compteur FPS (touche O), drapeaux lus par _hd_outils\\timer\\re3timer.dll qui dessine tout le HUD."""
import pefile, keystone, struct, sys, hashlib
SRC, DST = sys.argv[1], sys.argv[2]
pe = pefile.PE(SRC); base = pe.OPTIONAL_HEADER.ImageBase
d = bytearray(open(SRC, "rb").read())
o = lambda va: pe.get_offset_from_rva(va - base)
ks = keystone.Ks(keystone.KS_ARCH_X86, keystone.KS_MODE_32)
def asm(src, va): return bytes(ks.asm(src, va)[0])

HOOK = 0x100C282F        # cmp dword ptr [0x10701ddc],0 : juste apres le dessin de l'overlay F6, a chaque image
assert d[o(HOOK):o(HOOK) + 7] == bytes.fromhex("833ddc1d701000")
MODE, FLAG2, TIME_IAT = 0x10701154, 0x10701DDC, 0x102FA4E0  # mode overlay F6 (0/1/2), operande d'origine, IAT timeGetTime
SPRINTF, DRAW = 0x1006A970, 0x100B6660                     # sprintf(buf,n,fmt,...) / texte(ecx=x, edx=y, txt, 0)

last = pe.sections[-1]
sa, fa = pe.OPTIONAL_HEADER.SectionAlignment, pe.OPTIONAL_HEADER.FileAlignment
rva = (last.VirtualAddress + last.Misc_VirtualSize + sa - 1) // sa * sa
assert len(d) == last.PointerToRawData + last.SizeOfRawData  # pas d'overlay a la fin du fichier
raw = len(d)
S = base + rva
assert S == 0x1096A000  # FLAG code en dur dans patch_f5.py
BMAX, BW, FPSON, KEYON, HUDNOW, BOSSHP = S + 0x30, S + 0x34, S + 0x38, S + 0x39, S + 0x3A, S + 0x3C
TFN, TTRY, TNAME, TPROC = S + 0x48, S + 0x4C, S + 0x7C0, S + 0x7E0   # timer externe (_hd_outils\timer\re3timer.dll)
LOADLIB, GETPROC = 0x102FA0E8, 0x102FA0A0                            # IAT LoadLibraryA / GetProcAddress   # vie max du boss vue, largeur barre boss, FPS affiches (touche O)
CNT, LAST, FPS, BUF, FMT, CODE = S, S + 4, S + 8, S + 0x10, S + 0x40, S + 0x50
B = CODE + 6  # adresse du label b (call/pop : code independant de l'adresse de chargement)
r = lambda a: a - B
code = asm(f"""
    pushad
    call b
b:  pop ebx
    inc dword ptr [ebx + {r(CNT)}]
    call dword ptr [ebx + {r(TIME_IAT)}]
    mov ecx, eax
    sub ecx, dword ptr [ebx + {r(LAST)}]
    cmp ecx, 250
    jb show
    mov dword ptr [ebx + {r(LAST)}], eax
    mov eax, dword ptr [ebx + {r(CNT)}]
    imul eax, eax, 1000
    mov edx, ecx
    shr edx, 1
    add eax, edx
    xor edx, edx
    div ecx
    mov dword ptr [ebx + {r(FPS)}], eax
    mov dword ptr [ebx + {r(CNT)}], 0
show:
done:
    cmp dword ptr [ebx + {r(TFN)}], 0
    jne tcall
    cmp byte ptr [ebx + {r(TTRY)}], 0
    jne tskip
    mov byte ptr [ebx + {r(TTRY)}], 1
    lea eax, [ebx + {r(TNAME)}]
    push eax
    call dword ptr [ebx + {r(LOADLIB)}]
    test eax, eax
    jz tskip
    lea ecx, [ebx + {r(TPROC)}]
    push ecx
    push eax
    call dword ptr [ebx + {r(GETPROC)}]
    mov dword ptr [ebx + {r(TFN)}], eax
tcall:
    mov eax, dword ptr [ebx + {r(TFN)}]
    test eax, eax
    jz tskip
    lea ecx, [ebx + {r(DRAW)}]
    push ecx
    call eax
    add esp, 4
tskip:
    cmp dword ptr [ebx + {r(FLAG2)}], 0
    popad
    ret
""", CODE)
assert code[1:6] == bytes.fromhex("e800000000")
KEYHOOK = 0x100C19BB      # WM_KEYDOWN : lea eax,[esi-0x70] / cmp eax,0xb (esi = touche, ebp+0x14 = lParam)
assert d[o(KEYHOOK):o(KEYHOOK) + 6] == bytes.fromhex("8d46908 3f80b".replace(" ", ""))
FLAG, RET1 = S + 0xC, 0x100C1C61   # FLAG : lu par la recherche HD (patch_f5) / sortie "message traite, retourne 1"
KEY = CODE + 0x100; KB = KEY + 5
k = lambda a: a - KB
keycode = asm(f"""
    call kb
kb: cmp esi, 0x55
    je hd
    cmp esi, 0x49
    je info
    cmp esi, 0x4F
    je fps
    cmp esi, 0x59
    je keys
    add esp, 4
    lea eax, [esi - 0x70]
    cmp eax, 0xb
    ret
hd: pop eax
    test dword ptr [ebp + 0x14], 0x40000000
    jnz fin
    xor byte ptr [eax + {k(FLAG)}], 1
    jmp fin
info:
    pop eax
    test dword ptr [ebp + 0x14], 0x40000000
    jnz fin
    mov ecx, dword ptr [eax + {k(MODE)}]
    inc ecx
    cmp ecx, 3
    jb ok
    xor ecx, ecx
ok: mov dword ptr [eax + {k(MODE)}], ecx
    jmp fin
fps:
    pop eax
    test dword ptr [ebp + 0x14], 0x40000000
    jnz fin
    xor byte ptr [eax + {k(FPSON)}], 1
    jmp fin
keys:
    pop eax
    test dword ptr [ebp + 0x14], 0x40000000
    jnz fin
    xor byte ptr [eax + {k(KEYON)}], 1
fin:
    add esp, 4
    jmp {RET1}
""", KEY)
HUDHOOK = 0x100C27AC     # mode 2 : eax = vie de Jill, edi = vie du boss (0 si aucun), juste avant le sprintf du texte
assert d[o(HUDHOOK):o(HUDHOOK) + 5] == bytes.fromhex("57515 0ff35".replace(" ", ""))
PTR, OT, ADDPRIM, AFTER = 0x104FB11C, 0xA5FBC0, 0x100036CA, 0x100C282F
HUD = CODE + 0x200; HB = HUD + 6
h = lambda a: a - HB
G = lambda y, x: (y << 16) | x
hud = asm(f"""
    push eax
    call hb
hb: pop edx
    pop eax
    mov dword ptr [edx + {h(BOSSHP)}], edi   # vie du boss (0 si aucun) ; barres dessinees par re3timer.dll
    mov byte ptr [edx + {h(HUDNOW)}], 1
    jmp {AFTER}
""", HUD)
assert hud[1:6] == bytes.fromhex("e800000000")
body = bytearray(0x800)
tn = b"_hd_outils\\timer\\re3timer.dll\0"; assert len(tn) <= TPROC - TNAME
body[TNAME - S:TNAME - S + len(tn)] = tn
body[TPROC - S:TPROC - S + 12] = b"timer_frame\0"
body[HUD - S:HUD - S + len(hud)] = hud
body[KEY - S:KEY - S + len(keycode)] = keycode
body[CODE - S:CODE - S + len(code)] = code

# en-tete de section
hdr_off = last.get_file_offset() + 40
assert hdr_off + 40 <= pe.sections[0].PointerToRawData and not any(d[hdr_off:hdr_off + 40])
d[hdr_off:hdr_off + 40] = struct.pack("<8sIIIIIIHHI", b".claude\0", 0x1000, rva, len(body), raw, 0, 0, 0, 0, 0xE0000060)
d += body
fh = pe.FILE_HEADER.get_file_offset(); struct.pack_into("<H", d, fh + 2, pe.FILE_HEADER.NumberOfSections + 1)
oh = pe.OPTIONAL_HEADER.get_file_offset(); struct.pack_into("<I", d, oh + 56, rva + 0x1000)  # SizeOfImage

# touches U/I/O/Y : desormais lues par re3timer.dll (reassignables), plus de crochet WM_KEYDOWN
d[o(HUDHOOK):o(HUDHOOK) + 5] = asm(f"jmp {HUD}", HUDHOOK)
# crochet : call CODE + nop ; on neutralise la relocation de l'ancien operande
d[o(HOOK):o(HOOK) + 7] = asm(f"call {CODE}", HOOK) + b"\x66\x90"
n = 0
for blk in pe.DIRECTORY_ENTRY_BASERELOC:
    for e in blk.entries:
        if e.type == 3 and e.rva == HOOK + 2 - base:
            off = e.struct.get_file_offset(); w = struct.unpack_from("<H", d, off)[0]
            struct.pack_into("<H", d, off, w & 0x0FFF); n += 1
        assert not (e.type == 3 and HOOK - base < e.rva < HOOK + 7 - base and e.rva != HOOK + 2 - base)
assert n == 1
open(DST, "wb").write(d)
chk = pefile.PE(DST); print("ok", [s.Name.rstrip(b"\0") for s in chk.sections][-2:], hex(chk.OPTIONAL_HEADER.SizeOfImage), len(code), hashlib.sha1(d).hexdigest())
