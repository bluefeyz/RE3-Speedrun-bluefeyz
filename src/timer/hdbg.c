/* Decors HD automatiques + bascule HD en direct (touche U).
   1) REbirth hache chaque decor 640x480 decode (1008F760) puis cherche hires\bgd0\<hash>.webp.
      On s'intercale apres le hash : si le fichier manque, on compare l'image a hires\_src_bgd0\sig.bin
      (miniatures 32x24 faites par re3_bg_prep.py) et on charge directement le bon upscale (my_look).
   2) On garde une copie du dernier JPEG envoye a 1008E2A0 ; hdbg_reload() le renvoie pour que le decor
      courant soit recharge avec ou sans HD selon le drapeau. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NSIG (32 * 24 * 3)
typedef struct { char name[16]; unsigned char s[NSIG]; } Sig;
static Sig *sigs; static int nsig;
static char game[MAX_PATH];
char hdbg_log[MAX_PATH];
static void *orig_hash, *orig_upload, *orig_look, *load_webp; static unsigned char *hd_off;
static unsigned last_hash; static int last_best = -1; static unsigned char *b0g;
int hdbg_ready(void) {   /* le systeme HD de REbirth a ete prepare au lancement (case "Enable HD loader") : sa liste de fichiers n'est pas vide */
    return b0g && *(void **)(b0g + 0x10701590) != *(void **)(b0g + 0x10701594);
}   /* dernier decor 640x480 vu et son upscale */
static unsigned char *last_jpg; static unsigned last_size, last_args[4];
#define THRESHOLD 6   /* MSE maxi entre miniatures ; re3_bg_prep.py donne l'ecart des decors connus */

static void logf_(const char *fmt, unsigned a, const char *b, unsigned c) {
    FILE *f = hdbg_log[0] ? fopen(hdbg_log, "a") : 0;
    if (f) { fprintf(f, fmt, a, b, c); fclose(f); }
}

static void __cdecl bg_check(unsigned hash, const unsigned char *px, int w, int h, int pitch) {
    unsigned char t[NSIG]; int x, y, i, k, best = -1, n = w / 32; unsigned e, be = ~0u, m = n * n;
    last_hash = 0; last_best = -1;
    if (!((w == 640 && h == 480) || (w == 320 && h == 240)) || !nsig) return;   /* 14 decors (bar de Jack...) n'existent qu'en 320x240 */
    for (y = 0; y < 24; y++) for (x = 0; x < 32; x++) {   /* moyenne de blocs 20x20 (10x10 en 320x240), BGRA -> RGB */
        unsigned r = 0, g = 0, b = 0; int yy, xx;
        for (yy = 0; yy < n; yy++) { const unsigned char *p = px + (y * n + yy) * pitch + x * n * 4;
            for (xx = 0; xx < n; xx++, p += 4) { b += p[0]; g += p[1]; r += p[2]; } }
        k = (y * 32 + x) * 3; t[k] = (r + m / 2) / m; t[k + 1] = (g + m / 2) / m; t[k + 2] = (b + m / 2) / m;
    }
    for (i = 0; i < nsig; i++) {
        for (e = 0, k = 0; k < NSIG && e < be; k++) { int d = sigs[i].s[k] - t[k]; e += d * d; }
        if (e < be) { be = e; best = i; }
    }
    if (best >= 0 && be / NSIG <= THRESHOLD) { last_hash = hash; last_best = best; }
    else logf_("%08X sans correspondance (%s ecart %u)\n", hash, best < 0 ? "" : sigs[best].name, be / NSIG);
}

/* remplace "call 1008F950" (recherche dans la liste des fichiers HD, faite au lancement seulement) :
   si REbirth ne l'a pas, on charge nous-memes l'upscale reconnu avec sa fonction 1008F490 (ecx=chemin, edx=hash, pile: sortie) */
static char __fastcall my_look(unsigned hash, void *dst) {
    char r = ((char (__fastcall *)(unsigned, void *))orig_look)(hash, dst), path[MAX_PATH]; void *f = load_webp; char *pp = path;
    if (r || *hd_off || hash != last_hash || last_best < 0 || !hdbg_ready() || !*(void **)(b0g + 0x10701DE8)) return r;   /* + le decodeur WebP de REbirth (pointeur rempli au lancement si l'HD est cochee) */   /* sans le systeme HD prepare, son decodeur n'existe pas */
    sprintf(path, "%shires\\_src_bgd0\\%s.webp", game, sigs[last_best].name);
    __asm {
        push dst
        mov ecx, pp
        mov edx, hash
        call f
        add esp, 4
        mov r, al
    }
    logf_("%08X charge directement (%s) ok=%u\n", hash, sigs[last_best].name, r ? 1u : 0u);
    return r;
}

/* remplace "call 1008F760" (ecx=pixels, edx=largeur, pile: hauteur, pitch, 0 ; cdecl) */
static __declspec(naked) void stub_hash(void) {
    __asm {
        push ecx
        push edx
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        push dword ptr [esp + 0x14]
        call [orig_hash]
        add esp, 0xc
        pop edx
        pop ecx
        push eax
        push dword ptr [esp + 0xc]   ; pitch
        push dword ptr [esp + 0xc]   ; hauteur
        push edx
        push ecx
        push eax
        call bg_check
        add esp, 0x14
        pop eax
        ret
    }
}

static void __cdecl keep(const void *jpg, unsigned size, const unsigned *args) {
    unsigned char *c = (unsigned char *)malloc(size);
    if (!c) return;
    memcpy(c, jpg, size); free(last_jpg); last_jpg = c; last_size = size; memcpy(last_args, args, sizeof last_args);
}

/* remplace "call 1008E2A0" en 100AD331 (ecx=jpeg, edx=taille, 4 args pile, cdecl) */
static __declspec(naked) void stub_upload(void) {
    __asm {
        push ecx
        push edx
        lea eax, [esp + 0xc]
        push eax
        push edx
        push ecx
        call keep
        add esp, 0xc
        pop edx
        pop ecx
        jmp [orig_upload]
    }
}

void hdbg_reload(void) {   /* meme thread que le jeu (appele depuis timer_frame) ; 1008E2A0 libere lui-meme l'ancienne texture */
    /* shortcut: rejoue le dernier JPEG ; si le jeu a pose le decor par l'autre chemin (100AD311, decor 320x240) on ne le sait pas */
    unsigned *a = last_args; void *j = last_jpg, *f = orig_upload; unsigned sz = last_size;
    logf_("U : rechargement du decor (jpeg %u octets) %s\n", sz, j && f ? "" : "IMPOSSIBLE : aucun decor garde", 0);
    if (!j || !f) return;
    __asm {
        mov eax, a
        push dword ptr [eax + 12]
        push dword ptr [eax + 8]
        push dword ptr [eax + 4]
        push dword ptr [eax]
        mov ecx, j
        mov edx, sz
        call f
        add esp, 0x10
    }
}

static int hook_call(unsigned char *at, void *target, void *stub, void **orig) {   /* E8 rel32 vers target attendu */
    DWORD old; int rel;
    if (at[0] != 0xE8 || at + 5 + *(int *)(at + 1) != target) return 0;
    *orig = target; rel = (int)((unsigned char *)stub - (at + 5));
    if (!VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *(int *)(at + 1) = rel; VirtualProtect(at, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), at, 5);
    return 1;
}

static void put(unsigned char *p, const void *v, int n) {
    DWORD old; if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old)) return;
    memcpy(p, v, n); VirtualProtect(p, n, old, &old); FlushInstructionCache(GetCurrentProcess(), p, n);
}
/* REbirth cherche une version HD de 18 morceaux de chaque page de texture (persos, objets) : on ajoute 4 tailles d'objets de salle */
static int rects[22][4];
static void more_rects(unsigned char *b0) {
    static const int add[4][4] = { {0, 0, 128, 192}, {0, 0, 128, 128}, {0, 0, 128, 64}, {0, 128, 128, 64} };
    unsigned char *t = b0 + 0x103F2AC8, *p = b0 + 0x100902A0, *e = b0 + 0x10090487, *n = b0 + 0x1009046C; int c = 0; unsigned char k = 22;
    if (n[0] != 0x83 || n[1] != 0xF8 || n[2] != 18) return;   /* autre version de REbirth : on ne touche a rien */
    memcpy(rects, t, 18 * 16); memcpy(rects[18], add, sizeof add);
    for (; p < e - 3; p++) { unsigned d = *(unsigned *)p - (unsigned)t; if (d < 16 && !(d & 3)) { unsigned v = (unsigned)rects + d; put(p, &v, 4); p += 3; c++; } }
    if (c) put(n + 2, &k, 1);
}

int hdbg_init(unsigned char *base) {   /* base = ddraw.dll ; bit 1 = decors auto, bit 2 = bascule en direct */
    char p[MAX_PATH]; FILE *f; unsigned n; int r = 0;
    unsigned char *b0 = base - 0x10000000;   /* adresses du desassemblage (base preferee 0x10000000) */
    GetModuleFileNameA(0, game, MAX_PATH); *(strrchr(game, '\\') + 1) = 0;
    sprintf(p, "%shires\\_src_bgd0\\sig.bin", game);
    if ((f = fopen(p, "rb"))) {
        if (fread(&n, 4, 1, f) == 1 && n < 100000 && (sigs = (Sig *)malloc(n * sizeof(Sig)))) nsig = (int)fread(sigs, sizeof(Sig), n, f);
        fclose(f);
    }
    if (nsig && hook_call(b0 + 0x1008E1AB, b0 + 0x1008F760, stub_hash, &orig_hash)) r |= 1;
    b0g = b0; hd_off = b0 + 0x1096A00C; load_webp = b0 + 0x1008F490;
    if (nsig && hook_call(b0 + 0x1008E1FA, b0 + 0x1008F950, (void *)my_look, &orig_look)) r |= 4;
    more_rects(b0);
    { unsigned char *w = b0 + 0x1008EEF0, ret = 0xC3; if (w[0] == 0x55 && w[1] == 0x8B && w[2] == 0xEC) put(w, &ret, 1); }   /* REbirth n'ecrit plus hires\\cache (50 Mo d'images decompressees par salle) */
    if (hook_call(b0 + 0x100AD331, b0 + 0x1008E2A0, stub_upload, &orig_upload)) r |= 2;
    logf_("init : decors auto %u, rechargement %s (empreintes %u)\n", r & 5, r & 2 ? "oui" : "NON", (unsigned)nsig);
    return r;
}
