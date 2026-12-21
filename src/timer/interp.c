/* Images intermediaires sans latence (30 -> 60 FPS) pour RE3 Classic REbirth.
   Le jeu dessine chaque image en passant chaque primitive PSX a une table de 256 fonctions (ddraw.dll 0x103EBEC0),
   puis Present (vsync). On enregistre les primitives de chaque image ; a mi-chemin de l'attente de l'image suivante,
   on rejoue la derniere image en prolongeant le mouvement de chaque polygone d'une demi-image (extrapolation :
   rien n'est retarde). Polygones apparies d'une image a l'autre par leurs coordonnees de texture / couleurs. */
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

typedef void (__cdecl *Handler)(void *);
typedef struct { Handler fn; unsigned d[23]; } Ev;   /* les quads REbirth D8 (flottants + profondeur) font 84 octets */
void shadow_post(Handler d8); void shadow_frame(const unsigned char *ev, int stride, int n); void shadow_begin(void); int shadow_prim(const unsigned *d, Handler d8);
#define MAXEV 8192
#define HSZ 32768
static Ev ev[3][MAXEV], rep[MAXEV];
static int nev[3], rec_i, n_i = 1, p_i = 2;   /* image en cours d'enregistrement, derniere image (N), avant-derniere (N-1) */
static Handler orig[256], orig_e1;
static int replaying, mid_done, cam_n, cam_p;
static LARGE_INTEGER fq, t_last;
static double interval;
static void *mid_ret;
static unsigned char *B;   /* ddraw.dll */
int interp_on, interp_enabled = 0;   /* 60 FPS : off par defaut (choix sur l'ecran avant la run) */   /* installe / voulu (touche K) */
unsigned st_mid; static unsigned st_real, st_poly, st_match; char interp_log[MAX_PATH], interp_dump[MAX_PATH];   /* statistiques (essai) */

static void record(Handler fn, void *prim) {
    extern int shadow_on;
    if (replaying || nev[rec_i] >= MAXEV || !(interp_enabled || shadow_on)) return;
    ev[rec_i][nev[rec_i]].fn = fn; memcpy(ev[rec_i][nev[rec_i]].d, prim, (((unsigned char *)prim)[7] & 0xFC) == 0xD8 ? 84 : 64); nev[rec_i]++;
}
static void __cdecl rec(void *prim) { Handler h = orig[((unsigned char *)prim)[7]]; record(h, prim); if (!shadow_prim(prim, orig[0xDA])) h(prim); }
static void __cdecl rec_e1(void *prim) { record(orig_e1, prim); orig_e1(prim); }

static void __cdecl frame_end(void) {   /* juste apres le Present d'une vraie image */
    LARGE_INTEGER t; int x = p_i;
    QueryPerformanceCounter(&t);
    interval = (t.QuadPart - t_last.QuadPart) * 1000.0 / fq.QuadPart; t_last = t;
    p_i = n_i; n_i = rec_i; rec_i = x; nev[rec_i] = 0; mid_done = 0;
    { extern unsigned shadow_cam, shadow_ammo; unsigned char *inv = *(unsigned char *volatile *)0xA67804;   /* inventaire : meme lecture que l'overlay Munitions de REbirth */
      shadow_cam = (*(volatile unsigned char *)0xA673C8 << 8) | *(volatile unsigned char *)0xA673CA;
      { extern int shadow_ingame; shadow_ingame = *(volatile unsigned short *)0xA620E0 != 0 && *(volatile unsigned char *)0xA673CC != 0xFF; }
      if (inv && (unsigned)inv > 0x400000) { unsigned sl = inv[0x128]; shadow_ammo = 1u << 24 | sl << 16 | inv[sl * 4] << 8 | inv[sl * 4 + 1]; } else shadow_ammo = 0; }
    shadow_frame((const unsigned char *)ev[n_i], sizeof(Ev), nev[n_i]); shadow_begin();
    if (++st_real % 150 == 0 && interp_log[0]) {
        FILE *f = fopen(interp_log, "a");
        if (f) { fprintf(f, "reelles %u  intermediaires %u  intervalle %.1f ms  prims %d  apparies %u/%u\n", st_real, st_mid, interval, nev[n_i], st_match, st_poly); fclose(f); }
        st_match = st_poly = 0;
    }
    if (interp_dump[0] && st_real % 90 == 0) {   /* recherche (ombres) : fichier probe\PRIMS present -> image brute sur disque */
        static int nd; char p[MAX_PATH]; FILE *f;
        if (nd < 40 && GetFileAttributesA(interp_dump) != INVALID_FILE_ATTRIBUTES) {
            sprintf(p, "%s_%02d.bin", interp_dump, nd++);
            if ((f = fopen(p, "wb"))) {
                int i; for (i = 0; i < nev[n_i]; i++) { unsigned ix = 0; int c; for (c = 0; c < 256; c++) if (orig[c] == ev[n_i][i].fn) { ix = c; break; }
                    if (ev[n_i][i].fn == orig_e1) ix = 0x1E1;
                    fwrite(&ix, 4, 1, f); fwrite(ev[n_i][i].d, sizeof ev[n_i][i].d, 1, f); }
                fwrite((void *)0xA673C0, 1, 16, f); fclose(f);
            }
        }
    }
    cam_p = cam_n; cam_n = (*(volatile unsigned char *)0xA673C8 << 8) | *(volatile unsigned char *)0xA673CA;   /* salle, camera */
}

/* positions des sommets (mots de 32 bits : x bas, y haut) d'une primitive ; renvoie leur nombre (0 = pas un polygone/sprite).
   *k recoit la cle d'appariement : type + coordonnees de texture si texturee (la luminosite change avec l'eclairage), sinon type + couleurs */
static int vpos(const unsigned *d, int *idx, unsigned *k) {
    unsigned c = d[1] >> 24, h = 2166136261u ^ c; int n, i, w = 2;
    if ((c & 0xE0) == 0x20) {   /* polygone : bit 0x10 gouraud, 0x08 quad, 0x04 texture */
        n = (c & 8) ? 4 : 3;
        if (!(c & 4)) h = (h ^ (d[1] & 0xFFFFFF)) * 16777619u;
        for (i = 0; i < n; i++) {
            if ((c & 0x10) && i) { if (!(c & 4)) h = (h ^ d[w]) * 16777619u; w++; }   /* couleur du sommet */
            idx[i] = w++;
            if (c & 4) h = (h ^ d[w++]) * 16777619u;                                     /* uv (+ clut / page) */
        }
    } else if ((c & 0xE0) == 0x60) {   /* rectangle / sprite */
        n = 1; idx[0] = 2;
        if (c & 4) h = (h ^ d[3]) * 16777619u; else h = (h ^ (d[1] & 0xFFFFFF)) * 16777619u;
        if (!(c & 0x18)) h = (h ^ d[(c & 4) ? 4 : 3]) * 16777619u;   /* taille variable */
    } else return 0;
    *k = h ? h : 1;
    return n;
}
/* table de hachage : cle -> indice, ou -1 si la cle est en double (polygone ambigu, laisse en place) */
static unsigned hk[2][HSZ]; static int hv[2][HSZ];
static void hput(int t, unsigned k, int v) {
    unsigned i = k & (HSZ - 1);
    while (hk[t][i] && hk[t][i] != k) i = (i + 1) & (HSZ - 1);
    if (hk[t][i]) hv[t][i] = -1; else { hk[t][i] = k; hv[t][i] = v; }
}
static int hget(int t, unsigned k) {
    unsigned i = k & (HSZ - 1);
    while (hk[t][i] && hk[t][i] != k) i = (i + 1) & (HSZ - 1);
    return hk[t][i] ? hv[t][i] : -2;
}

static void __cdecl mid_frame(void) {   /* appele en boucle pendant que le jeu attend l'image suivante */
    LARGE_INTEGER t; int i, j, n, idx[4], pidx[4], m;
    void *r; void (__fastcall *present)(void *, void *, int);   /* methode C++ (this dans ecx) appelee en fastcall avec edx inutilise */
    if (!interp_on || !interp_enabled || mid_done || !nev[n_i] || !nev[p_i] || interval < 25 || interval > 45 || cam_n != cam_p) return;
    QueryPerformanceCounter(&t);
    if ((t.QuadPart - t_last.QuadPart) * 1000.0 / fq.QuadPart < interval / 2 - 2) return;   /* -2 ms : le temps de dessiner avant la vsync */
    mid_done = 1;
    memset(hk, 0, sizeof hk);
    unsigned k;
    for (i = 0; i < nev[p_i]; i++) if (vpos(ev[p_i][i].d, idx, &k)) hput(0, k, i);
    for (i = 0; i < nev[n_i]; i++) if (vpos(ev[n_i][i].d, idx, &k)) hput(1, k, i);
    replaying = 1; shadow_begin();
    for (i = 0; i < nev[n_i]; i++) {
        Ev *e = &rep[i];
        *e = ev[n_i][i];
        if ((n = vpos(e->d, idx, &k))) st_poly++;
        if (n && hget(1, k) == i && (m = hget(0, k)) >= 0) {
            st_match++;
            const unsigned *pd = ev[p_i][m].d;
            vpos(pd, pidx, &k);
            for (j = 0; j < n; j++) {
                short x = (short)(e->d[idx[j]] & 0xFFFF), y = (short)(e->d[idx[j]] >> 16);
                short px = (short)(pd[pidx[j]] & 0xFFFF), py = (short)(pd[pidx[j]] >> 16);
                int dx = x - px, dy = y - py;
                if (abs(dx) > 24 || abs(dy) > 24) continue;   /* saut (teleport, coupe) : pas de prediction */
                x = (short)(x + dx / 2); y = (short)(y + dy / 2);
                e->d[idx[j]] = (unsigned short)x | ((unsigned)(unsigned short)y << 16);
            }
        }
        if (!shadow_prim(e->d, orig[0xDA])) e->fn(e->d);
    }
    replaying = 0; shadow_begin();
    shadow_post(orig[0xDA]);
    r = *(void **)(B + 0x3FFEB0);
    present = (void (__fastcall *)(void *, void *, int))(*(void ***)r)[0x6C / 4];
    present(r, 0, 0);
    st_mid++;
}

static void __declspec(naked) stub_xor(void) {   /* remplace "xor byte ptr [0xA61C90],1" juste apres Present */
    __asm {
        pushad
        call frame_end
        popad
        xor byte ptr ds:[0xA61C90], 1
        ret
    }
}
static void __cdecl post_real(void) { shadow_post(orig[0xDA]); }
static void *pre_ecx;   /* B + 0x3FFEB0 */
static void __declspec(naked) stub_pre(void) {   /* remplace "mov ecx, [renderer]" juste avant Present : atmosphere par-dessus toute l'image */
    __asm {
        pushad
        call post_real
        popad
        mov ecx, pre_ecx
        mov ecx, [ecx]
        ret
    }
}
static void __declspec(naked) stub_mid(void) {   /* branche "pas encore l'heure" du limiteur d'images */
    __asm {
        pushad
        call mid_frame
        popad
        jmp dword ptr [mid_ret]
    }
}

static int patch(unsigned char *at, const void *bytes, int n) {
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(at, bytes, n); VirtualProtect(at, n, old, &old); FlushInstructionCache(GetCurrentProcess(), at, n);
    return 1;
}
static int rel_to(unsigned char *at) { return (int)(at + 5 + *(int *)(at + 1) - B); }   /* cible d'un call/jmp rel32, relative a B */

int interp_init(unsigned char *base) {   /* 1 si installe ; ne touche a rien si le code attendu n'est pas la */
    static const unsigned char XOR[7] = {0x80, 0x35, 0x90, 0x1C, 0xA6, 0x00, 0x01};
    unsigned char *px, *pm, *pe, buf[7]; Handler *tab; int i; DWORD old;
    B = base; px = B + 0x7BCBA; pm = B + 0xC2282; pe = B + 0x7AA5D; tab = (Handler *)(B + 0x3EBEC0);
    if (memcmp(px, XOR, 7) || pm[0] != 0x0F || pm[1] != 0x84 || pm + 6 + *(int *)(pm + 2) != B + 0xC29FE
        || pe[0] != 0xE8 || rel_to(pe) != 0x8B540) return 0;
    QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t_last);
    orig_e1 = (Handler)(B + 0x8B540); mid_ret = B + 0xC29FE;
    VirtualProtect(tab, 256 * sizeof(Handler), PAGE_READWRITE, &old);
    for (i = 0; i < 256; i++) { orig[i] = tab[i]; if (tab[i]) tab[i] = rec; }
    VirtualProtect(tab, 256 * sizeof(Handler), old, &old);
    buf[0] = 0xE8; *(int *)(buf + 1) = (int)((unsigned char *)rec_e1 - (pe + 5)); patch(pe, buf, 5);
    { unsigned char *pp = B + 0x7BCA7;   /* mov ecx, dword ptr [renderer] (8B 0D + adresse) */
      if (pp[0] == 0x8B && pp[1] == 0x0D && *(unsigned char **)(pp + 2) == B + 0x3FFEB0) {
          pre_ecx = B + 0x3FFEB0; buf[0] = 0xE8; *(int *)(buf + 1) = (int)((unsigned char *)stub_pre - (pp + 5)); buf[5] = 0x90; patch(pp, buf, 6); } }
    buf[0] = 0xE8; *(int *)(buf + 1) = (int)((unsigned char *)stub_xor - (px + 5)); buf[5] = 0x66; buf[6] = 0x90; patch(px, buf, 7);
    buf[0] = 0x0F; buf[1] = 0x84; *(int *)(buf + 2) = (int)((unsigned char *)stub_mid - (pm + 6)); patch(pm, buf, 6);
    return 1;
}
