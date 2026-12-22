/* Timer facon LiveSplit pour RE3 Classic REbirth, appele a chaque image par ddraw.dll (patch_fps.py).
   Logique et adresses reprises de l'autosplitter LiveSplit RE3aio.asl (deserteagle417), version REbirth :
   - IGT = total si fin de partie, sinon courant - sauvegarde + total (1/60 s)
   - depart : salle 13, camera 11, drapeau 0x8000000 ; reset : PV 65516 ou ancienne salle/camera 0xFF
   - fin : salle 14 depuis 15, camera 2, drapeau 0x4000, total qui change
   - un split a chaque porte, nomme d'apres route.txt (portes de la route dans l'ordre)
   Touche T : appui court = afficher/masquer, maintenue 1 s = reset manuel.
   Dessine aussi tout le HUD (vie, boss, FPS, touches) ; touche P : editeur de position/taille (hud_layout.txt). */
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define U8(a)  (*(volatile unsigned char *)(a))
#define U16(a) (*(volatile unsigned short *)(a))
#define U32(a) (*(volatile unsigned int *)(a))
#define STAGE  U16(0xA673C6)
#define ROOM   U8(0xA673C8)
#define CAM    U8(0xA673CA)
#define OLDRM  U8(0xA673CC)
#define OLDCAM U8(0xA673CE)
#define STATE  U32(0xA61CA0)
#define HP     U16(0xA620E0)
#define TOTAL  U32(0xA67378)
#define SAVE   U32(0xA61D64)
#define CURR   U32(0xA449D4)
#define MAXS 512
#define LOOKAHEAD 8   /* portes optionnelles de la route (Nemesis%, early crank...) que l'on peut sauter */

typedef struct { unsigned char from, to; char name[24]; } Door;
typedef struct { unsigned t; char name[24]; } Split;
static Door route[300];
static Split cur[MAXS], pb[MAXS];
static int nroute, idx, ncur, npb, pb_fin, loaded, visible, running, finished, full_run;
static unsigned offset, last_pos, last_total, tdown;
static char dir[MAX_PATH];

/* video.cpp */
int logo_show(float x, float y, float s); int gfx_init(void); int gfx_grab(void **bits, int *w, int *h); int gfx_put(const void *bits, int w, int h);
int rec_start(const char *file, int fps); void rec_stop(int keep); int rec_on(void); long rec_error(void); 
int play_open(const char *file, double at, float x0, float y0, float x1, float y1); void play_close(void); int play_poll(void); void play_pause(int on);
double play_time(void); double play_length(void); void play_seek(double t); void play_rate(double r);

/* ecran SPEEDRUN : 0 ferme, 1 ouverture (on entre dans l'ecran CONFIG du jeu), 2 menu, 3 sortie */
static int nat_st, nat_page, nat_after, nat_cur, nat_nav, btn_on; static unsigned nat_pad; static DWORD nat_t;
static int keydown(int vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}
static void path(char *out, const char *file) { sprintf(out, "%s%s", dir, file); }

static void ascii(char *o, const char *s, int n) {   /* la police du jeu n'a que l'ASCII */
    char *e = o + n - 1;
    for (; *s && *s != '\n' && *s != '\r' && o < e; s++) if (*s >= 32 && *s < 127) *o++ = *s;
    *o = 0;
}

static int read_splits(const char *file, Split *o, int *n) {   /* "FIN x" puis "temps nom" ; renvoie x */
    char p[MAX_PATH], line[128]; FILE *f; unsigned t; int k, fin = 0;
    *n = 0; path(p, file);
    if (!(f = fopen(p, "r"))) return 0;
    if (fgets(line, sizeof line, f)) fin = atoi(line + 4);
    while (*n < MAXS && fgets(line, sizeof line, f) && sscanf(line, "%u %n", &t, &k) == 1) {
        o[*n].t = t; ascii(o[*n].name, line + k, 24); (*n)++;
    }
    fclose(f);
    return fin;
}

static void load(void) {
    char p[MAX_PATH], line[128]; FILE *f; HMODULE m; unsigned a, b; int n;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCSTR)load, &m);
    GetModuleFileNameA(m, dir, MAX_PATH); *(strrchr(dir, '\\') + 1) = 0;
    path(p, "route.txt");
    if ((f = fopen(p, "r"))) {
        while (nroute < 300 && fgets(line, sizeof line, f))
            if (line[0] != '#' && sscanf(line, "%u %u %n", &a, &b, &n) == 2) {
                route[nroute].from = (unsigned char)a; route[nroute].to = (unsigned char)b;
                ascii(route[nroute].name, line + n, 24); nroute++;
            }
        fclose(f);
    }
    pb_fin = read_splits("re3_timer_pb.txt", pb, &npb);
}

int hdbg_init(unsigned char *base); void hdbg_reload(void); extern char hdbg_log[MAX_PATH];   /* hdbg.c : decors HD */
int interp_init(unsigned char *base); extern int interp_on; extern char interp_log[MAX_PATH], interp_dump[MAX_PATH];   /* interp.c : images intermediaires */
static void probe(void) {   /* sonde de recherche (60 FPS) : seulement si _hd_outils\probe\ON existe */
    char p[MAX_PATH], lg[MAX_PATH]; HMODULE m; void (__cdecl *f)(const char *);
    path(hdbg_log, "hdbg_log.txt");
    hdbg_init((unsigned char *)GetModuleHandleA("ddraw.dll"));
    interp_on = interp_init((unsigned char *)GetModuleHandleA("ddraw.dll"));   /* images intermediaires, touche K */
    path(p, "..\\probe\\IMMERSE");   /* essai : force le mode immersif, meme dans la demo du titre */
    if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) { extern int shadow_on, shadow_force; shadow_on = shadow_force = 1; }
    path(p, "..\\probe\\ON");
    if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) return;
    path(interp_log, "interp_log.txt"); path(interp_dump, "..\\probe\\PRIMS");   /* statistiques 60 FPS : mode recherche seulement */
    path(p, "..\\probe\\re3probe.dll"); path(lg, "..\\probe\\present_log.txt");
    if ((m = LoadLibraryA(p)) && (f = (void (__cdecl *)(const char *))GetProcAddress(m, "probe_start"))) f(lg);
}

static void save_pb(int fin) {
    char p[MAX_PATH]; FILE *f; int i;
    memcpy(pb, cur, sizeof(Split) * ncur); npb = ncur; pb_fin = fin;
    path(p, "re3_timer_pb.txt");
    if ((f = fopen(p, "w"))) {
        fprintf(f, "FIN %d\n", fin);
        for (i = 0; i < npb; i++) fprintf(f, "%u %s\n", pb[i].t, pb[i].name);
        fclose(f);
    }
}

/* trajet de Jill pendant la run (position monde, 30 echantillons/s), sauve a cote des splits (runs\*.trk) */
#define PX (*(volatile int *)0xA62048)
#define PZ (*(volatile int *)0xA62050)
typedef struct { unsigned t; unsigned char stage, room; short x, z; } Smp;
static Smp *rec; static int nrec, caprec;
static void rec_add(unsigned t) {
    if (nrec && t - rec[nrec - 1].t < 2) return;
    if (nrec == caprec) {
        Smp *n2 = caprec < (1 << 22) ? (Smp *)realloc(rec, sizeof(Smp) * (caprec ? caprec * 2 : 65536)) : 0;
        if (!n2) return;   /* plus de place : le trajet s'arrete la, la run continue */
        rec = n2; caprec = caprec ? caprec * 2 : 65536;
    }
    rec[nrec].t = t; rec[nrec].stage = (unsigned char)STAGE; rec[nrec].room = ROOM; rec[nrec].x = (short)PX; rec[nrec].z = (short)PZ; nrec++;
}

/* enregistrement complet pour la relecture (runs\*.rpl), une trame par image logique du jeu (30/s) :
   u32 t, u16 touches (0xA61C78), u8 menu (0xA6737D : 3 = inventaire/carte), u8 camera, u8 stage, u8 salle, u8 n,
   puis n entites (table 0xA621E4, case 0 = Jill) : u8 case, u8 type, u8 anim (+0xC8), u8 image (+0xC9),
   s16 angle (+0x6E), s16 x, y, z (+0x34/38/3C), s16 PV (+0xCC). En-tete du fichier : "RPL1". */
static unsigned char *rpl; static int nrpl, caprpl;
/* touches exactes (runs\*.ilog, "INP2") : une entree a chaque lecture de la manette par le jeu : u32 temps de jeu, u16 touches, u16 libre, u32 0xA61CA0, u32 0xA6737C. */
typedef struct { unsigned t; unsigned short pad, spare; unsigned state, state2; } Inp;   /* state = 0xA61CA0, state2 = 0xA6737C : phase du jeu (scene, porte, chargement) */
static Inp *ilog; static int nilog, capilog;
static void inp_add(unsigned t, unsigned short pad) {   /* + phase du jeu, pour recaler la relecture apres une scene ou un chargement */
    if (capilog < 0) return;
    if (nilog == capilog) {
        Inp *n2 = capilog < (1 << 22) ? (Inp *)realloc(ilog, sizeof(Inp) * (capilog ? capilog * 2 : 65536)) : 0;
        if (!n2) { capilog = -1; return; }   /* plus de place : la relecture exacte s'arrete la */
        ilog = n2; capilog = capilog ? capilog * 2 : 65536;
    }
    ilog[nilog].t = t; ilog[nilog].pad = pad; ilog[nilog].spare = 0; ilog[nilog].state = STATE; ilog[nilog].state2 = U32(0xA6737C); nilog++;
}
static void rpl_put(const void *d, int n) {
    if (nrpl + n > caprpl) {
        int nc = caprpl ? caprpl * 2 : 1 << 20; unsigned char *n2;
        if (nc > 64 << 20 || !(n2 = (unsigned char *)realloc(rpl, nc))) { caprpl = -1; return; }   /* plus de place : la relecture s'arrete la */
        rpl = n2; caprpl = nc;
    }
    if (caprpl > 0) { memcpy(rpl + nrpl, d, n); nrpl += n; }
}
static void rpl_add(unsigned t) {
    static unsigned last; unsigned char h[11], e[14], n = 0; unsigned **tab = (unsigned **)0xA621E4, **end = *(unsigned ***)0xA6228C; int i;
    if (caprpl < 0 || (nrpl && t - last < 2)) return;
    last = t;
    memcpy(h, &t, 4); memcpy(h + 4, (void *)0xA61C78, 2); h[6] = U8(0xA6737D); h[7] = (unsigned char)CAM; h[8] = (unsigned char)STAGE; h[9] = (unsigned char)ROOM; h[10] = 0;
    rpl_put(h, 11); if (caprpl < 0) return;
    for (i = 0; tab + i < end && i < 40; i++) {
        unsigned char *b = (unsigned char *)tab[i]; short v;
        if (!b) continue;
        e[0] = (unsigned char)i; e[1] = b[0x4A]; e[2] = b[0xC8]; e[3] = b[0xC9]; memcpy(e + 4, b + 0x6E, 2);
        v = (short)*(int *)(b + 0x34); memcpy(e + 6, &v, 2);   /* shortcut: positions gardees sur 16 bits comme le .trk, a elargir si une salle depasse +-32767 */
        v = (short)*(int *)(b + 0x38); memcpy(e + 8, &v, 2);
        v = (short)*(int *)(b + 0x3C); memcpy(e + 10, &v, 2);
        memcpy(e + 12, b + 0xCC, 2);
        rpl_put(e, 14); if (caprpl < 0) return;
        n++;
    }
    rpl[nrpl - 1 - n * 14] = n;
}

/* etat de la partie a chaque porte (runs\*.rst) pour relancer une salle a l'identique dans le moteur :
   le jeu appelle 0x42E700 (depuis 0x42E21B) pour passer une porte ; on s'intercale juste avant.
   Bloc : "DOOR" (ou "STRT" au depart de la run), u32 t, 16 octets de la fiche de porte ([0xA61CD8] : x, y, z, angle, stage, salle, camera, ?, modele de porte...), u16 hasard (0x51F19C),
   puis la zone 0xA60000-0xA6FFFF codee en XOR avec la photo precedente : suites (u16 zeros, u16 n, n octets). */
#define SNAP_A 0xA60000
#define SNAP_N 0x10000
static unsigned char *rst, *snap_prev; static int nrst, caprst, rst_on; static unsigned cur_t;
static void rst_put(const void *d, int n) {
    if (caprst < 0) return;
    if (nrst + n > caprst) {
        int nc = caprst ? caprst * 2 : 1 << 20; unsigned char *n2;
        while (nc < nrst + n) nc *= 2;
        if (nc > 96 << 20 || !(n2 = (unsigned char *)realloc(rst, nc))) { caprst = -1; return; }
        rst = n2; caprst = nc;
    }
    memcpy(rst + nrst, d, n); nrst += n;
}
/* etat complet des monstres (runs\*.mon) au 1er instant jouable de chaque salle : le jeu les cree au chargement avec son hasard,
   la relecture les remet tels quels. Bloc : "MONS", u32 t, u16 hasard, u16 n (portes passees : 0 = depart), u8 stage, u8 salle, u8 nb,
   puis nb fois : u8 case, MON_SZ octets de la fiche de l'entite. */
#define MON_SZ 0x400   /* zombie : fiches espacees de 0xA10 ; la copie s'arrete avant la fiche suivante */
static unsigned char *mon; static int nmon, capmon, mon_wait, mon_door, mon_from;   /* mon_from : salle quittee (la porte appelle avant le changement de salle) */
static void mon_put(const void *d, int n) {
    if (capmon < 0) return;
    if (nmon + n > capmon) {
        int nc = capmon ? capmon * 2 : 1 << 18; unsigned char *n2;
        while (nc < nmon + n) nc *= 2;
        if (nc > 32 << 20 || !(n2 = (unsigned char *)realloc(mon, nc))) { capmon = -1; return; }
        mon = n2; capmon = nc;
    }
    memcpy(mon + nmon, d, n); nmon += n;
}
static void mons_snapshot(void) {
    unsigned char hd[15], **tab = (unsigned char **)0xA621E4, **end = *(unsigned char ***)0xA6228C; int k, nb = 0;
    for (k = 1; tab + k < end && k < 40; k++) if (tab[k]) nb++;
    memcpy(hd, "MONS", 4); memcpy(hd + 4, &cur_t, 4); memcpy(hd + 8, (void *)0x51F19C, 2); memcpy(hd + 10, &mon_door, 2);
    hd[12] = (unsigned char)STAGE; hd[13] = ROOM; hd[14] = (unsigned char)nb;
    mon_put(hd, 15);
    for (k = 1; tab + k < end && k < 40; k++) if (tab[k]) { unsigned char c = (unsigned char)k; mon_put(&c, 1); mon_put(tab[k], MON_SZ); }
}
static void door_snapshot(const char *tag) {   /* tag "DOOR" (porte) ou "STRT" (depart de la run) */
    static unsigned char x[SNAP_N]; unsigned char hd[26], *cur = (unsigned char *)SNAP_A, *door = *(unsigned char **)0xA61CD8; int i, j;
    if (!rst_on || caprst < 0) return;
    if (tag[0] == 'S') mon_door = 0; else mon_door++;
    mon_wait = 1; mon_from = tag[0] == 'S' ? -1 : (STAGE << 8 | ROOM);   /* etat des monstres au 1er instant jouable de la salle qui suit */
    if (!snap_prev && !(snap_prev = (unsigned char *)calloc(1, SNAP_N))) return;
    memcpy(hd, tag, 4); memcpy(hd + 4, &cur_t, 4);
    if (door && tag[0] == 'D') memcpy(hd + 8, door, 16); else memset(hd + 8, 0, 16);
    memcpy(hd + 24, (void *)0x51F19C, 2);
    rst_put(hd, 26);
    for (i = 0; i < SNAP_N; i++) x[i] = cur[i] ^ snap_prev[i];
    memcpy(snap_prev, cur, SNAP_N);
    for (i = 0; i < SNAP_N; ) {
        unsigned short z = 0, n = 0;
        while (i < SNAP_N && !x[i] && z < 0xFFFF) { i++; z++; }
        for (j = i; j < SNAP_N && n < 0xFFFF && (x[j] || (j + 1 < SNAP_N && x[j + 1])); j++) n++;
        rst_put(&z, 2); rst_put(&n, 2); rst_put(x + i, n); i += n;
    }
}
static void side_path(char *out, const char *txt, const char *ext);
/* ---------- relecture dans le moteur, par la demo du jeu (celle du titre) ----------
   Le titre lance une demo ainsi (0x4546E4) : [0xA5DC08] = donnees, [0xA61C95] = 3, tache 1 = 0x431C30, drapeau 0x10000000.
   Donnees (lues en 0x42E930) : 0x708 octets copies en 0xA67378 (fin du bloc de sauvegarde), puis Jill : x, y, z, angle (+0x708..+0x70E),
   PV (+0x710), arme (+0x712), hasard (+0x714), +0x718, nombre de trames (+0x71A), touches (+0x71C). La partie demarre direct dans la salle.
   Les touches viennent de nous (temps de jeu -> trame du .rpl) ; a chaque porte, on remet l'etat enregistre. A la fin, le jeu revient
   seul au titre (etat 2 de 0xA5DC0E : fondu), et on rouvre l'historique. */
static unsigned char rp_snap[SNAP_N], rp_doorrec[16], rp_demo[0x2000];
static unsigned *rp_t, rp_t0, rp_tend, rp_tstart; static unsigned short *rp_pad; static short (*rp_xz)[2];
static int rp_n, rp_on, rp_sync, rp_back, rp_lag; static Inp *rp_in; static int rp_nin, rp_ii; static unsigned char *rp_raw; static long *rp_off;   /* .rpl entier et debut de chaque trame (entites) */   /* touches exactes (.ilog) et prochaine entree */   /* rp_back : rouvrir l'historique au retour au titre */
static unsigned char *rp_rst; static long rp_rstn, rp_next;
static unsigned short rp_rng; static FILE *rp_log;
static unsigned char *rp_mon; static long rp_monn; static int rp_monwait, rp_mondoor;   /* .mon de la run ; salle attendue (portes passees) */
static unsigned rp_igt(void) { return (STATE & 0x4000) ? TOTAL : CURR - SAVE + TOTAL; }
static long rp_block(long o, int *start) {   /* applique un bloc du .rst a rp_snap ; renvoie la position du bloc suivant, -1 si fini */
    int i = 0; unsigned short z, n;
    if (o + 26 > rp_rstn || (memcmp(rp_rst + o, "DOOR", 4) && memcmp(rp_rst + o, "STRT", 4))) return -1;
    *start = rp_rst[o] == 'S';
    memcpy(&rp_t0, rp_rst + o + 4, 4); memcpy(rp_doorrec, rp_rst + o + 8, 16); memcpy(&rp_rng, rp_rst + o + 24, 2); o += 26;
    while (i < SNAP_N) {
        if (o + 4 > rp_rstn) return -1;
        memcpy(&z, rp_rst + o, 2); memcpy(&n, rp_rst + o + 2, 2); o += 4; i += z;
        if (o + n > rp_rstn || i + n > SNAP_N) return -1;
        while (n--) rp_snap[i++] ^= rp_rst[o++];
    }
    return o;
}
#define SN(a) (rp_snap + ((a) - SNAP_A))
static void rp_demo_build(int start) {   /* donnees de demo : l'etat de la salle ou commence la relecture */
    unsigned char *d = rp_demo; short v;
    memset(d, 0, sizeof rp_demo);
    memcpy(d, SN(0xA67378), 0x708);
    memcpy(d + 0x710, SN(0xA620E0), 2); d[0x712] = *SN(0xA6205E); memcpy(d + 0x714, &rp_rng, 2); memcpy(d + 0x718, SN(0xA673D2), 2);
    if (start) {   /* debut de la run : Jill la ou elle etait */
        v = (short)*(int *)SN(0xA62048); memcpy(d + 0x708, &v, 2); v = (short)*(int *)SN(0xA6204C); memcpy(d + 0x70A, &v, 2);
        v = (short)*(int *)SN(0xA62050); memcpy(d + 0x70C, &v, 2); memcpy(d + 0x70E, SN(0xA62082), 2);
    } else {   /* derriere la porte : meme calcul que le jeu (0x42E7C7..0x42E875) */
        unsigned short st = d[0x4E] | d[0x4F] << 8, rm = d[0x50] | d[0x51] << 8, prev = (unsigned short)(((st + 1) << 8) + rm);
        memcpy(d + 0x54, &prev, 2);
        d[0x50] = rp_doorrec[9]; d[0x51] = 0; d[0x52] = rp_doorrec[10]; d[0x53] = 0; d[0x4E] = rp_doorrec[8] % 9; d[0x4F] = 0;
        memcpy(d + 0x708, rp_doorrec, 8);   /* x, y, z, angle */
    }
}
static void rp_puppet(void) {   /* recale chaque monstre sur la trame enregistree a ce temps de jeu (position, angle, PV) */
    unsigned igt = rp_igt(); int lo = 0, hi = rp_n - 1, m, k; unsigned char *f, **tab = (unsigned char **)0xA621E4, **end = *(unsigned char ***)0xA6228C;
    if (!rp_raw || !rp_n || (STATE & 0x10000)) return;   /* pas pendant une scene */
    while (lo < hi) { m = (lo + hi + 1) / 2; if (rp_t[m] <= igt) lo = m; else hi = m - 1; }
    if (rp_t[lo] != igt) return;   /* pas de trame a ce temps exact : on laisse le jeu */
    f = rp_raw + rp_off[lo];
    if (f[8] != (unsigned char)STAGE || f[9] != ROOM) return;   /* autre salle : rien a recaler */
    for (k = 0; k < f[10]; k++) {
        unsigned char *e = f + 11 + k * 14, *b; short v;
        if (!e[0] || tab + e[0] >= end || !(b = tab[e[0]]) || b[0x4A] != e[1]) continue;   /* Jill (case 0) : le jeu la deplace lui-meme (changements de camera) ; entite absente ou d'un autre type */
        memcpy(&v, e + 6, 2); *(int *)(b + 0x34) = v; *(short *)(b + 0x40) = v;
        memcpy(&v, e + 8, 2); *(int *)(b + 0x38) = v; *(short *)(b + 0x42) = v;
        memcpy(&v, e + 10, 2); *(int *)(b + 0x3C) = v; *(short *)(b + 0x44) = v;
        memcpy(b + 0x6E, e + 4, 2); memcpy(b + 0xCC, e + 12, 2);
    }
}
#define RP_PHASE(s, s2) (((s) & 0x01C10000u) | ((s2) & 0x800u))   /* scene, porte, changement de salle ; attente de porte */
static void rp_seek(unsigned t) { for (rp_ii = 0; rp_ii < rp_nin && rp_in[rp_ii].t < t; rp_ii++) ; }   /* 1re lecture de manette enregistree a partir de t */
static int rp_mon_apply(void) {   /* 1er instant jouable d'une salle : monstres et hasard comme dans la run, temps et touches recales */
    long o = 4; unsigned short n; unsigned t; int k, nb;
    unsigned char **tab = (unsigned char **)0xA621E4, **end = *(unsigned char ***)0xA6228C;
    while (rp_mon && o + 15 <= rp_monn && !memcmp(rp_mon + o, "MONS", 4)) {
        memcpy(&n, rp_mon + o + 10, 2); nb = rp_mon[o + 14];
        if (o + 15 + (long)nb * (1 + MON_SZ) > rp_monn) return 0;
        if (n == rp_mondoor && rp_mon[o + 12] == (unsigned char)STAGE && rp_mon[o + 13] == ROOM) break;
        o += 15 + (long)nb * (1 + MON_SZ);
    }
    if (!rp_mon || o + 15 > rp_monn || memcmp(rp_mon + o, "MONS", 4)) return 0;
    memcpy(&t, rp_mon + o + 4, 4); memcpy((void *)0x51F19C, rp_mon + o + 8, 2);
    for (k = 0; k < nb; k++) {
        unsigned char *r = rp_mon + o + 15 + k * (1 + MON_SZ), *b, **q; int j, sl = r[0], lim = MON_SZ;
        if (tab + sl >= end || !(b = tab[sl]) || b[0x4A] != r[1 + 0x4A]) continue;   /* absent ou d'un autre type : on laisse */
        for (q = tab; q < end; q++) if (*q > b && *q - b < lim) lim = (int)(*q - b);   /* jamais sur la fiche voisine */
        for (j = 0; j + 4 <= lim; j += 4) {   /* tout sauf les pointeurs (adresses propres a cette partie) */
            unsigned a, v; memcpy(&a, b + j, 4); memcpy(&v, r + 1 + j, 4);
            if ((a >= 0x400000 && a < 0x4000000) || (v >= 0x400000 && v < 0x4000000)) continue;
            memcpy(b + j, &v, 4);
        }
    }
    if (!rp_sync) { SAVE = CURR + TOTAL - t; rp_seek(t); }   /* le chargement a dure plus ou moins longtemps : on se recale ici */
    if (rp_log) fprintf(rp_log, "MONS t=%u door %u room %u nb %d\n", t, n, ROOM, nb);
    return 1;
}
/* En demo, le jeu remet le hasard (0x51F19C) et 0xA673D2 aux valeurs des donnees de demo a chaque chargement de salle :
   pendant une relecture on neutralise ces ecritures (la relecture remet elle-meme le hasard exact de la run). Remis a la fin. */
static void rp_demo_patch(int on) {
    static const unsigned at[10] = { 0x42D457, 0x42E608, 0x42E6D1, 0x46BAB8, 0x46BAF9, 0x42D45D, 0x42E60E, 0x42E6D7, 0x46BABE, 0x46BAFF };
    static const unsigned char rng[6] = { 0x89, 0x0D, 0x9C, 0xF1, 0x51, 0x00 }, w2[7] = { 0x66, 0x89, 0x15, 0xD2, 0x73, 0xA6, 0x00 };
    static int done; int i;
    if (on == done) return;
    for (i = 0; i < 10; i++) {
        unsigned char *p = (unsigned char *)at[i]; const unsigned char *orig = i < 5 ? rng : w2; int n = i < 5 ? 6 : 7; DWORD old;
        if (memcmp(p, on ? orig : (const unsigned char *)"\x90\x90\x90\x90\x90\x90\x90", n)) continue;   /* code inattendu : on n'y touche pas */
        VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
        if (on) memset(p, 0x90, n); else memcpy(p, orig, n);
        VirtualProtect(p, n, old, &old); FlushInstructionCache(GetCurrentProcess(), p, n);
    }
    done = on;
}
static void rp_stop(void) { rp_demo_patch(0); rp_on = 0; if (rp_log) { fclose(rp_log); rp_log = 0; } }
static int replay_load(const char *txt, int door) {   /* runs\<txt> : prepare la relecture depuis la porte door (-1 : debut de la run) */
    char p[MAX_PATH]; FILE *f; long sz, o; unsigned char *b; int k = -1, st = 0, i;
    rp_stop(); free(rp_rst); rp_rst = 0; free(rp_t); free(rp_pad); free(rp_xz); rp_t = 0; rp_pad = 0; rp_xz = 0; rp_n = 0; free(rp_in); rp_in = 0; rp_nin = 0; free(rp_raw); rp_raw = 0; free(rp_off); rp_off = 0;
    side_path(p, txt, ".rst");
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); rp_rstn = ftell(f); fseek(f, 0, SEEK_SET);
    if (rp_rstn < 4 || !(rp_rst = (unsigned char *)malloc(rp_rstn)) || fread(rp_rst, 1, rp_rstn, f) != (size_t)rp_rstn || memcmp(rp_rst, "RST2", 4)) { fclose(f); return 0; }
    fclose(f);
    memset(rp_snap, 0, SNAP_N); o = 4;
    if (door < 0) { if ((o = rp_block(o, &st)) < 0 || !st) return 0; }   /* debut de run : bloc STRT (runs depuis 1.0.4) */
    else while (k < door) { if ((o = rp_block(o, &st)) < 0) return 0; if (!st) k++; }
    rp_next = o;
    side_path(p, txt, ".rpl");
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    b = sz >= 4 ? (unsigned char *)malloc(sz) : 0;
    if (!b || fread(b, 1, sz, f) != (size_t)sz || memcmp(b, "RPL1", 4)) { fclose(f); free(b); return 0; }
    fclose(f);
    rp_t = (unsigned *)malloc(sz / 11 * 4); rp_pad = (unsigned short *)malloc(sz / 11 * 2); rp_xz = (short (*)[2])malloc(sz / 11 * 4); rp_off = (long *)malloc(sz / 11 * sizeof(long));
    for (o = 4; rp_t && rp_pad && rp_xz && rp_off && o + 11 <= sz; ) {
        unsigned char ne = b[o + 10];
        if (o + 11 + ne * 14 > sz) break;   /* trame coupee (fichier abime) : on s'arrete la */
        rp_off[rp_n] = o; memcpy(&rp_t[rp_n], b + o, 4); memcpy(&rp_pad[rp_n], b + o + 4, 2); rp_xz[rp_n][0] = rp_xz[rp_n][1] = 0;
        if (ne && b[o + 11] == 0) { memcpy(&rp_xz[rp_n][0], b + o + 11 + 6, 2); memcpy(&rp_xz[rp_n][1], b + o + 11 + 10, 2); }
        rp_n++; o += 11 + ne * 14;
    }
    rp_raw = b;   /* garde pour recaler les entites a chaque image */
    if (!rp_n) return 0;
    rp_tend = rp_t[rp_n - 1];
    rp_tstart = rp_t0;   /* derriere une porte : on part de l'image juste avant le 1er pas de Jill (pendant l'animation de porte, les touches tenues ne font rien) */
    if (door >= 0) {
        short dx = (short)(rp_doorrec[0] | rp_doorrec[1] << 8), dz = (short)(rp_doorrec[4] | rp_doorrec[5] << 8);
        for (i = 0; i < rp_n && !(rp_t[i] >= rp_t0 && rp_xz[i][0] == dx && rp_xz[i][1] == dz); i++) ;   /* Jill arrivee derriere la porte */
        while (i + 1 < rp_n && rp_xz[i + 1][0] == dx && rp_xz[i + 1][1] == dz) i++;                     /* ... jusqu'a ce qu'elle bouge */
        if (i < rp_n) rp_tstart = rp_t[i];
    }
    side_path(p, txt, ".ilog");   /* touches exactes (runs depuis 1.0.4) ; sinon touches du .rpl selon le temps de jeu */
    if ((f = fopen(p, "rb"))) {
        char m[4];
        fseek(f, 0, SEEK_END); sz = ftell(f) - 4; fseek(f, 0, SEEK_SET);
        if (sz > 0 && fread(m, 1, 4, f) == 4 && !memcmp(m, "INP2", 4) && (rp_in = (Inp *)malloc(sz))) rp_nin = (int)fread(rp_in, sizeof(Inp), sz / sizeof(Inp), f);
        fclose(f);
    }
    free(rp_mon); rp_mon = 0; rp_monn = 0;
    side_path(p, txt, ".mon");   /* etat des monstres (runs depuis 1.0.4) */
    if ((f = fopen(p, "rb"))) {
        fseek(f, 0, SEEK_END); rp_monn = ftell(f); fseek(f, 0, SEEK_SET);
        if (rp_monn < 4 || !(rp_mon = (unsigned char *)malloc(rp_monn)) || fread(rp_mon, 1, rp_monn, f) != (size_t)rp_monn || memcmp(rp_mon, "MON1", 4)) { free(rp_mon); rp_mon = 0; rp_monn = 0; }
        fclose(f);
    }
    rp_mondoor = door < 0 ? 0 : door + 1; rp_monwait = 1;
    rp_demo_build(door < 0);
    return 1;
}
static void rp_notext(void) { U8(0xA67CDB) = 0; ((void (*)(void))0x42D310)(); }   /* remplace 0x431C30 (speech d'intro, 3 x 3 s) : meme fin de tache, sans texte */
static void replay_go(void) {   /* depuis le titre : lance la demo du jeu avec nos donnees */
    rp_demo_patch(1); memcpy((void *)0x51F19C, rp_demo + 0x714, 2); U16(0xA673D2) = (unsigned short)(rp_demo[0x718] | rp_demo[0x719] << 8);
    *(unsigned char **)0xA5DC08 = rp_demo; U8(0xA6205E) = rp_demo[0x712];
    U8(0xA5DC0E) = 0; U32(0xA5DC10) = 0; U8(0xA61C95) = 3;
    ((void (*)(int, void *))0x42D2D0)(1, (void *)rp_notext);
    U32(0xA61CA0) = (U32(0xA61CA0) & ~0x1000u) | 0x10000000;
    U8(0xA449E0) = 4;   /* le titre attend la fin de la demo */
    rp_on = 1; rp_sync = 1;
}
static void replay_end(void) {   /* fondu puis retour au titre, comme a la fin d'une demo */
    if (!rp_on) return;
    rp_stop(); U8(0xA5DC0E) = 2; rp_back = 1;
}
static int rp_door_hook(void) {   /* a chaque porte : on remet l'etat de la porte suivante enregistree */
    int st;
    if (!rp_on) return 0;
    do if ((rp_next = rp_block(rp_next, &st)) < 0) { replay_end(); return 0; } while (st);
    if (rp_log) {   /* diagnostic : zones de 0xA60000-0xA6FFFF qui different de la run a cette porte */
        const unsigned char *live = (const unsigned char *)SNAP_A; int i = 0, n = 0;
        while (i < SNAP_N && n < 400) {
            int j; if (live[i] == rp_snap[i]) { i++; continue; }
            for (j = i; j < SNAP_N && j < i + 16 && live[j] != rp_snap[j]; j++) ;
            fprintf(rp_log, "DIFF %06X len %d live", SNAP_A + i, j - i);
            { int k; for (k = i; k < j && k < i + 8; k++) fprintf(rp_log, " %02X", live[k]); fprintf(rp_log, " rec"); for (k = i; k < j && k < i + 8; k++) fprintf(rp_log, " %02X", rp_snap[k]); }
            fprintf(rp_log, "\n"); i = j + 1; n++;
        }
    }
    memcpy((void *)0xA67178, SN(0xA67178), 0x908);   /* bloc de sauvegarde */
    memcpy((void *)0xA620E0, SN(0xA620E0), 2);       /* PV de Jill */
    memcpy((void *)0x51F19C, &rp_rng, 2); memcpy(rp_demo + 0x714, &rp_rng, 2);   /* la demo remet aussi ce hasard a la porte */
    SAVE = CURR + TOTAL - rp_t0;   /* temps de jeu remis a celui de l'enregistrement */
    rp_mondoor++; rp_monwait = 1;
    rp_seek(rp_t0);
    *(unsigned char **)0xA61CD8 = rp_doorrec;
    if (rp_log) fprintf(rp_log, "DOOR t=%u room=%u stage=%u\n", rp_t0, rp_doorrec[9], rp_doorrec[8] % 9);
    return 1;
}
static unsigned __cdecl rp_padval(void) {   /* touches de la trame enregistree pour le temps de jeu actuel */
    unsigned igt; int lo = 0, hi = rp_n - 1, m;
    if (rp_sync) { if (!(STATE & 0x8000000)) return 0; SAVE = CURR + TOTAL - rp_tstart; rp_seek(rp_tstart); rp_sync = 0; if (!rp_mon) memcpy((void *)0x51F19C, rp_demo + 0x714, 2); }   /* 1re image jouable ; hasard du depart (sinon : celui du .mon) */   /* 1re image jouable */
    igt = rp_igt() + rp_lag;
    if (igt > rp_tend || (rp_nin && rp_ii >= rp_nin)) { replay_end(); return 0; }
    if (rp_nin) {   /* touches exactes : la meme suite de lectures que pendant la run, recalee sur la phase du jeu */
        unsigned ph = RP_PHASE(STATE, U32(0xA6737C)); int j;
        if (ph != RP_PHASE(rp_in[rp_ii].state, rp_in[rp_ii].state2)) {   /* scene ou chargement plus court/long qu'a l'enregistrement */
            for (j = rp_ii; j < rp_nin && j < rp_ii + 900 && RP_PHASE(rp_in[j].state, rp_in[j].state2) != ph; j++) ;
            if (j < rp_nin && j < rp_ii + 900) rp_ii = j;   /* la run est passee dans cette phase plus loin : on y va */
            else { if (rp_log) fprintf(rp_log, "%u hold %08X\n", igt, ph); return 0; }   /* sinon on attend que le jeu la rattrape */
        }
        if (rp_log) fprintf(rp_log, "%u %u %04X jill %d %d ph %08X\n", igt, rp_in[rp_ii].t, rp_in[rp_ii].pad, *(int *)0xA62048, *(int *)0xA62050, ph);
        return rp_in[rp_ii++].pad;
    }
    while (lo < hi) { m = (lo + hi + 1) / 2; if (rp_t[m] <= igt) lo = m; else hi = m - 1; }
    if (rp_log) fprintf(rp_log, "%u %u %04X jill %d %d rec %d %d\n", igt - rp_lag, rp_t[lo], rp_pad[lo], *(int *)0xA62048, *(int *)0xA62050, rp_xz[lo][0], rp_xz[lo][1]);
    return rp_pad[lo];
}
static unsigned __cdecl pad_filter(unsigned raw) {   /* chaque lecture de la manette : relecture, sinon enregistrement pendant une run */
    if (rp_on) return rp_padval();
    nat_pad = raw;
    if (nat_st == 1) return (GetTickCount() - nat_t) / 120 & 1 ? 0x80 : 0;   /* valide CONFIG a la place du joueur */
    if (nat_st || btn_on) return 0;   /* notre menu ou notre bouton a la main : le jeu n'entend rien */
    if (running && full_run) inp_add(rp_igt(), (unsigned short)raw);
    return raw;
}
__declspec(naked) static void pad_stub(void) {   /* en jeu, remplace "not eax / and eax,0xFFFF" en 0x42F1FD */
    __asm {
        not eax
        and eax, 0xFFFF
        push ecx
        push edx
        push eax
        call pad_filter
        add esp, 4
        pop edx
        pop ecx
        ret
    }
}
__declspec(naked) static void pad_stub_demo(void) {   /* en demo (0x42F2C2) : ecx = etat de la demo ; 0 = nos touches, pas celles du fichier */
    __asm {
        not eax
        and eax, 0xFFFF
        cmp rp_on, 0
        je done
        push edx
        push eax
        call pad_filter
        add esp, 4
        pop edx
        cmp rp_on, 0
        je done
        xor ecx, ecx
        mov byte ptr ds:[0xA5DC0E], 0
    done:
        ret
    }
}
static void pad_hook_install(void) {   /* les deux lectures de la manette (en jeu 0x42F1FD, en demo 0x42F2C2) */
    static const unsigned char want[7] = { 0xF7, 0xD0, 0x25, 0xFF, 0xFF, 0x00, 0x00 };
    static const unsigned at[2] = { 0x42F1FD, 0x42F2C2 }; void *fn[2]; int i;
    fn[0] = (void *)pad_stub; fn[1] = (void *)pad_stub_demo;
    for (i = 0; i < 2; i++) {
        unsigned char *p = (unsigned char *)at[i], c[7]; DWORD old; int rel = (int)((unsigned char *)fn[i] - (p + 5));
        if (memcmp(p, want, 7)) continue;   /* code inattendu : pas de relecture des touches ici */
        c[0] = 0xE8; memcpy(c + 1, &rel, 4); c[5] = c[6] = 0x90;
        VirtualProtect(p, 7, PAGE_EXECUTE_READWRITE, &old); memcpy(p, c, 7); VirtualProtect(p, 7, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 7);
    }
}
static void door_hook(void) { if (!rp_door_hook()) door_snapshot("DOOR"); ((void (*)(void))0x42E700)(); }
static void door_hook_install(void) {   /* remplace "call 0x42E700" en 0x42E21B par un appel a door_hook */
    unsigned char *p = (unsigned char *)0x42E21B; DWORD old; int rel = (int)((unsigned char *)door_hook - (p + 5));
    if (p[0] != 0xE8 || *(int *)(p + 1) != (int)(0x42E700 - 0x42E220)) return;   /* code inattendu : pas d'enregistrement d'etat */
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old); memcpy(p + 1, &rel, 4); VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}

static char vid_name[40]; static int rec_arm, run_saved;   /* video de la run en cours (une seule, du depart a la fin) ; a lancer ; run gardee dans l'historique */
static void side_path(char *out, const char *txt, const char *ext);
static void video_dir(char *p) {   /* <jeu>\RE3 Speedrun Videos\ */
    GetModuleFileNameA(0, p, MAX_PATH); strcpy(strrchr(p, '\\') + 1, "RE3 Speedrun Videos\\"); CreateDirectoryA(p, 0);
}
static int load_vid(const char *txt, char *file) {   /* video d'une run (runs\\<run>.vid contient son nom) ; 1 si elle est encore la */
    char p[MAX_PATH], nm[40]; FILE *f;
    side_path(p, txt, ".vid");
    if (!(f = fopen(p, "r"))) return 0;
    if (fscanf(f, "%39s", nm) != 1 || strpbrk(nm, "\\/:")) nm[0] = 0;
    fclose(f);
    if (!nm[0]) return 0;
    video_dir(file); strcat(file, nm);
    return GetFileAttributesA(file) != INVALID_FILE_ATTRIBUTES;
}

static SYSTEMTIME run_start;   /* heure du depart officiel : nom du fichier de la run */
static void save_run(int fin) {   /* chaque run (finie ou non) : runs\AAAA-MM-JJ_HH-MM-SS.txt, meme format que le PB */
    char p[MAX_PATH], nm[48]; FILE *f; int i; SYSTEMTIME s = run_start;
    path(p, "runs"); CreateDirectoryA(p, 0);
    sprintf(nm, "runs\\%04u-%02u-%02u_%02u-%02u-%02u.txt", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond);
    path(p, nm);
    if ((f = fopen(p, "w"))) {
        fprintf(f, "FIN %d\n", fin);
        for (i = 0; i < ncur; i++) fprintf(f, "%u %s\n", cur[i].t, cur[i].name);
        fclose(f);
    }
    strcpy(strrchr(p, '.'), ".vid");
    if (vid_name[0] && (f = fopen(p, "w"))) { fprintf(f, "%s\n", vid_name); fclose(f); }
    run_saved = 1;
    strcpy(strrchr(p, '.'), ".trk");
    if (nrec && (f = fopen(p, "wb"))) { fwrite(rec, sizeof(Smp), nrec, f); fclose(f); }
    strcpy(strrchr(p, '.'), ".rpl");
    if (nrpl && (f = fopen(p, "wb"))) { fwrite("RPL1", 1, 4, f); fwrite(rpl, 1, nrpl, f); fclose(f); }
    strcpy(strrchr(p, '.'), ".ilog");
    if (nilog && (f = fopen(p, "wb"))) { fwrite("INP2", 1, 4, f); fwrite(ilog, sizeof(Inp), nilog, f); fclose(f); }
    strcpy(strrchr(p, '.'), ".mon");
    if (nmon && (f = fopen(p, "wb"))) { fwrite("MON1", 1, 4, f); fwrite(mon, 1, nmon, f); fclose(f); }
    strcpy(strrchr(p, '.'), ".rst");
    if (nrst && (f = fopen(p, "wb"))) { fwrite("RST2", 1, 4, f); fwrite(rst, 1, nrst, f); fclose(f); }
}

static void fmt(char *o, unsigned t) {   /* 1/60 s -> h:mm:ss.cc (centiemes) */
    unsigned s = t / 60, c = (t % 60) * 100 / 60;
    if (s >= 3600) sprintf(o, "%u:%02u:%02u.%02u", s / 3600, s / 60 % 60, s % 60, c);
    else sprintf(o, "%u:%02u.%02u", s / 60, s % 60, c);
}

static const char *door_name(unsigned from, unsigned to) {   /* avance dans la route, sinon nom generique */
    static char g[24]; int j;
    for (j = idx; j < nroute && j < idx + LOOKAHEAD; j++)
        if (route[j].from == from && route[j].to == to) { idx = j + 1; return route[j].name; }
    sprintf(g, "Room %X%02X", STAGE + 1, from);
    return g;
}

static const char *room_name(void) {   /* nom de la salle actuelle : prochaine porte de la route qui en part */
    static char g[24]; int j;
    for (j = idx; j < nroute && j < idx + LOOKAHEAD; j++) if (route[j].from == ROOM) return route[j].name;
    sprintf(g, "Room %X%02X", STAGE + 1, ROOM);
    return g;
}

static void add_split(const char *name, unsigned t) {
    if (ncur >= MAXS) return;
    cur[ncur].t = t; ascii(cur[ncur].name, name, 24); ncur++;
}

static int focused(void) {
    DWORD pid; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}


/* police 3x5 : 5 lignes de 3 bits (bit 2 = colonne gauche) */
static const char *GLYPHS = " 0123456789:.+-/>%()ABCDEFGHIJKLMNOPQRSTUVWXYZ<^_";
static const unsigned char FONT[][5] = {
    {0,0,0,0,0}, {7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,3,1,7}, {5,5,7,1,1}, {7,4,7,1,7}, {7,4,7,5,7},
    {7,1,1,2,2}, {7,5,7,5,7}, {7,5,7,1,7}, {0,2,0,2,0}, {0,0,0,0,2}, {0,2,7,2,0}, {0,0,7,0,0}, {1,1,2,4,4},
    {4,2,1,2,4}, {5,1,2,4,5}, {1,2,2,2,1}, {4,2,2,2,4},
    {2,5,7,5,5}, {6,5,6,5,6}, {3,4,4,4,3}, {6,5,5,5,6}, {7,4,6,4,7}, {7,4,6,4,4}, {3,4,5,5,3}, {5,5,7,5,5},
    {7,2,2,2,7}, {1,1,1,5,2}, {5,5,6,5,5}, {4,4,4,4,7}, {5,7,7,5,5}, {6,5,5,5,5}, {2,5,5,5,2}, {6,5,6,4,4},
    {2,5,5,6,3}, {6,5,6,5,5}, {3,4,2,1,6}, {7,2,2,2,2}, {5,5,5,5,7}, {5,5,5,5,2}, {5,5,7,7,5}, {5,5,2,5,5},
    {5,5,2,2,2}, {7,1,2,4,7},
    {1,2,4,2,1}, {0,2,5,0,0}, {0,0,5,2,0} };   /* < ^ _ : fleches gauche, haut, bas */


/* ---------- dessin : primitives du jeu (en jeu) ou GDI (editeur P) ; couleurs 0xBBGGRR des deux cotes ---------- */
static unsigned char *g_base;   /* ddraw.dll en memoire (relocalisable) */
static HDC g_dc; static float g_sx, g_sy, g_ox, g_oy;   /* editeur : 320x240 -> pixels de la fenetre */

typedef struct { unsigned color; int x, y, w, h; const char *s; } Rc;   /* s : texte du jeu (w : 1 grande police, 2 petite) ; couleur DIM : voile sombre */
#define DIM 0x80000000u
static Rc q[3000]; static int nq;
static void rect(unsigned color, int x, int y, int w, int h) {   /* mis en file ; flush() dessine dans l'ordre (dernier = dessus) */
    if (nq < 3000 && w > 0 && h > 0) { q[nq].color = color; q[nq].x = x; q[nq].y = y; q[nq].w = w; q[nq].h = h; q[nq].s = 0; nq++; }
}
static void flush(void) {
    int i;
    if (g_dc) {
        for (i = 0; i < nq; i++) {
            RECT r; HBRUSH br = CreateSolidBrush(q[i].color);
            r.left = (int)(g_ox + q[i].x * g_sx); r.top = (int)(g_oy + q[i].y * g_sy);
            r.right = (int)(g_ox + (q[i].x + q[i].w) * g_sx); r.bottom = (int)(g_oy + (q[i].y + q[i].h) * g_sy);
            FillRect(g_dc, &r, br); DeleteObject(br);
        }
    } else {   /* paquets "rectangle" ajoutes a la table d'ordre du jeu, a l'envers */
        unsigned **pp = (unsigned **)(g_base + 0x4FB11C);
        void (__cdecl *addprim)(void *, void *) = (void (__cdecl *)(void *, void *))(g_base + 0x36CA);
        for (i = nq - 1; i >= 0; i--) {
            unsigned *p = *pp;
            p[0] = 1; p[1] = 0x60000000 | q[i].color; p[2] = (unsigned)(q[i].y << 16 | (q[i].x & 0xFFFF)); p[3] = (unsigned)(q[i].h << 16 | q[i].w);
            addprim(*(void **)0xA5FBC0, p);
            *pp = p + 4;
        }
    }
    nq = 0;
}

static int text(const char *s, int x, int y, unsigned color, int sc) {   /* renvoie la largeur ; 4 px par caractere a l'echelle 1 */
    int x0 = x;
    for (; *s; s++, x += 4 * sc) {
        const char *g = strchr(GLYPHS, (*s >= 'a' && *s <= 'z') ? *s - 32 : *s);
        int r, c, w, i = g ? (int)(g - GLYPHS) : 0;
        for (r = 0; r < 5; r++)
            for (c = 0; c < 3; c += w) {
                w = 1;
                if (!(FONT[i][r] & (4 >> c))) continue;
                while (c + w < 3 && (FONT[i][r] & (4 >> (c + w)))) w++;   /* un rectangle par trait horizontal */
                rect(color, x + c * sc, y + r * sc, w * sc, sc);
            }
    }
    return x - x0 - sc;
}

/* ---------- polices du jeu, pour l'ecran SPEEDRUN (dessine dans l'ecran CONFIG du jeu) ----------
   fonctions de REbirth : x dans ecx, y dans edx, le reste sur la pile, nettoye par l'appelant */
static char spool[160][52]; static int nsp;
static int gwidth(int big, const char *s) { return ((int (__fastcall *)(const char *))(g_base + (big ? 0xA9180 : 0xB6BF0)))(s); }
static void gtext(int big, int x, int y, const char *s, int col) {   /* grande : 0 blanc, 1 gris ; petite : 0 blanc 1 vert 2 rouge 3 gris 4 bleu */
    void *f = g_base + (big ? 0xA9220 : 0xB67D0);
    if (big) __asm { push 0
        push col
        push s
        mov ecx, x
        mov edx, y
        call f
        add esp, 12 }
    else __asm { push col
        push s
        mov ecx, x
        mov edx, y
        call f
        add esp, 8 }
}
static void gput(int kind, const char *s, int x, int y, int col) {
    if (nq >= 3000 || nsp >= 160 || !*s) return;
    strncpy(spool[nsp], s, 51); spool[nsp][51] = 0;
    q[nq].s = spool[nsp++]; q[nq].w = kind; q[nq].x = x; q[nq].y = y; q[nq].color = col; q[nq].h = 1; nq++;
}
static void big(const char *s, int x, int y, int grey) { gput(1, s, x, y, grey); }
static void big_c(const char *s, int y, int grey) { gput(1, s, 160 - gwidth(1, s) / 2, y, grey); }
static void sm(const char *s, int x, int y, int col) { gput(2, s, x, y, col); }
static void sm_c(const char *s, int y, int col) { gput(2, s, 160 - gwidth(0, s) / 2, y, col); }
static void sm_r(const char *s, int x, int y, int col) { gput(2, s, x - gwidth(0, s), y, col); }
static void dim(int x, int y, int w, int h) { rect(DIM, x, y, w, h); }   /* assombrit le fond de moitie */
static void flush_nat(void) {   /* fond du jeu < voiles < rectangles et petits pixels < textes */
    unsigned **pp = (unsigned **)(g_base + 0x4FB11C), *ot = *(unsigned **)0xA5FBC0; int i;
    void (__cdecl *addprim)(void *, void *) = (void (__cdecl *)(void *, void *))(g_base + 0x36CA);
    for (i = nq - 1; i >= 0; i--) {
        unsigned *p;
        if (q[i].s) { gtext(q[i].w == 1, q[i].x, q[i].y, q[i].s, (int)q[i].color); continue; }
        p = *pp; *pp = p + 6;
        p[0] = 1; p[1] = (q[i].color & DIM ? 0x62000000 : 0x60000000 | (q[i].color & 0xFFFFFF)); p[2] = (unsigned)(q[i].y << 16 | (q[i].x & 0xFFFF)); p[3] = (unsigned)(q[i].h << 16 | q[i].w);
        addprim(ot + (q[i].color & DIM ? 5 : 4), p);
        if (q[i].color & DIM) { p[4] = 1; p[5] = 0xE1000000; addprim(ot + 5, p + 4); }   /* melange : moitie fond, moitie noir */
    }
    nq = nsp = 0;
}

/* ---------- disposition : position (coin haut-gauche, ecran 320x240) et taille de chaque element ---------- */
enum { E_VIE, E_BOSS, E_FPS, E_KEYS, E_TIMER, E_ROOM, NE };
typedef struct { int x, y, s, on; } Pos;   /* ROOM : x = bord droit (texte aligne a droite) */
static const char *ENAME[NE] = { "HEALTH", "BOSS", "FPS", "KEYS", "TIMER", "ROOM" };
static const Pos DEF[NE] = { {8, 8, 2, 1}, {100, 230, 1, 1}, {286, 8, 1, 1}, {8, 213, 1, 1}, {262, 231, 1, 1}, {316, 224, 1, 1} };
static const int SMAX[NE] = { 6, 6, 4, 4, 4, 4 };
static Pos lay[NE];

static void load_layout(void) {   /* lignes "NOM x y taille [affiche]" */
    char p[MAX_PATH], line[64]; FILE *f; int i = 0;
    memcpy(lay, DEF, sizeof lay);
    path(p, "hud_layout.txt");
    if ((f = fopen(p, "r"))) {
        while (i < NE && fgets(line, sizeof line, f)) {
            Pos q; q.on = 1;
            if (sscanf(line, "%*s %d %d %d %d", &q.x, &q.y, &q.s, &q.on) >= 3 && q.s >= 1 && q.s <= SMAX[i]) lay[i] = q;
            i++;
        }
        fclose(f);
    }
}

static void save_layout(void) {
    char p[MAX_PATH]; FILE *f; int i;
    path(p, "hud_layout.txt");
    if ((f = fopen(p, "w"))) {
        for (i = 0; i < NE; i++) fprintf(f, "%s %d %d %d %d\n", ENAME[i], lay[i].x, lay[i].y, lay[i].s, lay[i].on);
        fclose(f);
    }
}

/* ---------- elements ; chacun renvoie sa taille (pour le cadre de l'editeur) ---------- */
static void seg(Pos p, int a, int b, unsigned color) {   /* PV*16 [a,b) -> deux segments de 100 PV separes par un trou */
    int s, L = 16 * p.s, gap = (p.s + 1) / 2;
    for (s = 0; s < 2; s++) {
        int lo = max(a, s * 1600), hi = min(b, s * 1600 + 1600), x0 = p.x + s * (L + gap), x1, x2;
        if (hi <= lo) continue;
        x1 = x0 + (lo - s * 1600) * L / 1600; x2 = x0 + (hi - s * 1600) * L / 1600;
        if (x2 == x1) x2++;
        rect(color, x1, p.y, x2 - x1, p.s);
    }
}
static void draw_vie(Pos p, int shown, int ghost, unsigned color, int *w, int *h) {
    seg(p, 0, shown, color); seg(p, shown, ghost, 0xB0B0E0); seg(p, ghost, 3200, 0x202020);
    *w = 32 * p.s + (p.s + 1) / 2; *h = p.s;
}
static void draw_boss(Pos p, int shown, int ghost, unsigned color, int *w, int *h) {   /* pour mille ; 1 px d'epaisseur a la taille 1 */
    int L = 60 * (p.s + 1), f = L * shown / 1000, g = L * ghost / 1000;
    if (shown > 0 && f == 0) f = 1;
    if (g < f) g = f;
    if (f) rect(color, p.x, p.y, f, p.s);
    if (g > f) rect(0xB0B0E0, p.x + f, p.y, g - f, p.s);
    if (g < L) rect(0x202020, p.x + g, p.y, L - g, p.s);
    *w = L; *h = p.s;
}
static void draw_text(Pos p, const char *s, unsigned color, int *w, int *h) { *w = text(s, p.x, p.y, color, p.s); *h = 5 * p.s; }
static void draw_room(Pos *p, const char *s, int *w, int *h) {   /* aligne a droite sur p->x ; p->x devient le bord gauche */
    int tw = (int)strlen(s) * 4 * p->s - p->s;
    p->x -= tw; text(s, p->x, p->y, 0xA0A0A0, p->s); *w = tw; *h = 5 * p->s;
}
static void draw_timer(Pos p, const char *tot, unsigned tc, const char *delta, unsigned dc, int *w, int *h) {
    int x = text(tot, p.x, p.y, tc, p.s);
    if (delta) x += 4 * p.s + text(delta, p.x + x + 4 * p.s, p.y, dc, p.s);
    *w = x; *h = 5 * p.s;
}

static const struct { unsigned char vk; char name[4]; } VKN[] = {
    {0x25,"<"},{0x26,"^"},{0x27,">"},{0x28,"_"},{0x20,"SPC"},{0x0D,"ENT"},{0xA0,"SHF"},{0xA1,"SHF"},{0xA2,"CTL"},{0xA3,"CTL"},
    {0x09,"TAB"},{0x1B,"ESC"},{0x10,"SHF"},{0x11,"CTL"},{0x12,"ALT"},{0x08,"BSP"},{0x2E,"DEL"},{0x2D,"INS"},{0x24,"HOM"},{0x23,"END"},
    {0x21,"PGU"},{0x22,"PGD"} };
static void key_name(unsigned v, char *nm) {
    int j; nm[0] = nm[1] = nm[2] = nm[3] = 0;
    if ((v >= 'A' && v <= 'Z') || (v >= '0' && v <= '9')) nm[0] = (char)v;
    else if (v >= 0x60 && v <= 0x69) { nm[0] = 'N'; nm[1] = (char)('0' + v - 0x60); }
    else for (j = 0; j < (int)(sizeof VKN / sizeof VKN[0]); j++) if (VKN[j].vk == v) strcpy(nm, VKN[j].name);
    if (!nm[0]) {   /* toute autre touche : nom Windows, reduit aux 3 premiers caracteres que la police sait dessiner */
        char t[32], *c; int n = 0; LONG lp = (LONG)MapVirtualKeyA(v, 0) << 16;
        if ((v >= 0x21 && v <= 0x2E) || v == 0x6F) lp |= 1 << 24;   /* touches etendues */
        if (GetKeyNameTextA(lp, t, sizeof t))
            for (c = t; *c && n < 3; c++) {
                char u = (*c >= 'a' && *c <= 'z') ? *c - 32 : *c;
                if (u != ' ' && strchr(GLYPHS, u)) nm[n++] = u;
            }
        if (!nm[0]) sprintf(nm, "%02X", v);
    }
}
static int keycap(int x, int y, int w, int s, const char *nm, int down) {   /* touche aux coins arrondis, allumee si enfoncee */
    int h = 9 * s, tw = (int)strlen(nm) * 4 * s - s;
    if (w < tw + 4 * s) w = max(tw + 4 * s, h);
    rect(0x707070, x + 1, y, w - 2, 1); rect(0x707070, x + 1, y + h - 1, w - 2, 1);
    rect(0x707070, x, y + 1, 1, h - 2); rect(0x707070, x + w - 1, y + 1, 1, h - 2);
    rect(down ? 0xF0F0F0 : 0x282828, x + 1, y + 1, w - 2, h - 2);
    text(nm, x + (w - tw) / 2, y + 2 * s, down ? 0x202020 : 0xB0B0B0, s);
    return w;
}
/* touches du jeu : REbirth lit 2 touches par action (Key_Def, ddraw+0x7015BC, 14 actions x 2) ; nous en gerons 4.
   kdef = les 2 touches de REbirth (comme dans config.ini), kx = les touches 3 et 4 (keys_extra.txt).
   A chaque image, tant qu'une touche 3 ou 4 est tenue (et pas la touche 2), elle prend la place de la touche 2 dans la table de REbirth. */
static unsigned char kdef[28], kx[14][2], klast[28]; static int kready;
static int kx_read(const char *file) {   /* lignes "action touche3 touche4" ; 1 si le fichier existe */
    FILE *f = fopen(file, "r"); int a, b, c;
    if (!f) return 0;
    while (fscanf(f, "%d %d %d", &a, &b, &c) == 3)
        if (a >= 0 && a < 14 && b >= 0 && b < 256 && c >= 0 && c < 256) { kx[a][0] = (unsigned char)b; kx[a][1] = (unsigned char)c; }
    fclose(f); return 1;
}
static void kx_save(void) {
    char p[MAX_PATH]; FILE *f; int a;
    path(p, "keys_extra.txt");
    if ((f = fopen(p, "w"))) { for (a = 0; a < 14; a++) if (kx[a][0] || kx[a][1]) fprintf(f, "%d %d %d\n", a, kx[a][0], kx[a][1]); fclose(f); }
}
static void keys_init(void) {
    char p[MAX_PATH];
    memcpy(kdef, g_base + 0x7015BC, 28); memcpy(klast, kdef, 28);
    path(p, "keys_extra.txt"); kx_read(p);
    kready = 1;
}
static int key_used(int vk) {   /* touche assignee a une action du jeu (touches 1 a 4) */
    if (!kready) keys_init();
    return vk && (memchr(kdef, vk, 28) || memchr(kx, vk, 28));
}
static void keys_apply(void) {
    unsigned char *live = g_base + 0x7015BC; int a, j;
    if (!kready) keys_init();
    for (a = 0; a < 14; a++) {
        unsigned char pick;
        if (live[2 * a] != klast[2 * a] || live[2 * a + 1] != klast[2 * a + 1]) { kdef[2 * a] = live[2 * a]; kdef[2 * a + 1] = live[2 * a + 1]; }   /* change par le menu de touches de REbirth */
        pick = kdef[2 * a + 1];
        if (!(pick && keydown(pick)))
            for (j = 0; j < 2; j++) if (kx[a][j] && keydown(kx[a][j])) { pick = kx[a][j]; break; }
        live[2 * a] = klast[2 * a] = kdef[2 * a]; live[2 * a + 1] = klast[2 * a + 1] = pick;
    }
}
static int draw_keys(Pos p, int demo, int *w, int *h) {   /* touches assignees enfoncees (fleches a place fixe en T, les autres a droite) ; renvoie leur nombre */
    static const unsigned char AV[4] = {0x25, 0x28, 0x27, 0x26};
    int i, j, c = 9 * p.s, gap = max(1, p.s), y1 = p.y + c + gap, x = p.x, n = 0;
    char nm[4];
    for (i = 0; i < 4; i++) if (key_used(AV[i])) x = p.x + 3 * (c + gap);   /* place des fleches si au moins une est assignee */
    for (i = 0; i < 4; i++)
        if (key_used(AV[i]) && (demo || keydown(AV[i]))) {   /* seulement si la fleche est assignee */
            key_name(AV[i], nm);
            keycap(i < 3 ? p.x + i * (c + gap) : p.x + c + gap, i < 3 ? y1 : p.y, c, p.s, nm, !demo); n++;
        }
    unsigned char kd[56];   /* touches 1-2 puis 3-4 de chaque action */
    if (!kready) keys_init();
    memcpy(kd, kdef, 28); memcpy(kd + 28, kx, 28);
    for (i = 0; i < 56; i++) {
        unsigned v = kd[i];
        if (!v || (v >= 0x25 && v <= 0x28) || !(demo || keydown(v))) continue;
        for (j = 0; j < i && kd[j] != v; j++) ;
        if (j < i) continue;   /* deja affichee */
        key_name(v, nm);
        if (nm[0]) { x += keycap(x, y1, v == 0x20 ? 3 * c : 0, p.s, nm, !demo) + gap; n++; }
    }
    *w = x - gap - p.x; *h = 2 * c + gap;
    return n;
}

/* ---------- barres animees : coup = flash blanc + vie perdue pale qui glisse, soin = remplissage progressif ---------- */
typedef struct { int shown, ghost, hold, flash; } Anim;
static void anim_step(Anim *an, int target, int dt, int speed) {
    if (target < an->shown) { an->ghost = max(an->ghost, an->shown); an->hold = 500; an->flash = 90; an->shown = target; }
    else if (target > an->shown) an->shown = min(target, an->shown + dt * speed);
    if (an->hold > 0) an->hold -= dt; else if (an->ghost > an->shown) an->ghost = max(an->shown, an->ghost - dt * speed / 2);
    if (an->flash > 0) an->flash -= dt;
    if (an->ghost < an->shown) an->ghost = an->shown;
}
static Anim jill, boss; static int bmax; static DWORD b_last;
static unsigned hp_update(int *dtp) {   /* echelle Jill : PV*16 (200 PV = 3200) */
    DWORD now = GetTickCount(); int dt = b_last ? (int)min(now - b_last, 100) : 0, hp = HP, c, k;
    b_last = now; *dtp = dt;
    if (hp > 200) hp = 200;   /* aussi 65516 sur l'ecran titre */
    anim_step(&jill, hp * 16, dt, 4);
    if (jill.flash > 0) return 0xFFFFFF;
    if (jill.shown > 1600) return 0x50D070;   /* vert */
    if (jill.shown > 800) return 0x30B0F0;    /* orange : Jill boite */
    k = (int)(now % 800); k = k < 400 ? k : 800 - k;   /* rouge qui pulse : danger */
    c = 0x90 + k * 0x6F / 400;
    return 0x202000 + c;
}

/* ---------- editeur (touche P) : jeu en pause, apercu sur une fenetre transparente posee sur le jeu ---------- */
static int key_hit(int vk, DWORD *rep) {   /* appui, puis repetition apres 300 ms */
    static unsigned char was[256]; int d = keydown(vk); DWORD now = GetTickCount();
    if (nat_nav) d |= (nat_pad & (vk == VK_UP ? 0x1000 : vk == VK_DOWN ? 0x4000 : vk == VK_LEFT ? 0x8000 : vk == VK_RIGHT ? 0x2000 : vk == VK_RETURN ? 0x80 : vk == VK_ESCAPE ? 0x40 : 0)) != 0;   /* touches du jeu et manette */
    if (nat_st == 2 && U8(0xA465B4)) { was[vk] = 1; return 0; }   /* fondu d'entree */
    if (d && !was[vk]) { was[vk] = 1; if (rep) *rep = now + 300; return 1; }
    if (!d) { was[vk] = 0; return 0; }
    if (rep && now >= *rep) { *rep = now + 25; return 1; }
    return 0;
}

/* ---------- touches de la version (reassignables dans l'editeur, page HOTKEYS ; hotkeys.txt) ---------- */
enum { A_HD, A_HUD, A_FPS, A_KEYS, A_TIMER, A_EDIT, A_SMOOTH, A_GL, A_HELP, A_HIST, A_STRETCH, A_CTRL, A_VIDEO, A_MENU, NA, A_SKIP /* option de menu, sans touche */ };   /* mode immersif (shadow.c) mis de cote pour l'instant : plus de touche */
static const char *AID[NA] = { "HD", "HUD", "FPS", "KEYS", "TIMER", "EDIT", "SMOOTH", "GL", "HELP", "HISTORY", "STRETCH", "CONTROLS", "VIDEO", "MENU" };
static const char *ADESC[NA] = { "HD textures", "HUD: off/debug/health", "FPS counter", "Show pressed keys", "Timer (hold: reset)", "HUD editor",
    "Smooth 60 FPS", "GL Tool", "Hotkeys list", "Run history", "Stretch to 16:9", "Game controls", "Record video", "Speedrun menu" };
static const unsigned char ADEF[NA] = { 'U', 'I', 'O', 'Y', 'T', 'P', 'K', 'G', 'H', 'L', 'N', 'J', 'V', 'M' };
static unsigned char hot[NA];

static void load_keys(void) {
    char p[MAX_PATH], id[16]; FILE *f; int i, v;
    memcpy(hot, ADEF, sizeof hot);
    path(p, "hotkeys.txt");
    if ((f = fopen(p, "r"))) {
        while (fscanf(f, "%15s %d", id, &v) == 2)
            for (i = 0; i < NA; i++) if (!strcmp(id, AID[i]) && v >= 0 && v < 256)   /* 0 = aucune touche, garde tel quel */ hot[i] = (unsigned char)v;
        fclose(f);
    }
}
static void save_keys(void) {
    char p[MAX_PATH]; FILE *f; int i;
    path(p, "hotkeys.txt");
    if ((f = fopen(p, "w"))) { for (i = 0; i < NA; i++) fprintf(f, "%s %d\n", AID[i], hot[i]); fclose(f); }
}
static const char *conflict(int vk, int self);
static void reset_all(void) {   /* D dans l'editeur : toutes les touches et toute la disposition par defaut */
    int i;
    for (i = 0; i < NA; i++) hot[i] = 0;
    for (i = 0; i < NA; i++) hot[i] = conflict(ADEF[i], i) ? 0 : ADEF[i];   /* une touche deja prise par le jeu reste vide */
    for (i = 0; i < NE; i++) lay[i] = DEF[i];
    save_keys(); save_layout();
}
static const char *conflict(int vk, int self) {   /* NULL si la touche est libre */
    int i;
    if (vk == VK_ESCAPE || vk == VK_F9 || vk == VK_TAB || vk == VK_RETURN || vk == VK_LBUTTON || vk == VK_RBUTTON) return "Reserved key";
    if (key_used(vk)) return "Used by your game controls";
    for (i = 0; i < NA; i++) if (i != self && hot[i] == vk) return ADESC[i];
    return 0;
}
/* REbirth n'applique ce choix qu'au lancement : il pose un saut a l'adresse 0x432E00 de l'exe (tirage des objets)
   vers sa routine GL (ddraw 0x1007B200) ou BestRNG (0x1007B350). On refait exactement la meme chose a la demande. */
static int gl_apply(int on) {
    static const unsigned char ORIG[5] = {0x56, 0xE8, 0xFA, 0x5F, 0xFF};
    unsigned char *p = (unsigned char *)0x432E00, buf[5]; DWORD old;
    int best = (*(unsigned *)(g_base + 0x400D40) & 0x20000) != 0;
    if (p[0] != 0xE9 && memcmp(p, ORIG, 5)) return 0;   /* code inattendu : on ne touche a rien */
    if (on || best) { buf[0] = 0xE9; *(int *)(buf + 1) = (int)(g_base + (on ? 0x7B200 : 0x7B350) - (p + 5)); }
    else memcpy(buf, ORIG, 5);
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old); memcpy(p, buf, 5); VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    *(int *)(g_base + 0x701174) = on;
    return 1;
}

/* image etiree : REbirth copie l'image du jeu (rect source ddraw+0x401278) dans un rectangle 4:3 (ddraw+0x401288,
   en coordonnees bureau, recalcule par REbirth a chaque changement de fenetre ; taille bureau en ddraw+0x401210/14).
   ON plein ecran : le rectangle prend tout l'ecran. ON fenetre : la fenetre est elargie en 16:9 autour de son centre
   et le rectangle prend toute la zone client. OFF : on remet le rectangle de REbirth et la fenetre en 4:3. */
static int stretch_on;
static void stretch_win(HWND hw, int cw, int want) {   /* change la largeur de la zone client, centree */
    RECT wr; int dx = want - cw;
    GetWindowRect(hw, &wr);
    SetWindowPos(hw, 0, wr.left - dx / 2, wr.top, wr.right - wr.left + dx, wr.bottom - wr.top, SWP_NOZORDER | SWP_NOACTIVATE);
}
static void stretch_apply(void) {
    static int orig[4], mine[4], have, wide; static HWND hw;
    int *r = (int *)(g_base + 0x401288), w = *(int *)(g_base + 0x401210), h = *(int *)(g_base + 0x401214), fs;
    RECT c; POINT o = { 0, 0 };
    if (memcmp(r, mine, 16)) { memcpy(orig, r, 16); have = 1; }   /* rectangle de REbirth (nouveau, F8, fenetre deplacee) */
    if (!have || w <= 0 || h <= 0) return;
    if (!hw) hw = FindWindowA("Bio3", NULL);
    fs = orig[1] == 0 && orig[3] == h;
    if (!stretch_on || (!fs && !hw)) {
        if (wide && hw && !fs && GetClientRect(hw, &c) && c.bottom > 0) stretch_win(hw, c.right, c.bottom * 4 / 3);
        wide = 0;
        if (!memcmp(r, mine, 16)) memcpy(r, orig, 16);
        memset(mine, 0, 16);
        return;
    }
    if (fs) { mine[0] = mine[1] = 0; mine[2] = w; mine[3] = h; }
    else {
        if (!GetClientRect(hw, &c) || c.bottom <= 0) return;
        if (c.right != (c.bottom * 16 + 4) / 9) { stretch_win(hw, c.right, (c.bottom * 16 + 4) / 9); wide = 1; GetClientRect(hw, &c); }
        ClientToScreen(hw, &o);
        mine[0] = o.x; mine[1] = o.y; mine[2] = o.x + c.right; mine[3] = o.y + c.bottom;
    }
    memcpy(r, mine, 16);
}

static int skip_intro;   /* demarre sur le menu principal */
static void skip_apply(void) {   /* logos (0x4523A0) : comme si le joueur appuyait tout de suite sur Start, puis sans le film d'intro */
    static const struct { unsigned a; unsigned char d; } J[2] = { { 0x45250F, 0x0F }, { 0x45255F, 0x2C } }; int i; DWORD old;   /* deux sauts "jne" rendus toujours vrais */
    for (i = 0; i < 2; i++) {
        unsigned char *p = (unsigned char *)J[i].a;
        if ((*p != 0x75 && *p != 0xEB) || p[1] != J[i].d || !VirtualProtect(p, 1, PAGE_EXECUTE_READWRITE, &old)) continue;   /* autre version du jeu : on ne touche a rien */
        *p = skip_intro ? 0xEB : 0x75; VirtualProtect(p, 1, old, &old); FlushInstructionCache(GetCurrentProcess(), p, 1);
    }
}

/* choix du joueur gardes d'un lancement a l'autre (settings.txt) : HD, 60 FPS, GL */
static int video_on;   /* enregistrer chaque session en video */
static void save_settings(void) {
    extern int interp_enabled; char p[MAX_PATH]; FILE *f;
    path(p, "settings.txt");
    if ((f = fopen(p, "w"))) {
        fprintf(f, "HD %d\nFPS60 %d\nGL %d\nSTRETCH %d\nVIDEO %d\nSKIPINTRO %d\n", !g_base[0x96A00C], interp_enabled, *(int *)(g_base + 0x701174) != 0, stretch_on, video_on, skip_intro);
        fclose(f);
    }
}
static void load_settings(void) {   /* sans fichier : on garde l'etat du lancement (HD pret = allume) */
    extern int interp_enabled; char p[MAX_PATH], id[16]; FILE *f; int v;
    path(p, "settings.txt");
    if (!(f = fopen(p, "r"))) return;
    while (fscanf(f, "%15s %d", id, &v) == 2) {
        if (!strcmp(id, "HD")) g_base[0x96A00C] = !v;
        else if (!strcmp(id, "FPS60")) interp_enabled = v != 0;
        else if (!strcmp(id, "STRETCH")) stretch_on = v != 0;
        else if (!strcmp(id, "VIDEO")) video_on = v != 0;
        else if (!strcmp(id, "SKIPINTRO")) { skip_intro = v != 0; skip_apply(); }
        else if (!strcmp(id, "GL") && (*(int *)(g_base + 0x701174) != 0) != (v != 0)) gl_apply(v != 0);
    }
    fclose(f);
}

static int key_edge(int vk, int *was) {   /* appui (front montant), fenetre du jeu active seulement */
    int d = focused() && !nat_st && keydown(vk);
    int r = d && !*was; *was = d; return r;
}

/* menus. Trois facons de les afficher :
   - ecran SPEEDRUN (nat_st) : dessine par le jeu lui-meme, le menu tourne sur son propre fil (fiber) et rend la main a chaque image ;
   - jeu en pause (editeur du HUD, pause d'une relecture) : la derniere image du jeu + le menu, affichees a la place du jeu ;
   - sans D3D11 : l'ancienne fenetre transparente posee sur le jeu. */
typedef struct { HWND w; HDC wdc, mdc; HBITMAP bmp; int cw, ch; void *base, *bits; } Ov;
static void *fib_game, *fib_menu;
static void ov_wait(void) { if (nat_st) SwitchToFiber(fib_game); else Sleep(15); }
void img_rect(int w, int h, int *r) {   /* video.cpp : place de l'image du jeu dans la fenetre */
    HWND hw = FindWindowA("Bio3", NULL); POINT o = { 0, 0 }; int i, *g = (int *)(g_base + 0x401288);
    if (hw) ClientToScreen(hw, &o);
    for (i = 0; i < 4; i++) r[i] = g[i] - (i & 1 ? o.y : o.x);
    if (r[0] >= 0 && r[1] >= 0 && r[2] <= w && r[3] <= h && r[2] - r[0] > 63 && r[3] - r[1] > 63) return;
    i = min(w, h * 4 / 3); r[0] = (w - i) / 2; r[2] = r[0] + i; i = i * 3 / 4; r[1] = (h - i) / 2; r[3] = r[1] + i;
}
static void ov_open(Ov *o, HWND game) {
    WNDCLASSA wc = {0}; RECT cr; POINT tl = {0, 0};
    memset(o, 0, sizeof *o);
    if (nat_st) return;
    ((void (*)(void))(g_base + 0xC1770))();   /* pause du jeu (comme quand la fenetre perd le focus) : son coupe, IGT arrete */
    if (gfx_grab(&o->base, &o->cw, &o->ch)) {
        BITMAPINFO bi = {0}; HDC dc = GetDC(0); int r[4];
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = o->cw; bi.bmiHeader.biHeight = -o->ch; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        o->mdc = CreateCompatibleDC(dc); o->bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &o->bits, 0, 0); ReleaseDC(0, dc);
        if (o->bmp) {
            SelectObject(o->mdc, o->bmp); img_rect(o->cw, o->ch, r);
            g_sx = (r[2] - r[0]) / 320.0f; g_sy = (r[3] - r[1]) / 240.0f; g_ox = (float)r[0]; g_oy = (float)r[1];
            return;
        }
        DeleteDC(o->mdc); free(o->base); o->base = 0;
    }
    GetClientRect(game, &cr); ClientToScreen(game, &tl); o->cw = cr.right; o->ch = cr.bottom;
    g_sx = g_sy = min(o->cw / 320.0f, o->ch / 240.0f); g_ox = (o->cw - 320 * g_sx) / 2; g_oy = (o->ch - 240 * g_sy) / 2;
    wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(0); wc.lpszClassName = "re3hud_edit";
    RegisterClassA(&wc);
    o->w = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                        wc.lpszClassName, "", WS_POPUP, tl.x, tl.y, o->cw, o->ch, game, 0, wc.hInstance, 0);
    SetLayeredWindowAttributes(o->w, RGB(255, 0, 255), 0, LWA_COLORKEY);   /* magenta = transparent */
    ShowWindow(o->w, SW_SHOWNOACTIVATE);
    o->wdc = GetDC(o->w); o->mdc = CreateCompatibleDC(o->wdc); o->bmp = CreateCompatibleBitmap(o->wdc, o->cw, o->ch); SelectObject(o->mdc, o->bmp);
}
static int ov_pump(void) {   /* 0 si le jeu se ferme */
    MSG m;
    if (nat_st) return 1;   /* le jeu tourne et lit ses messages */
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); return 0; }
        if (m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST) continue;   /* le jeu ne recoit pas les touches du menu */
        DispatchMessageA(&m);
    }
    return 1;
}
static void ov_begin(Ov *o) {
    RECT all = {0, 0, o->cw, o->ch}; HBRUSH mg;
    nq = nsp = 0;
    if (nat_st) return;
    if (o->base) { GdiFlush(); memcpy(o->bits, o->base, o->cw * o->ch * 4); g_dc = o->mdc; return; }
    mg = CreateSolidBrush(RGB(255, 0, 255));
    FillRect(o->mdc, &all, mg); DeleteObject(mg); g_dc = o->mdc;
}
static void ov_end(Ov *o) {
    if (nat_st) return;   /* nat_draw envoie la file au jeu */
    flush(); g_dc = 0;
    if (o->base) { GdiFlush(); gfx_put(o->bits, o->cw, o->ch); return; }
    BitBlt(o->wdc, 0, 0, o->cw, o->ch, o->mdc, 0, 0, SRCCOPY);
}
static void ov_close(Ov *o) {
    if (nat_st) return;
    DeleteDC(o->mdc); DeleteObject(o->bmp); free(o->base);
    if (o->w) { ReleaseDC(o->w, o->wdc); DestroyWindow(o->w); }
    ((void (*)(void))(g_base + 0xC1710))();   /* reprise : l'IGT ne compte pas la pause */
    {   /* la reprise de REbirth ne relance le son que si un de ses drapeaux (ddraw+0x70116C) est reste a 0 depuis la pause :
           sinon le son restait coupe. On relance nous-memes le moteur audio s'il est encore marque "arrete" (bit 0 en +0x1C). */
        unsigned char *snd = *(unsigned char **)(g_base + 0x701188); void **eng;
        if (snd && (eng = *(void ***)(snd + 4)) && (*(unsigned *)(snd + 0x1C) & 1)) {
            ((long (__stdcall *)(void *))(*(void ***)eng)[0x20 / 4])(eng);
            *(unsigned *)(snd + 0x1C) &= ~1u;
        }
    }
}

/* ---------- historique des runs (runs\*.txt + trajets .trk + nom choisi .name), touche L au menu principal ---------- */
#define MAXR 300
typedef struct { char file[32], name[28]; unsigned fin; int n, done, vid; } RunE;
static int cmp_run(const void *a, const void *b) { return strcmp(((const RunE *)b)->file, ((const RunE *)a)->file); }   /* plus recente en premier */
static void side_path(char *out, const char *txt, const char *ext) {   /* runs\<run>.<ext> */
    char q[64]; sprintf(q, "runs\\%s", txt); strcpy(strrchr(q, '.'), ext); path(out, q);
}
static Smp *load_trk(const char *txt, int *n) {   /* trajet d'une run ; NULL si absent */
    char p[MAX_PATH]; FILE *f; long sz; Smp *o = 0;
    *n = 0; side_path(p, txt, ".trk");
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz >= (long)sizeof(Smp) && (o = (Smp *)malloc(sz))) *n = (int)fread(o, sizeof(Smp), sz / sizeof(Smp), f);
    fclose(f);
    return o;
}
static void run_label(const RunE *r, char *o) {   /* nom choisi, sinon date et heure */
    if (r->name[0]) strcpy(o, r->name); else sprintf(o, "%.10s %.2s:%.2s", r->file, r->file + 11, r->file + 14);
}
static int match_split(const Split *a, int i, const Split *b, int nb) {   /* meme appariement que le timer : meme nom le plus proche, sinon meme numero */
    int j, k = -1;
    for (j = max(0, i - LOOKAHEAD); j < nb && j <= i + LOOKAHEAD; j++)
        if (!strcmp(b[j].name, a[i].name) && (k < 0 || abs(j - i) < abs(k - i))) k = j;
    return k < 0 ? min(i, nb - 1) : k;
}
static int room_seg(const Smp *s, int n, unsigned t0, unsigned t1, int *i0) {   /* echantillons de la salle quittee entre deux splits */
    int i = 0, c = 0, st, rm;
    while (i < n && s[i].t <= t0 + 2) i++;
    if (i >= n) return 0;
    st = s[i].stage; rm = s[i].room; *i0 = i;
    while (i + c < n && s[i + c].t <= t1 && s[i + c].stage == st && s[i + c].room == rm) c++;
    return c;
}
typedef struct { int mnx, mxx, mnz, mxz; float sc; } View;   /* vue de dessus d'une salle dans le cadre 24..296 x 38..208 */
static void view_add(View *v, const Smp *s, int n) {
    int j; for (j = 0; j < n; j++) { v->mnx = min(v->mnx, s[j].x); v->mxx = max(v->mxx, s[j].x); v->mnz = min(v->mnz, s[j].z); v->mxz = max(v->mxz, s[j].z); }
    v->sc = min(260.0f / max(1, v->mxx - v->mnx), 160.0f / max(1, v->mxz - v->mnz));
}
static void draw_path(const View *v, const Smp *s, int n, unsigned t0, unsigned el, unsigned dim, unsigned lit, unsigned dotc) {   /* parcouru jusqu'a el : clair, reste : sombre */
    int j, dot = -1, x, y, pas = n / 500 + 1;   /* 500 points suffisent a l'ecran */
    for (j = 0; j < n; j += pas) {
        int done = s[j].t - t0 <= el;
        x = 160 + (int)((s[j].x - (v->mnx + v->mxx) / 2) * v->sc); y = 123 - (int)((s[j].z - (v->mnz + v->mxz) / 2) * v->sc);
        rect(done ? lit : dim, x, y, 1, 1);
        if (done) dot = j;
    }
    if (dot < 0) return;
    x = 160 + (int)((s[dot].x - (v->mnx + v->mxx) / 2) * v->sc); y = 123 - (int)((s[dot].z - (v->mnz + v->mxz) / 2) * v->sc);
    rect(dotc, x - 2, y - 2, 5, 5);
}
static char back_file[32]; static int back_id = -1;   /* fin d'une relecture : rouvrir l'historique sur cette run et cette ligne */
static int has_text(const char *s, const char *q) {   /* q dans s, sans tenir compte des majuscules */
    int n = (int)strlen(q); for (; *s; s++) if (!_strnicmp(s, q, n)) return 1; return !n;
}
static void del_run(const char *txt) {   /* une run de l'historique : tous ses fichiers */
    static const char *EXT[] = { ".txt", ".trk", ".rpl", ".ilog", ".rst", ".mon", ".name", ".vid" }; char p[MAX_PATH]; int i;
    if (load_vid(txt, p)) DeleteFileA(p);
    for (i = 0; i < 8; i++) { side_path(p, txt, EXT[i]); DeleteFileA(p); }
}
static int vmenu(const char *title, const char *const *lab, const char *const *hint, const char *(*val)(int), const char *const *note, int n, int *sel);
static void play_ui(const char *file, const char *title);
static void legend(const char *s) { dim(0, 220, 320, 14); text(s, 160 - (int)strlen(s) * 2, 225, 0xC0C0C0, 1); }
static void bar(int y, int h) { rect(0x402010, 8, y, 304, h); rect(0xA05020, 8, y, 2, h); }   /* ligne choisie */
static void history(HWND game) {
    static RunE r[MAXR]; static Split hs[MAXS], ps[MAXS]; static int vr[MAXS + 1];   /* vr : lignes affichees (0 = run complete, k+1 = section k) */
    char q[16] = ""; int nv = 0, reopen = 0;
    static const int SPD[5] = { 1, 2, 4, 8, 16 };
    char p[MAX_PATH], nm[80], a[24], b[24], c[24], edit[28]; WIN32_FIND_DATAA fd; HANDLE h; FILE *f;
    int confirm = 0;   /* 1 : effacer la run choisie, 2 : effacer tout l'historique (Y pour confirmer) */
    int nr = 0, i, sel = 0, top = 0, page = 0, nh = 0, np = 0, run = 1, dirty = 1, best = -1, n, cur_run = 0, ssel = 0, editing = 0, full = 0, spd = 0;
    Smp *ta = 0, *tb = 0; int na = 0, nb = 0, ia = 0, ib = 0, ca = 0, cb = 0, paused = 0; unsigned a0 = 0, a1 = 0, b0 = 0, b1 = 0, el = 0; DWORD last = 0;
    DWORD rp[2] = {0};
    char vd[MAX_PATH]; int hv = 0; Ov o;   /* video de la run ouverte */
    path(p, "runs\\*.txt");
    if ((h = FindFirstFileA(p, &fd)) != INVALID_HANDLE_VALUE) {
        do if (nr < MAXR && strlen(fd.cFileName) < sizeof r[0].file) {
            int done; sprintf(nm, "runs\\%s", fd.cFileName);
            done = read_splits(nm, hs, &n);
            if (!n) continue;
            strcpy(r[nr].file, fd.cFileName); r[nr].fin = hs[n - 1].t; r[nr].n = n; r[nr].done = done; r[nr].name[0] = 0; r[nr].vid = load_vid(fd.cFileName, vd);
            side_path(p, fd.cFileName, ".name");
            if ((f = fopen(p, "r"))) { if (fgets(nm, sizeof nm, f)) ascii(r[nr].name, nm, sizeof r[nr].name); fclose(f); }
            nr++;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    qsort(r, nr, sizeof *r, cmp_run);
    for (i = 0; i < nr; i++) if (r[i].done && (best < 0 || r[i].fin < r[best].fin)) best = i;
    ov_open(&o, game);
    key_hit(hot[A_HIST], 0);   /* la touche qui a ouvert le menu ne le referme pas */
    key_hit(VK_RETURN, 0);
    if (back_id >= 0) for (i = 0; i < nr; i++) if (!strcmp(r[i].file, back_file)) { sel = i; reopen = 1; break; }
    while (run && ov_pump()) {
        if (page == 1) {   /* recherche d'un lieu : on ne garde que les sections dont le nom contient le texte tape */
            nv = 0;
            for (i = 0; i <= nh; i++) if (has_text(i ? hs[i - 1].name : "FULL RUN", q)) vr[nv++] = i;
            if (sel >= nv) sel = max(0, nv - 1);
        }
        if (focused() && editing) {   /* nom de la run : lettres, chiffres, espace, tiret */
            int vk, len = (int)strlen(edit);
            for (vk = 'A'; vk <= 'Z'; vk++) if (key_hit(vk, 0) && len < 24) { edit[len++] = (char)vk; edit[len] = 0; dirty = 1; }
            for (vk = '0'; vk <= '9'; vk++) if (key_hit(vk, 0) && len < 24) { edit[len++] = (char)vk; edit[len] = 0; dirty = 1; }
            for (vk = 0x60; vk <= 0x69; vk++) if (key_hit(vk, 0) && len < 24) { edit[len++] = (char)('0' + vk - 0x60); edit[len] = 0; dirty = 1; }
            if ((key_hit(VK_SPACE, 0) || key_hit(VK_OEM_MINUS, 0) || key_hit(VK_SUBTRACT, 0)) && len < 24) { edit[len++] = keydown(VK_SPACE) ? ' ' : '-'; edit[len] = 0; dirty = 1; }
            if (key_hit(VK_BACK, &rp[0]) && len) { edit[--len] = 0; dirty = 1; }
            if (key_hit(VK_ESCAPE, 0)) { editing = 0; dirty = 1; }
            if (key_hit(VK_RETURN, 0)) {   /* nom vide = retour a la date */
                side_path(p, r[sel].file, ".name");
                if (edit[0] && (f = fopen(p, "w"))) { fputs(edit, f); fclose(f); } else if (!edit[0]) DeleteFileA(p);
                strcpy(r[sel].name, edit); editing = 0; dirty = 1;
            }
        } else if (focused() && confirm) {
            if (key_hit('Y', 0)) {
                if (confirm == 1) { del_run(r[sel].file); memmove(r + sel, r + sel + 1, (nr - sel - 1) * sizeof *r); nr--; if (sel >= nr) sel = max(0, nr - 1); }
                else { for (i = 0; i < nr; i++) del_run(r[i].file); nr = sel = top = 0; }
                best = -1; for (i = 0; i < nr; i++) if (r[i].done && (best < 0 || r[i].fin < r[best].fin)) best = i;
                confirm = 0; dirty = 1;
            } else if (key_hit('N', 0) || key_hit(VK_ESCAPE, 0)) { confirm = 0; dirty = 1; }
        } else if (focused()) {
            int rows = page == 1 ? nv : nr, go = 0;
            if (page == 1) {   /* lettres, chiffres, espace : recherche ; Echap vide d'abord la recherche */
                int vk, len = (int)strlen(q);
                for (vk = '0'; vk <= 'Z'; vk++) if ((vk <= '9' || vk >= 'A') && key_hit(vk, 0) && len < 15) { q[len++] = (char)vk; q[len] = 0; sel = top = 0; dirty = 1; }
                if (key_hit(VK_SPACE, 0) && len && len < 15) { q[len++] = ' '; q[len] = 0; dirty = 1; }
                if (len && key_hit(VK_ESCAPE, 0)) { q[0] = 0; dirty = 1; }
            } else if (key_hit(hot[A_HIST], 0)) run = 0;
            if (key_hit(VK_ESCAPE, 0)) run = 0;
            if (page < 2) {
                if (key_hit(VK_UP, &rp[0]) && sel > 0) { sel--; dirty = 1; }
                if (key_hit(VK_DOWN, &rp[1]) && sel < rows - 1) { sel++; dirty = 1; }
                if (key_hit(VK_PRIOR, 0)) { sel = max(0, sel - 10); dirty = 1; }
                if (key_hit(VK_NEXT, 0)) { sel = max(0, min(rows - 1, sel + 10)); dirty = 1; }
            }
            if (page == 0 && nr && key_hit(VK_DELETE, 0)) { confirm = 1; dirty = 1; }
            else if (page == 0 && nr && key_hit('C', 0)) { confirm = 2; dirty = 1; }
            else if (page == 0 && nr && key_hit('N', 0)) { strcpy(edit, r[sel].name); editing = 1; dirty = 1; }
            else if (page == 0 && nr && (reopen | key_hit(VK_RETURN, 0) | key_hit(VK_RIGHT, 0))) {
                sprintf(nm, "runs\\%s", r[sel].file); read_splits(nm, hs, &nh);
                free(ta); ta = load_trk(r[sel].file, &na);
                free(tb); tb = 0; nb = 0; np = 0;
                if (best >= 0 && best != sel) { sprintf(nm, "runs\\%s", r[best].file); read_splits(nm, ps, &np); tb = load_trk(r[best].file, &nb); }
                hv = load_vid(r[sel].file, vd); cur_run = sel; page = 1; sel = reopen ? min(back_id, nh) : 0; top = 0; dirty = 1; reopen = 0; back_id = -1; q[0] = 0;
            } else if (page == 1 && nv && (go = key_hit(VK_RETURN, 0) | key_hit(VK_RIGHT, 0)) && hv && vr[sel] == 0) {   /* run complete avec video : au joueur de choisir */
                static const char *L[] = { "WATCH VIDEO", "REBUILD IN GAME", "SHOW VIDEO FILE", "BACK" };
                static const char *H[] = { "The recorded picture and sound", "The game plays your run again", "Opens its folder, video selected", "" };
                int m = 0, c = vmenu("FULL RUN", L, H, 0, 0, 4, &m);
                key_hit(VK_RETURN, 0); key_hit(VK_ESCAPE, 0);
                if (c == 0) { run_label(&r[cur_run], nm); play_ui(vd, nm); }
                else if (c == 2) { char arg[MAX_PATH + 16]; sprintf(arg, "/select,\"%s\"", vd); ShellExecuteA(0, "open", "explorer.exe", arg, 0, SW_SHOWNORMAL); }
                else if (c == 1 && replay_load(r[cur_run].file, -1)) { strcpy(back_file, r[cur_run].file); back_id = 0; nat_after = 1; run = 0; }
            } else if (page == 1 && nv && go && replay_load(r[cur_run].file, vr[sel] < 2 ? -1 : vr[sel] - 2)) {
                int id = vr[sel];   /* section k : depuis la porte qui y entre ; run complete et 1re section : depuis le depart */
                if (id) rp_tend = hs[id - 1].t;   /* une section : s'arrete a sa porte de sortie */
                strcpy(back_file, r[cur_run].file); back_id = id;
                nat_after = 1; run = 0;
            } else if (page == 1 && nv && go && ta) {   /* run sans relecture moteur (avant 1.0.4) : trajet vu de dessus */
                int id = vr[sel];
                full = id == 0; ca = cb = 0;
                if (full) { a0 = 0; a1 = hs[nh - 1].t; ia = 0; ca = na; }   /* toute la run, salle par salle */
                else {
                    int k = id - 1;
                    a0 = k ? hs[k - 1].t : 0; a1 = hs[k].t; ca = room_seg(ta, na, a0, a1, &ia);
                    if (tb && np) { int m = match_split(hs, k, ps, np); b0 = m ? ps[m - 1].t : 0; b1 = ps[m].t; cb = room_seg(tb, nb, b0, b1, &ib); }
                }
                if (ca) { ssel = id; page = 2; el = 0; paused = 0; last = GetTickCount(); dirty = 1; }
            } else if (page == 1 && key_hit(VK_BACK, &rp[0])) { if (q[0]) q[strlen(q) - 1] = 0; else { page = 0; sel = cur_run; top = 0; } dirty = 1; }
            else if (page == 1 && key_hit(VK_LEFT, 0)) { page = 0; sel = cur_run; top = 0; dirty = 1; }
            else if (page == 2) {
                if (key_hit(VK_BACK, 0) | key_hit(VK_LEFT, 0)) { page = 1; sel = 0; dirty = 1; }
                if (key_hit(VK_SPACE, 0)) paused = !paused;
                if (key_hit('R', 0)) el = 0;
                if (key_hit(VK_UP, 0) && spd < 4) spd++;
                if (key_hit(VK_DOWN, 0) && spd > 0) spd--;
            }
        }
        if (page == 2) {   /* lecture en temps de jeu (1/60 s), vitesse x1..x16 */
            DWORD now = GetTickCount();
            if (!paused) el += (now - last) * 60 * SPD[spd] / 1000;
            last = now; dirty = 1;
            if (el > max(a1 - a0, cb ? b1 - b0 : 0) + 90) el = full ? a1 - a0 : 0;   /* salle : en boucle ; run complete : s'arrete a la fin */
        }
        if (page == 1) { nv = 0; for (i = 0; i <= nh; i++) if (has_text(i ? hs[i - 1].name : "FULL RUN", q)) vr[nv++] = i; }   /* apres une touche : liste a jour */
        if (dirty || nat_st) {
            int rows = page == 1 ? nv : nr, vis = 10;
            if (sel < top) top = sel;
            if (sel >= top + vis) top = sel - vis + 1;
            ov_begin(&o);
            dim(0, 0, 320, 240); dim(4, 32, 312, 184);
            if (page == 0) {
                big_c("RUN HISTORY", 8, 0);
                if (!nr) sm_c("No run yet: play first!", 100, 0);
                else { sprintf(nm, "%d/%d", sel + 1, nr); text(nm, 312 - (int)strlen(nm) * 4, 24, 0x909090, 1); }
            } else {
                n = cur_run; run_label(&r[n], nm); sm(nm, 10, 8, 0);
                fmt(a, r[n].fin); strcat(a, n == best ? "  PB" : r[n].done ? "" : "  DNF"); sm_r(a, 310, 8, n == best ? 1 : 0);
            }
            if (page == 1) { text("SECTION", 14, 26, 0x909090, 1); text("TIME", 200, 26, 0x909090, 1); text("SEGMENT", 240, 26, 0x909090, 1); text("VS PB", 280, 26, 0x909090, 1); }
            if (page == 2) {
                View v = { 1 << 30, -(1 << 30), 1 << 30, -(1 << 30), 1 };
                rect(0x000000, 24, 38, 272, 170);
                if (full) {   /* salle ou se trouve Jill a ce moment, et la section en cours */
                    int cpos = 0, s0, s1, k;
                    while (cpos + 1 < na && ta[cpos + 1].t <= el) cpos++;
                    for (s0 = cpos; s0 > 0 && ta[s0 - 1].stage == ta[cpos].stage && ta[s0 - 1].room == ta[cpos].room; s0--) ;
                    for (s1 = cpos; s1 + 1 < na && ta[s1 + 1].stage == ta[cpos].stage && ta[s1 + 1].room == ta[cpos].room; s1++) ;
                    view_add(&v, ta + s0, s1 - s0 + 1);
                    draw_path(&v, ta + s0, s1 - s0 + 1, 0, el, 0x206060, 0x00FFFF, 0x00FFFF);
                    for (k = 0; k < nh - 1 && hs[k].t < el; k++) ;
                    sprintf(nm, "FULL RUN  -  %s", hs[k].name); text(nm, 24, 26, 0xFFFFFF, 1);
                } else {   /* une section : run (cyan) contre PB (gris) */
                    view_add(&v, ta + ia, ca); if (cb) view_add(&v, tb + ib, cb);
                    if (cb) draw_path(&v, tb + ib, cb, b0, el, 0x505050, 0xA0A0A0, 0xFFFFFF);
                    draw_path(&v, ta + ia, ca, a0, el, 0x206060, 0x00FFFF, 0x00FFFF);
                    sprintf(nm, "%s  -  SECTION REPLAY", hs[ssel - 1].name); text(nm, 24, 26, 0xFFFFFF, 1);
                }
                fmt(a, min(el, a1 - a0)); sprintf(nm, "RUN %s", a); text(nm, 24, 212, 0x00FFFF, 1);
                if (cb) { fmt(b, min(el, b1 - b0)); sprintf(nm, "PB %s", b); text(nm, 110, 212, 0xC0C0C0, 1); }
                else if (!full) text(tb ? "PB: NOT IN THIS ROOM" : "NO PB PATH", 110, 212, 0x808080, 1);
                sprintf(nm, paused ? "PAUSED" : "X%d", SPD[spd]); text(nm, 270, 212, paused ? 0x909090 : 0xA0A0A0, 1);
            }
            for (i = top; page < 2 && i < rows && i < top + vis; i++) {
                int y = 35 + 18 * (i - top), on = i == sel; unsigned col = on ? 0xFFFFFF : 0xB0B0B0;
                if (on) bar(y, 17);
                if (!page) {
                    if (editing && on) { sprintf(nm, "%s%s", edit, (GetTickCount() / 400) & 1 ? "_" : ""); sm(nm, 14, y + 1, 1); }
                    else { run_label(&r[i], nm); sm(nm, 14, y + 1, on ? 0 : 3); }
                    fmt(a, r[i].fin); sm_r(a, 232, y + 1, on ? 0 : 3);
                    if (i == best) sm("PB", 238, y + 1, 1); else if (!r[i].done) text("DNF", 240, y + 6, 0x6060C0, 1);
                    if (r[i].vid) text("VIDEO", 288, y + 6, 0xFFA060, 1);
                } else if (vr[i] == 0) {
                    sm("Full run", 14, y + 1, on ? 0 : 3); if (hv) text("VIDEO", 100, y + 6, 0xFFA060, 1); fmt(a, hs[nh - 1].t); text(a, 200, y + 6, col, 1);
                } else {
                    int k = vr[i] - 1;
                    strcpy(nm, hs[k].name); while (nm[0] && gwidth(0, nm) > 180) nm[strlen(nm) - 1] = 0;
                    sm(nm, 14, y + 1, on ? 0 : 3);
                    fmt(a, hs[k].t); text(a, 200, y + 6, col, 1);
                    fmt(b, hs[k].t - (k ? hs[k - 1].t : 0)); text(b, 240, y + 6, col, 1);
                    if (npb) {
                        int m = match_split(hs, k, pb, npb), d = (int)hs[k].t - (int)pb[m].t; unsigned ad = (unsigned)abs(d);
                        sprintf(c, "%c%u.%02u", d < 0 ? '-' : d ? '+' : ' ', ad / 60, ad % 60 * 100 / 60);
                        text(c, 280, y + 6, d < 0 ? 0x40E040 : d ? 0x6060FF : 0xC0C0C0, 1);
                    }
                }
            }
            if (confirm) { dim(30, 96, 260, 48); rect(0x000000, 30, 96, 260, 48); }
            if (confirm == 1) sm_c(r[sel].vid ? "Delete run and video?" : "Delete this run?", 104, 0);
            else if (confirm == 2) { sprintf(nm, "Delete %d runs + videos?", nr); sm_c(nm, 104, 2); }
            if (confirm) sm_c("Y = yes    N = no", 122, 0);
            if (editing) sprintf(nm, "TYPE A NAME   ENTER SAVE   ESC CANCEL   (EMPTY = DATE)");
            else if (page == 2) sprintf(nm, "SPACE PAUSE   R RESTART   UP/DOWN SPEED   LEFT BACK   ESC EXIT");
            else if (page == 1) sprintf(nm, "ENTER WATCH   TYPE TO SEARCH: %s_   LEFT BACK   ESC EXIT", q);
            else sprintf(nm, "ENTER OPEN   N NAME   DEL DELETE   C CLEAR ALL   ESC EXIT");
            legend(nm);
            ov_end(&o);
            if (!editing && page < 2) dirty = 0;
        }
        ov_wait();
    }
    free(ta); free(tb);
    ov_close(&o);
}

static void menu(HWND game) {
    static const char *HELP1 = "HUD EDITOR - GAME PAUSED";
    char help2[96], ek[4], msg[48] = ""; int page = nat_page == 5, hsel = 0, waiting = 0; DWORD msg_until = 0;
    int sel = 0, dirty = 1, run = 1, i, ww, hh; DWORD rep[4] = {0}, rs = 0; Ov o;
    ov_open(&o, game);
    key_hit(hot[A_EDIT], 0);   /* la touche qui a ouvert le menu ne le referme pas */
    while (run) {
        if (!ov_pump()) break;
        if (focused() && waiting) {   /* page HOTKEYS : attend la nouvelle touche (Echap = annuler) */
            int vk;
            for (vk = 8; vk < 255; vk++) {
                if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || !key_hit(vk, 0)) continue;   /* on garde les versions gauche/droite */
                if (vk == VK_ESCAPE) { waiting = 0; dirty = 1; break; }
                if (conflict(vk, hsel)) { sprintf(msg, "%.40s", conflict(vk, hsel)); msg_until = GetTickCount() + 2000; dirty = 1; break; }
                hot[hsel] = (unsigned char)vk; save_keys(); waiting = 0; dirty = 1; break;
            }
        } else if (focused() && page == 1) {
            if (key_hit(hot[A_EDIT], 0) || key_hit(VK_ESCAPE, 0)) run = 0;
            if (key_hit('B', 0)) { page = 0; dirty = 1; }
            if (key_hit(VK_UP, &rep[2])) { hsel = (hsel + NA - 1) % NA; dirty = 1; }
            if (key_hit(VK_DOWN, &rep[3])) { hsel = (hsel + 1) % NA; dirty = 1; }
            if (key_hit(VK_RETURN, 0)) { waiting = 1; msg[0] = 0; dirty = 1; }
            if (key_hit('D', 0)) { reset_all(); dirty = 1; }
            if (key_hit('R', &rs)) { hot[hsel] = ADEF[hsel]; if (conflict(hot[hsel], hsel)) hot[hsel] = 0; save_keys(); dirty = 1; }
        } else if (focused()) {
            Pos *p = &lay[sel];
            if (key_hit(hot[A_EDIT], 0) || key_hit(VK_ESCAPE, 0)) run = 0;
            if (key_hit('B', 0)) { page = 1; dirty = 1; }
            if (key_hit(VK_TAB, 0)) { sel = (sel + 1) % NE; dirty = 1; }
            if (key_hit(VK_LEFT, &rep[0])) { p->x--; dirty = 1; }
            if (key_hit(VK_RIGHT, &rep[1])) { p->x++; dirty = 1; }
            if (key_hit(VK_UP, &rep[2])) { p->y--; dirty = 1; }
            if (key_hit(VK_DOWN, &rep[3])) { p->y++; dirty = 1; }
            if ((key_hit(VK_ADD, 0) | key_hit(VK_OEM_PLUS, 0) | key_hit(VK_PRIOR, 0)) && p->s < SMAX[sel]) { p->s++; dirty = 1; }
            if ((key_hit(VK_SUBTRACT, 0) | key_hit(VK_OEM_MINUS, 0) | key_hit('6', 0) | key_hit(VK_NEXT, 0)) && p->s > 1) { p->s--; dirty = 1; }
            if (key_hit('D', 0)) { reset_all(); dirty = 1; }
            if (key_hit('R', &rs)) { *p = DEF[sel]; dirty = 1; }
            if (key_hit('V', 0)) { p->on = !p->on; dirty = 1; }
            p->x = max(-8, min(p->x, 319)); p->y = max(-8, min(p->y, 239));
        }
        if (dirty || nat_st) {
            int hw;
            ov_begin(&o);
            key_name(hot[A_EDIT], ek);
            if (page == 0) strcpy(help2, "TAB SELECT   ARROWS MOVE   + - SIZE   V SHOW/HIDE   R RESET");
            else strcpy(help2, "UP/DOWN SELECT   ENTER CHANGE   R DEFAULT");
            hw = (int)strlen(help2) * 4;
            if (nat_st && page) {
                dim(0, 0, 320, 240); big_c("HOTKEYS", 6, 0);
                for (i = 0; i < NA; i++) {
                    char nm[4]; int y = 27 + 13 * i, on = i == hsel;
                    if (on) bar(y + 1, 13);
                    sm(ADESC[i], 24, y, on ? 0 : 3);
                    if (on && waiting) text((GetTickCount() / 400) & 1 ? "PRESS A KEY" : "", 250, y + 5, 0x00FFFF, 1);
                    else if (hot[i]) { key_name(hot[i], nm); keycap(268, y + 3, 0, 1, nm, on); }
                    else text("NONE", 268, y + 5, 0x909090, 1);
                }
                if (msg[0] && GetTickCount() < msg_until) { rect(0x000000, 40, 100, 240, 20); sm_c(msg, 103, 2); }
                text("F9 BACK TO THE MAIN MENU (TWICE)", 160 - 64, 212, 0x909090, 1);
                legend("ENTER CHANGE   R DEFAULT   D ALL DEFAULT   B HUD EDITOR   ESC EXIT");
            } else {
            char h3[64]; sprintf(h3, page ? "D ALL DEFAULT   B LAYOUT   %s DONE" : "D ALL DEFAULT   B HOTKEYS   %s DONE", ek);
            rect(0x101010, 160 - hw / 2 - 4, (page ? 2 : 104), hw + 8, 32);   /* au milieu : ne cache aucun element a sa place habituelle */
            text(HELP1, 160 - 47, page ? 6 : 108, 0xFFFFFF, 1);
            text(help2, 160 - hw / 2, page ? 16 : 118, 0xC0C0C0, 1);
            text(h3, 160 - (int)strlen(h3) * 2, page ? 25 : 127, 0xC0C0C0, 1);
            }
            if (page == 1 && !nat_st) {   /* liste des actions et de leur touche */
                rect(0x101010, 60, 40, 200, 16 + 12 * NA);
                for (i = 0; i < NA; i++) {
                    char nm[4]; int y = 48 + 12 * i, on = i == hsel;
                    text(ADESC[i], 68, y + 2, on ? 0x00FFFF : 0xC0C0C0, 1);
                    if (on && waiting) text((GetTickCount() / 400) & 1 ? "PRESS A KEY" : "", 210, y + 2, 0x00FFFF, 1);
                    else if (hot[i]) { key_name(hot[i], nm); keycap(228, y, 0, 1, nm, on); }
                    else text("NONE", 228, y + 2, 0x909090, 1);
                }
                if (msg[0] && GetTickCount() < msg_until) text(msg, 160 - (int)strlen(msg) * 2, 48 + 12 * NA + 6, 0x909090, 1);
            }
            for (i = 0; i < NE && page == 0; i++) {
                Pos p = lay[i];
                if (!p.on && i != sel) continue;   /* masque : visible seulement quand on le selectionne */
                switch (i) {
                case E_VIE: draw_vie(p, 150 * 16, 170 * 16, 0x50D070, &ww, &hh); break;
                case E_BOSS: draw_boss(p, 600, 750, 0x3030E0, &ww, &hh); break;
                case E_FPS: draw_text(p, "FPS 60", 0xFFFFFF, &ww, &hh); break;
                case E_KEYS: if (!draw_keys(p, 0, &ww, &hh)) draw_keys(p, 1, &ww, &hh); break;   /* apercu : touches enfoncees, sinon un exemple */
                case E_TIMER: draw_timer(p, "12:34.56", 0xFFFFFF, "-1.23", 0x40E040, &ww, &hh); break;
                default: draw_room(&p, "Warehouse Street", &ww, &hh); break;
                }
                if (i == sel) {   /* cadre jaune + nom */
                    unsigned y = 0x00FFFF;
                    rect(y, p.x - 2, p.y - 2, ww + 4, 1); rect(y, p.x - 2, p.y + hh + 1, ww + 4, 1);
                    rect(y, p.x - 2, p.y - 2, 1, hh + 4); rect(y, p.x + ww + 1, p.y - 2, 1, hh + 4);
                    text(p.on ? ENAME[i] : "HIDDEN", p.x, p.y + hh + 4 > 232 ? p.y - 9 : p.y + hh + 4, p.on ? y : 0x909090, 1);
                }
            }
            ov_end(&o);
            dirty = (page == 0 && sel == E_KEYS) || waiting || (msg[0] && GetTickCount() < msg_until + 50);   /* apercu en direct, clignotement */
        }
        ov_wait();
    }
    save_layout();
    ov_close(&o);
}

/* ---------- menu des touches du jeu (4 touches par action : 1 et 2 dans Key_Def de config.ini, 3 et 4 dans keys_extra.txt) ----------
   l'ordre des lignes et les noms sont ceux du menu de touches de REbirth (table ddraw 0x10402068) ; cases 5 et 11 inutilisees */
static const unsigned char CSLOT[12] = { 0, 1, 2, 3, 4, 6, 7, 8, 13, 9, 10, 12 };
static const char *CNAME[12] = { "Forward", "Backward", "Turn Left", "Turn Right", "Change Target", "Aim (Enemies)", "Aim (All)",
    "Map", "Status", "Run/Cancel", "Fire/Confirm", "Option Screen" };
static int cfg_path(char *p) {   /* config.ini du jeu, a cote de l'exe */
    GetModuleFileNameA(0, p, MAX_PATH); strcpy(strrchr(p, '\\') + 1, "config.ini"); return 1;
}
static int keydef_read(const char *file, unsigned char *k) {   /* 1 si une ligne Key_Def de 28 octets a ete lue */
    char line[256]; FILE *f = fopen(file, "r"); int ok = 0;
    if (!f) return 0;
    while (!ok && fgets(line, sizeof line, f)) {
        char *c = line; int i, v, n;
        while (*c == ' ' || *c == '\t') c++;
        if (_strnicmp(c, "Key_Def", 7) || !(c = strchr(c, '='))) continue;
        c++;
        for (i = 0; i < 28 && sscanf(c, " %x%n", &v, &n) == 1 && v >= 0 && v < 256; i++) { k[i] = (unsigned char)v; c += n; }
        ok = i == 28;
    }
    fclose(f); return ok;
}
static int keydef_save(void) {   /* reecrit la ligne Key_Def de config.ini avec les touches en memoire */
    char p[MAX_PATH], *buf, *ln, *end, nl[128]; FILE *f; long sz; int i, n = 0; const unsigned char *k = kdef;
    cfg_path(p);
    if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 1 << 20 || !(buf = (char *)malloc(sz + 1))) { fclose(f); return 0; }
    sz = (long)fread(buf, 1, sz, f); buf[sz] = 0; fclose(f);
    for (ln = buf; ln && *ln; ln = strchr(ln, '\n') ? strchr(ln, '\n') + 1 : 0) {
        char *c = ln; while (*c == ' ' || *c == '\t') c++;
        if (!_strnicmp(c, "Key_Def", 7) && (c[7] == ' ' || c[7] == '=' || c[7] == '\t')) break;
    }
    if (!ln || !*ln) { free(buf); return 0; }   /* pas de ligne Key_Def : on n'ajoute rien dans le fichier de REbirth */
    end = ln; while (*end && *end != '\r' && *end != '\n') end++;
    n = sprintf(nl, "Key_Def =");
    for (i = 0; i < 28; i++) n += sprintf(nl + n, " %02X", k[i]);
    {   /* ecrit a cote puis remplace : un plantage en cours d'ecriture ne laisse pas un config.ini a moitie vide */
        char tmp[MAX_PATH + 8]; int ok = 0;
        sprintf(tmp, "%s.new", p);
        if ((f = fopen(tmp, "wb"))) {
            ok = fwrite(buf, 1, ln - buf, f) == (size_t)(ln - buf) && fwrite(nl, 1, n, f) == (size_t)n && fwrite(end, 1, strlen(end), f) == strlen(end);
            ok = !fclose(f) && ok && MoveFileExA(tmp, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            if (!ok) DeleteFileA(tmp);
        }
        free(buf); return ok;
    }
}
static int pick_folder(HWND owner, char *out) {   /* fenetre Windows de choix d'un dossier */
    BROWSEINFOA bi; LPITEMIDLIST id; int ok;
    memset(&bi, 0, sizeof bi); bi.hwndOwner = owner; bi.lpszTitle = "Choose a Resident Evil 3 folder (with its config.ini) to import its keys";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    CoInitialize(0);
    if (!(id = SHBrowseForFolderA(&bi))) return 0;
    ok = SHGetPathFromIDListA(id, out); CoTaskMemFree(id);
    return ok;
}
static unsigned char *kslot(int row, int col) {   /* touche 1..4 d'une ligne du menu */
    return col < 2 ? &kdef[CSLOT[row] * 2 + col] : &kx[CSLOT[row]][col - 2];
}
static void controls(HWND game) {
    char nm[96], msg[64] = ""; DWORD msg_until = 0, rep[2] = {0};
    int row = 0, col = 0, waiting = 0, dirty = 1, run = 1, i; Ov o;
    ov_open(&o, game);
    key_hit(hot[A_CTRL], 0);
    while (run) {
        if (!ov_pump()) break;
        if (focused() && waiting) {
            int vk;
            for (vk = 8; vk < 255; vk++) {
                if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LBUTTON || vk == VK_RBUTTON || !key_hit(vk, 0)) continue;
                if (vk == VK_ESCAPE) { waiting = 0; dirty = 1; break; }
                for (i = 0; i < NA && hot[i] != vk; i++) ;
                if (vk == VK_F9 || i < NA) { sprintf(msg, "%.60s", vk == VK_F9 ? "F9 is reserved (reset)" : ADESC[i]); msg_until = GetTickCount() + 2500; dirty = 1; break; }
                *kslot(row, col) = (unsigned char)vk; keydef_save(); kx_save(); waiting = 0; dirty = 1; break;
            }
        } else if (focused()) {
            if (key_hit(hot[A_CTRL], 0) || key_hit(VK_ESCAPE, 0)) run = 0;
            if (key_hit(VK_UP, &rep[0])) { row = (row + 11) % 12; dirty = 1; }
            if (key_hit(VK_DOWN, &rep[1])) { row = (row + 1) % 12; dirty = 1; }
            if (key_hit(VK_LEFT, 0)) { col = (col + 3) % 4; dirty = 1; }
            if (key_hit(VK_RIGHT, 0)) { col = (col + 1) % 4; dirty = 1; }
            if (key_hit(VK_RETURN, 0)) { waiting = 1; msg[0] = 0; dirty = 1; }
            if (key_hit(VK_DELETE, 0) || key_hit(VK_BACK, 0)) { *kslot(row, col) = 0; keydef_save(); kx_save(); dirty = 1; }
            if (key_hit('I', 0)) {   /* IMPORT MY KEYS : la ligne Key_Def du config.ini d'un autre dossier RE3 */
                char d[MAX_PATH], f[MAX_PATH + 40]; unsigned char nk[28];
                if (pick_folder(game, d)) {
                    sprintf(f, "%s\\config.ini", d);
                    if (keydef_read(f, nk)) {   /* touches 1-2 de son config.ini, 3-4 si ce dossier a aussi RE3 Speedrun */
                        memcpy(kdef, nk, 28); memset(kx, 0, sizeof kx);
                        sprintf(f, "%s\\_hd_outils\\timer\\keys_extra.txt", d); kx_read(f);
                        keydef_save(); kx_save(); strcpy(msg, "Keys imported");
                    }
                    else strcpy(msg, "No keys found in this folder");
                    msg_until = GetTickCount() + 3000;
                }
                SetForegroundWindow(game); dirty = 1;
            }
        }
        if (dirty || nat_st) {
            ov_begin(&o);
            dim(0, 0, 320, 240); big_c("GAME CONTROLS", 6, 0);
            for (i = 0; i < 4; i++) { sprintf(nm, "KEY %d", i + 1); text(nm, 154 + 40 * i + 2, 26, 0x909090, 1); }
            for (i = 0; i < 12; i++) {
                int y = 33 + 15 * i, c;
                if (i == row) bar(y, 15);
                sm(CNAME[i], 18, y, i == row ? 0 : 3);
                for (c = 0; c < 4; c++) {
                    unsigned v = *kslot(i, c); int x = 154 + 40 * c, on = i == row && c == col;
                    if (on && waiting) { text((GetTickCount() / 400) & 1 ? "PRESS" : "", x + 2, y + 5, 0x00FFFF, 1); continue; }
                    if (v) { key_name(v, nm); keycap(x, y + 3, 24, 1, nm, on); }
                    else { rect(on ? 0x606060 : 0x282828, x, y + 3, 24, 9); text("-", x + 10, y + 5, 0x707070, 1); }
                }
            }
            if (msg[0] && GetTickCount() < msg_until) { rect(0x000000, 20, 100, 280, 20); sm_c(msg, 103, 0); }
            legend("ARROWS SELECT   ENTER CHANGE   DEL CLEAR   I IMPORT MY KEYS   ESC EXIT");
            ov_end(&o);
            dirty = waiting || (msg[0] && GetTickCount() < msg_until + 50);
        }
        ov_wait();
    }
    ov_close(&o);
}

/* ---------- options : la meme action par la touche directe ou par le menu ---------- */
static DWORD toast; static const char *tmsg; static unsigned tcol;
static void say(const char *m, int good) { tmsg = m; tcol = good ? 0x78B888 : 0x909090; toast = GetTickCount() + 1500; }
static int opt_get(int a) {
    extern int hdbg_ready(void), interp_enabled, interp_on;
    switch (a) {
    case A_HD: return hdbg_ready() && !g_base[0x96A00C];
    case A_SMOOTH: return interp_on && interp_enabled;
    case A_GL: return *(int *)(g_base + 0x701174) != 0;
    case A_HUD: return lay[E_VIE].on;
    case A_TIMER: return lay[E_TIMER].on;
    case A_FPS: return g_base[0x96A038];
    case A_KEYS: return g_base[0x96A039];
    case A_STRETCH: return stretch_on;
    case A_SKIP: return skip_intro;
    default: return video_on;
    }
}
static void opt_toggle(int a) {
    extern int hdbg_ready(void), interp_enabled;
    switch (a) {
    case A_HD:
        if (!hdbg_ready()) { say("HD TEXTURES NOT INSTALLED", 0); return; }   /* rien a basculer : REbirth n'a pas prepare l'HD au lancement */
        g_base[0x96A00C] ^= 1; if (HP) { hdbg_reload(); if (U8(0xA67CD5) == 2 && !U8(0xA67CD6)) {   /* 2 = la salle s'affiche normalement (ni porte ni chargement) */
            unsigned char *f = g_base + 0xACCE0;   /* changement de camera de REbirth, rejoue vers la camera en cours : decor + objets de premier plan */
            unsigned short old = U16(0xA673CE);
            if (f[0] == 0x53 && f[1] == 0x8B && f[2] == 0xDC && U16(0xA673CA) == U8(0xA6200E)) { ((void (__cdecl *)(void))f)(); U16(0xA673CE) = old; }
        } }
        say(g_base[0x96A00C] ? "HD TEXTURES OFF" : "HD TEXTURES ON", !g_base[0x96A00C]); break;   /* drapeau lu par patch_f5 */
    case A_SMOOTH: interp_enabled = !interp_enabled; say(interp_enabled ? "60 FPS ON" : "60 FPS OFF", interp_enabled); break;
    case A_GL: gl_apply(!opt_get(A_GL)); break;
    case A_HUD: lay[E_VIE].on ^= 1; lay[E_BOSS].on = lay[E_VIE].on; save_layout(); return;
    case A_TIMER: lay[E_TIMER].on ^= 1; save_layout(); return;
    case A_FPS: g_base[0x96A038] ^= 1; return;
    case A_KEYS: g_base[0x96A039] ^= 1; return;
    case A_STRETCH: stretch_on = !stretch_on; say(stretch_on ? "STRETCH ON" : "STRETCH OFF", stretch_on); break;
    case A_SKIP: skip_intro = !skip_intro; skip_apply(); break;
    case A_VIDEO: video_on = !video_on; say(video_on ? "VIDEO RECORDING ON" : "VIDEO RECORDING OFF", video_on); break;
    }
    save_settings();
}

/* ---------- ecran SPEEDRUN : une page de l'ecran CONFIG du jeu, avec sa police, ses sons et l'image de Nemesis en fond ---------- */
static void se(int n) { ((void (*)(int, int, int, int))0x429E60)(n, 0, 0, 0); }   /* sons des menus du jeu : 4 deplacer, 5 annuler, 6 valider */
static int vmenu(const char *title, const char *const *lab, const char *const *hint, const char *(*val)(int), const char *const *note, int n, int *sel) {
    DWORD rp[2] = {0}; int i, r = -2, step = n > 9 ? 17 : n > 7 ? 18 : 21, y0 = n > 7 ? 40 : 50; Ov o;   /* renvoie la ligne validee, -1 : retour */
    memset(&o, 0, sizeof o);
    key_hit(VK_RETURN, 0); key_hit(VK_ESCAPE, 0); nat_nav = 1;
    while (r == -2) {
        if (focused()) {
            if (key_hit(VK_UP, &rp[0])) { *sel = (*sel + n - 1) % n; se(4); }
            if (key_hit(VK_DOWN, &rp[1])) { *sel = (*sel + 1) % n; se(4); }
            if (key_hit(VK_RETURN, 0)) { r = *sel; se(r == n - 1 ? 5 : 6); }   /* derniere ligne : toujours EXIT ou BACK */
            else if (val && val(*sel) && (key_hit(VK_LEFT, 0) | key_hit(VK_RIGHT, 0))) { r = *sel; se(6); }
            else if (key_hit(VK_ESCAPE, 0)) { r = -1; se(5); }
        }
        ov_begin(&o);
        dim(0, 0, 320, 240); big_c(title, 14, 0);
        for (i = 0; i < n; i++) {
            const char *v = val ? val(i) : 0; int y = y0 + step * i;
            big(lab[i], 26, y, i != *sel);
            if (v) big(v, 294 - gwidth(1, v), y, i != *sel);
        }
        for (i = 0; note && note[i]; i++) sm(note[i], 26, y0 + step * n + 8 + 14 * i, note[i][0] == ' ' ? 0 : 1);
        if (hint[*sel][0]) { dim(0, 217, 320, 18); sm_c(hint[*sel], 219, 0); }
        ov_wait();
    }
    nat_nav = 0;
    return r;
}
static void fmt_s(char *o, double t) { unsigned s = (unsigned)max(0, t); if (s >= 3600) sprintf(o, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60); else sprintf(o, "%u:%02u", s / 60, s % 60); }
static void play_ui(const char *file, const char *title) {   /* video dans l'image du jeu */
    static const double SP[5] = { .25, .5, 1, 2, 4 };
    char a[16], b[16], nm[80]; int st, pause = 0, sp = 2, ok = play_open(file, 0, 0, 0, 1, .9f); double t, len; DWORD rp[2] = {0}; Ov o;
    memset(&o, 0, sizeof o); key_hit(VK_RETURN, 0);
    while (ov_pump()) {
        st = ok ? play_poll() : -1; t = play_time(); len = play_length();
        if (focused()) {
            if (key_hit(VK_ESCAPE, 0) | key_hit(VK_BACK, 0)) break;
            if (key_hit(VK_SPACE, 0) | key_hit(VK_RETURN, 0)) { if (st == 2) { play_seek(0); pause = 0; play_pause(0); } else { pause = !pause; play_pause(pause); } }
            if (key_hit(VK_LEFT, &rp[0])) play_seek(t - 5);
            if (key_hit(VK_RIGHT, &rp[1])) play_seek(t + 5);
            if (key_hit('R', 0)) { play_seek(0); pause = 0; play_pause(0); }
            if (key_hit(VK_UP, 0) && sp < 4) play_rate(SP[++sp]);
            if (key_hit(VK_DOWN, 0) && sp > 0) play_rate(SP[--sp]);
        }
        ov_begin(&o);
        rect(0x000000, 0, 0, 320, 240);
        if (st < 0) sm_c("This video cannot be played.", 100, 2); else if (!st) sm_c("Loading...", 100, 0);
        fmt_s(a, t); fmt_s(b, len);
        sprintf(nm, len ? "%.28s  %s / %s" : "%.28s  %s", title, a, b); text(nm, 8, 219, 0xFFFFFF, 1);
        if (len) { rect(0x404040, 8, 226, 304, 2); rect(0x40C8FF, 8, 226, (int)(304 * min(1, t / len)), 2); }
        sprintf(a, pause ? "PAUSED" : SP[sp] < 1 ? "X1/%d" : "X%d", (int)(SP[sp] < 1 ? 1 / SP[sp] : SP[sp])); text(a, 312 - (int)strlen(a) * 4, 219, pause ? 0x909090 : 0xC0C0C0, 1);
        text("SPACE PAUSE   LEFT/RIGHT 5 S   UP/DOWN SPEED   R RESTART   ESC BACK", 160 - 33 * 4, 232, 0xA0A0A0, 1);
        ov_wait();
    }
    play_close();
}

static const int OPT[9] = { A_HD, A_SMOOTH, A_STRETCH, A_HUD, A_TIMER, A_FPS, A_KEYS, A_GL, A_SKIP };
static const char *onoff(int a) { return opt_get(a) ? "ON" : "OFF"; }
static const char *opt_val(int i) { return i < 9 ? onoff(OPT[i]) : 0; }
static const char *vid_val(int i) { return i == 0 ? onoff(A_VIDEO) : 0; }
static void nat_options(void) {
    static const char *L[] = { "HD TEXTURES", "SMOOTH 60 FPS", "STRETCH 16:9", "HEALTH BARS", "RUN TIMER", "FPS COUNTER", "SHOW PRESSED KEYS", "GL TOOL", "SKIP INTRO", "BACK" };
    static const char *D[] = { "sharper backgrounds", "smoother, no input lag", "fills a wide screen", "Jill and boss health", "game time and splits", "pictures per second", "your keys on screen", "launcher at the RPD" };
    static char hb[8][52]; const char *H[10]; int sel = 0, i, r;
    for (;;) {
        for (i = 0; i < 8; i++) { char nm[4]; key_name(hot[OPT[i]], nm); sprintf(hb[i], hot[OPT[i]] ? "%s: %s" : "%.0s%s", nm, D[i]); H[i] = hb[i]; }
        H[8] = "Start right on the main menu"; H[9] = "";
        r = vmenu("GAME OPTIONS", L, H, opt_val, 0, 10, &sel);
        if (r < 0 || r == 9) return;
        opt_toggle(OPT[r]);
    }
}
static void nat_video(HWND game) {
    static const char *L[] = { "RECORD VIDEO", "OPEN VIDEO FOLDER", "BACK" }, *H[] = { "Films picture and sound", "In the folder of the game", "" };
    static const char *N[] = { "Record video", " One video of the full run, from", " its start to its end (MP4).",
        "Rebuild", " Always on, very light: the game", " itself plays your run again.", 0 };
    int sel = 0, r;
    for (;;) {
        r = vmenu("REPLAY MODES", L, H, vid_val, N, 3, &sel);
        if (r < 0 || r == 2) return;
        if (r == 0) opt_toggle(A_VIDEO);
        else { char p[MAX_PATH]; video_dir(p); ShellExecuteA(game, "open", p, 0, 0, SW_SHOWNORMAL); }
    }
}
enum { P_MAIN, P_HIST, P_VIDEO, P_OPT, P_CTRL, P_KEYS, P_HUD };
static void nat_run(int page) {
    HWND game = FindWindowA("Bio3", NULL);
    nat_page = page;
    switch (page) {
    case P_HIST: history(game); break;
    case P_VIDEO: nat_video(game); break;
    case P_OPT: nat_options(); break;
    case P_CTRL: controls(game); break;
    case P_KEYS: case P_HUD: menu(game); break;
    }
}
static const char *main_val(int i) { return i == 1 ? video_on ? "REC ON" : "REC OFF" : 0; }
static void CALLBACK nat_root(void *unused) {
    static const char *L[] = { "RUN HISTORY", "REPLAY MODES", "GAME OPTIONS", "GAME CONTROLS", "HOTKEYS", "HUD EDITOR", "EXIT" };
    static const char *H[] = { "Watch, name or delete your runs", "Video, or rebuilt by the game", "HD, 60 FPS, timer, health bars", "Up to 4 keys for each action", "See and change every shortcut", "Move and scale the display", "Back to the main menu" };
    (void)unused;
    for (;;) {
        int sel = 0, r;
        if (nat_page) nat_run(nat_page);   /* ouvert par une touche directe : on revient ensuite au menu principal */
        else while ((r = vmenu("SPEEDRUN MENU", L, H, main_val, 0, 7, &sel)) >= 0 && r < 6) {
            nat_run(r + 1);
            if (nat_after) break;
        }
        nat_nav = 0; nq = nsp = 0; nat_st = 3;
        while (nat_st != 2) SwitchToFiber(fib_game);
    }
}
#define T_LOGIC (*(void **)0x52B464)   /* page 0 de CONFIG : touches, dessin */
#define T_DRAW  (*(void **)0x52B47C)
static void *old_logic, *old_draw;
static void __cdecl nat_logic(void) {
    if (nat_st == 1) {   /* premiere image : le fond de Nemesis, celui de REBIND CONTROLS */
        nat_st = 2;
        U8(0xA465B5) = 0;   /* sans le motif de CONFIG par-dessus */
        ((void (__cdecl *)(const char *, void *))(g_base + 0x7A200))("bio19/tsuisekika.tim", ((unsigned char *(*)(unsigned))0x50A430)(0x80194000) + 0x8000);
    } else if (nat_st == 3 && !U8(0xA465B4)) { U8(0xA465A2) = 6; U8(0xA465A1) = 0; U8(0xA465B4) = 1; }   /* sortie normale de CONFIG, avec son fondu */
}
static void __cdecl nat_draw(void) {
    if (nat_st == 2) {
        if (!fib_game && !(fib_game = ConvertThreadToFiber(0))) fib_game = GetCurrentFiber();
        if (!fib_menu) fib_menu = CreateFiber(1 << 18, nat_root, 0);
        nq = nsp = 0;
        if (fib_menu) SwitchToFiber(fib_menu); else nat_st = 3;
        flush_nat();
    }   /* le motif anime de CONFIG (0x44CC00) n'est pas dessine : on voit l'image chargee par nat_logic */
}
static void nat_open(int page) {
    if (nat_st || U8(0xA449E1)) return;
    old_logic = T_LOGIC; old_draw = T_DRAW; T_LOGIC = (void *)nat_logic; T_DRAW = (void *)nat_draw;
    if (!btn_on) nat_cur = U8(0xA449E4);
    U8(0xA449E4) = U8(0xA449E5) = 4;   /* CONFIG */
    nat_page = page; nat_after = 0; nat_t = GetTickCount(); nat_st = 1; btn_on = 0;
}
static void nat_tick(int title) {   /* a chaque image : fin de l'ecran, retour au titre */
    if (!nat_st) return;
    if (nat_st == 1 ? GetTickCount() - nat_t > 8000 : title && U8(0xA449E1) == 0) {
        T_LOGIC = old_logic; T_DRAW = old_draw; nat_st = 0; nat_page = 0;
        U8(0xA449E4) = U8(0xA449E5) = (unsigned char)nat_cur;
        if (nat_after) { nat_after = 0; replay_go(); }
    }
}

/* ---------- bouton SPEEDRUN du menu principal, avec les lettres de ses propres textures ---------- */
static void title_button(void) {
    /* u, v, largeur, hauteur, decalage y ; S P E de SPECIAL, D R N d'ORIGINAL MODE, U = les cotes puis le bas du O */
    static const struct { unsigned char u, v, w, h, dy, adv; } G[] = { {192,144,4,13,0,5}, {197,144,4,13,0,5}, {202,144,4,13,0,5}, {202,144,4,13,0,5}, {54,104,5,13,0,6},
        {6,104,5,13,0,5}, {0,107,6,6,1,0}, {0,110,6,7,6,6}, {22,104,5,13,0,5} };
    unsigned **pp = (unsigned **)(g_base + 0x4FB11C), *ot = *(unsigned **)0xA5FBC0 + 3, *p; int i, x = 137;
    void (__cdecl *addprim)(void *, void *) = (void (__cdecl *)(void *, void *))(g_base + 0x36CA);
    unsigned v = btn_on ? 0x64000000 | 0x010101 * (0x80 + (GetTickCount() / 12 % 64 < 32 ? GetTickCount() / 12 % 32 : 32 - GetTickCount() / 12 % 32)) : 0x66808080;
    for (i = 0; i < 9; i++) {
        p = *pp; *pp = p + 5;
        p[0] = 1; p[1] = v; p[2] = (207 + G[i].dy) << 16 | x; p[3] = 0x7FC00000 | G[i].v << 8 | G[i].u; p[4] = G[i].h << 16 | G[i].w;
        addprim(ot, p); x += G[i].adv;
    }
    p = *pp; *pp = p + 2; p[0] = 1; p[1] = 0xE1000005; addprim(ot, p);   /* page de texture du titre */
    if (btn_on && nat_cur < 5) U32(0xA449E0 + 0x18 + 0x298 * U8(0xA61C90) + 0x68 + 0x14 * nat_cur) = 0x64404040;   /* l'autre bouton s'eteint : un seul choix allume */
    for (i = 0; i < 2; i++) { volatile short *y = (volatile short *)(0xA449E0 + 0x18 + 0x298 * i + 0x5A); if (*y == 217) *y = 224; }   /* le copyright laisse la place */
}
static void title_nav(void) {   /* bas : aller sur SPEEDRUN ; haut, gauche, droite : revenir ; valider : ouvrir */
    static unsigned was; unsigned e = nat_pad & ~was; was = nat_pad;
    if (nat_st) return;
    if (!btn_on) {
        if (e & 0x4000) { nat_cur = U8(0xA449E4); btn_on = 1; se(4); }
    } else if (e & 0xB000) { btn_on = 0; se(4); }
    else if (e & 0x80) nat_open(P_MAIN);
}

/* ---------- menu principal : signature + touches GL / aide (dans la bande noire au-dessus de l'image) ---------- */
static unsigned fade(unsigned c, int f) {   /* f : 0..256 */
    return ((c >> 16 & 255) * f >> 8) << 16 | ((c >> 8 & 255) * f >> 8) << 8 | ((c & 255) * f >> 8);
}
static void title_screen(DWORD since) {
    static const char *L1 = "SPEEDRUN VERSION", *L2 = "BY BLUEFEYZ";
    int i, f = min(256, (int)since * 256 / 400), w1 = (int)strlen(L1) * 4 + 4 + 7, x;
    char nm[4];
    if (U8(0xA449E1) != 0) {   /* ecrans avant la run (difficulte, costume...) : les modes a la place du titre, en haut */
        static const char *NM[7] = { "HD", "60 FPS", "GL TOOL", "SRT", "TIMER", "STRETCH", "RECORD VIDEO" };
        static const int act[7] = { A_HD, A_SMOOTH, A_GL, A_HUD, A_TIMER, A_STRETCH, A_VIDEO };
        for (i = 0; i < 7; i++) {   /* 4 colonnes x 2 lignes, y 3..22 (au-dessus de l'image) */
            int y = 3 + 10 * (i / 4), xx = 6 + 79 * (i % 4), on = opt_get(act[i]);
            key_name(hot[act[i]], nm); xx += keycap(xx, y, 0, 1, nm, on) + 3;
            xx += text(NM[i], xx, y + 2, fade(0xC0C0C0, f), 1) + 4;
            text(on ? "ON" : "OFF", xx, y + 2, fade(on ? 0x78B888 : 0x909090, f), 1);
        }
    } else {   /* menu principal : le titre de la version */
    if (!logo_show(286, 5, 0.33f)) {   /* sans D3D11 : la signature en pixels */
        text(L1, 316 - w1, 4, fade(0xFFFFFF, f), 1);
        text("V1", 316 - 7, 4, fade(0x40C0FF, f), 1);
        rect(fade(0x40C0FF, f), 316 - w1, 10, w1, 1);
        text(L2, 316 - (int)strlen(L2) * 4 + 1, 12, fade(0x808080, f), 1);
    }
    {   /* touches directes, y 18..26, l'une apres l'autre : M menu, V video, G lance-grenades */
        static const int act[3] = { A_MENU, A_VIDEO, A_GL }; x = 6;
        for (i = 0; i < 3; i++) {
            static const char *NM[3] = { "SPEEDRUN MENU", "RECORD VIDEO", "GL TOOL" }; int on = i && opt_get(act[i]), g = max(0, min(256, ((int)since - 250 - 150 * i) * 256 / 300));
            if (!hot[act[i]] || !g) continue;
            key_name(hot[act[i]], nm); x += keycap(x, 18, 0, 1, nm, on) + 3;
            x += text(NM[i], x, 20, fade(on ? 0xFFFFFF : 0xA0A0A0, g), 1) + 4;
            if (i) {   /* pastille ON / OFF */
                int w = 15; rect(fade(on ? 0x30503A : 0x282828, g), x, 18, w, 9); text(on ? "ON" : "OFF", x + (on ? 4 : 2), 20, fade(on ? 0xC0E0CC : 0x808080, g), 1); x += w;
            }
            x += 8;
        }
    }
    title_button();
    }
}

static int rp_slow;   /* ralenti de la relecture : 0 = x1, 1 = x1/2, 2 = x1/4 */
static void rp_pause(HWND game) {   /* relecture en pause : le jeu est fige tant que cette boucle tourne */
    Ov o; int run = 1; unsigned c0 = CURR;
    ov_open(&o, game);
    key_hit(VK_SPACE, 0);
    ov_begin(&o);
    rect(0x101010, 90, 100, 140, 30);
    text("REPLAY PAUSED", 160 - 13 * 2, 106, 0x00FFFF, 1);
    text("SPACE RESUME  F9 STOP", 160 - 21 * 2, 118, 0xA0A0A0, 1);
    ov_end(&o);
    while (run && ov_pump()) {
        if (focused() && key_hit(VK_SPACE, 0)) run = 0;
        if (focused() && keydown(VK_F9)) { replay_end(); run = 0; }
        ov_wait();
    }
    ov_close(&o);
    SAVE += CURR - c0;   /* si l'horloge du jeu a avance pendant la pause, le temps de jeu reste cale */
}

/* video : une seule par run, du depart officiel a la fin (+ 8 s) ou a l'abandon ; rien hors run ni par salle */
static void rec_session(void) {
    static int tries; static DWORD fin; extern int interp_enabled; char p[MAX_PATH]; SYSTEMTIME s; ULARGE_INTEGER fr; int on = running && full_run;
    if (!(finished && full_run)) fin = 0; else { if (!fin) fin = GetTickCount(); on = GetTickCount() - fin < 8000; }
    if (rec_error()) say("VIDEO ERROR: RECORDING STOPPED", 0);
    if (rec_on()) { if (!on || !video_on) rec_stop(on || run_saved); return; }   /* run trop courte pour l'historique : sa video part avec elle */
    if (!rec_arm) { tries = 0; return; }
    if (!running || !full_run || !video_on) { rec_arm = 0; return; }
    video_dir(p);
    if (GetDiskFreeSpaceExA(p, &fr, 0, 0) && fr.QuadPart < 3ull << 30) { rec_arm = 0; say("DISK ALMOST FULL: NO VIDEO", 0); return; }
    GetLocalTime(&s);
    sprintf(vid_name, "%04u-%02u-%02u_%02u-%02u-%02u.mp4", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond); strcat(p, vid_name);
    if (rec_start(p, interp_enabled ? 60 : 30)) { rec_arm = 0; say("VIDEO RECORDING", 1); }
    else { vid_name[0] = 0; if (++tries > 300) { rec_arm = 0; say("VIDEO NOT AVAILABLE ON THIS PC", 0); } }   /* la video d'avant finit peut-etre de s'ecrire */
}

__declspec(dllexport) void __cdecl timer_frame(void *drawfn) {
    static int menu_state, pdown, kdown, ed[4], gdown; static DWORD title_t;
    char a[32], b[32];
    int i, ww, hh;
    (void)drawfn;
    if (!g_base) g_base = (unsigned char *)GetModuleHandleA("ddraw.dll");
    unsigned st = STATE, total = TOTAL, pos = (STAGE << 8) | ROOM, igt, t;
    igt = (st & 0x4000) ? total : CURR - SAVE + total;
    if (!loaded) { loaded = 1; load(); load_layout(); load_keys(); probe(); load_settings(); last_pos = pos; last_total = total; }
    if (g_base) keys_apply();   /* touches 3 et 4 des actions du jeu */
    { static int hooked; if (!hooked) { hooked = 1; door_hook_install(); pad_hook_install(); gfx_init();
        /* le texte rouge "GL tool activated" de REbirth passe sous notre bouton : notre bandeau dit deja GL TOOL ON */
        { unsigned char *c = g_base + 0xAFB1E; DWORD old; if (c[0] == 0xE8 && *(int *)(c + 1) == 0xB6660 - 0xAFB23 && VirtualProtect(c, 5, PAGE_EXECUTE_READWRITE, &old)) { memset(c, 0x90, 5); VirtualProtect(c, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 5); } }
        } }
    if (rp_on && focused() && keydown(VK_F9)) replay_end();   /* F9 : fin de la relecture, retour au titre */
    if (rp_on && rp_monwait && (STATE & 0x8000000) && !(STATE & 0x00C10000) && rp_mon_apply()) rp_monwait = 0;   /* attend la salle du bloc enregistre */
    if (rp_on && !rp_sync) rp_puppet();
    if (rp_on && focused()) {   /* pendant la relecture : Espace pause, haut/bas vitesse */
        static DWORD last;
        if (key_hit(VK_DOWN, 0) && rp_slow < 2) rp_slow++;
        if (key_hit(VK_UP, 0) && rp_slow > 0) rp_slow--;
        if (rp_slow) { DWORD now = GetTickCount(), dt = now - last; if (dt < 100) Sleep(dt * ((1 << rp_slow) - 1)); }   /* chaque image dure 2 ou 4 fois plus */
        last = GetTickCount();
        if (key_hit(VK_SPACE, 0)) { rp_pause(GetForegroundWindow()); return; }
    }
    {   /* ecrans avant la run : T et I choisissent ce qui s'affiche pendant la run (sauve dans hud_layout.txt) */
        int prerun = OLDRM == 0xFF && OLDCAM == 0xFF && HP == 0 && U8(0xA449E0) == 3 && U8(0xA449E1) != 0;
        static int pt, pi;
        if (prerun) {
            if (key_edge(hot[A_TIMER], &pt)) opt_toggle(A_TIMER);
            if (key_edge(hot[A_HUD], &pi)) opt_toggle(A_HUD);
            tdown = 0; ed[1] = 1;   /* la touche ne fait pas aussi son action normale */
        }
    }

    if (HP == 65516 || OLDRM == 0xFF || OLDCAM == 0xFF) {   /* retour au titre (double F9 de REbirth confirme) / nouvelle partie : reset auto ; pas sur le 1er F9, que REbirth peut annuler */
        if (running && full_run && ncur) save_run(0);   /* run abandonnee (F9, titre, game over) : gardee dans l'historique */
        running = 0; finished = 0; ncur = 0; idx = 0; offset = 0;
    }
    if (!rp_on && !(st & 0x10000000) && !running && !finished && ROOM == 13 && CAM == 11 && (st & 0x8000000)) {        /* depart officiel */
        running = 1; full_run = 1; visible = 1; offset = 0; ncur = 0; idx = 0; nrec = 0; nrpl = 0; if (caprpl < 0) caprpl = 0; nilog = 0; if (capilog < 0) capilog = 0; nrst = 0; if (caprst < 0) caprst = 0; nmon = 0; vid_name[0] = 0; rec_arm = 1; run_saved = 0; if (capmon < 0) capmon = 0; if (snap_prev) memset(snap_prev, 0, SNAP_N); GetLocalTime(&run_start); rst_on = 1; cur_t = 0; door_snapshot("STRT");
        if (g_base) { *(int *)(g_base + 0x701154) = lay[E_VIE].on || lay[E_BOSS].on ? 2 : 0; g_base[0x96A039] = 1; }   /* SRT selon le choix d'avant la run, touches allumees, FPS laisses tels quels */
    }

    if (focused() && !nat_st && hot[A_TIMER] && keydown(hot[A_TIMER])) {
        if (!tdown) tdown = GetTickCount();
        else if (tdown != 1 && GetTickCount() - tdown >= 1000) {   /* reset manuel : repart d'ici, hors comparaison */
            if (running && full_run && ncur) save_run(0);
            running = 1; finished = 0; full_run = 0; visible = 1; offset = igt; ncur = 0; tdown = 1;
        }
    } else if (tdown) {
        if (tdown != 1) visible = !visible;
        tdown = 0;
    }

    t = !running && !finished ? 0 : igt >= offset ? igt - offset : 0;   /* hors run : 0:00.00 */
    if (running && full_run) { rec_add(t); rpl_add(t); }
    rst_on = running && full_run; cur_t = t;
    if (rst_on && mon_wait && (st & 0x8000000) && !(st & 0x00C10000) && (STAGE << 8 | ROOM) != mon_from) { mons_snapshot(); mon_wait = 0; }   /* 1er instant jouable de la salle */
    if (running && pos != last_pos) {   /* porte franchie */
        add_split(door_name(OLDRM, ROOM), t);
        if (full_run && !pb_fin && ncur > npb) save_pb(0);   /* pas encore de run fini : garder le plus avance */
    }
    if (running && ROOM == 14 && OLDRM == 15 && CAM == 2 && (st & 0x4000) && total != last_total) {   /* fin */
        add_split("FIN", t); running = 0; finished = 1;
        if (full_run) save_run(1);
        if (full_run && (!pb_fin || t < pb[npb - 1].t)) save_pb(1);
    }
    last_pos = pos; last_total = total;

    if (key_edge(hot[A_HD], &ed[0])) opt_toggle(A_HD);
    if (key_edge(hot[A_HUD], &ed[1])) { int *m = (int *)(g_base + 0x701154); *m = (*m + 1) % 3; }   /* off / debug / barres */
    if (key_edge(hot[A_FPS], &ed[2])) opt_toggle(A_FPS);
    { static int sd, vd; if (key_edge(hot[A_STRETCH], &sd)) opt_toggle(A_STRETCH); if (key_edge(hot[A_VIDEO], &vd)) opt_toggle(A_VIDEO); }
    stretch_apply();
    if (key_edge(hot[A_KEYS], &ed[3])) opt_toggle(A_KEYS);
    if (key_edge(hot[A_SMOOTH], &kdown)) opt_toggle(A_SMOOTH);
    if (focused() && !nat_st && hot[A_EDIT] && keydown(hot[A_EDIT])) { if (!pdown) { pdown = 1; menu_state = 1; } } else pdown = 0;
    if (st & 0x10000) menu_state = 0;   /* scene / video : la pause du jeu y echange les tampons d'image et le figeait -> editeur refuse */
    if (menu_state == 1) { menu_state = 2; return; }   /* une image sans HUD : c'est elle qui reste figee sous l'editeur */
    if (menu_state == 2) { menu_state = 0; menu(GetForegroundWindow()); }

    {   /* titre : ancienne salle/camera 0xFF et pas de PV (signal de retour au titre des autosplitters) */
        int title = OLDRM == 0xFF && OLDCAM == 0xFF && HP == 0 && U8(0xA449E0) == 3;   /* 0 logos, 2 fondu, 3 menu principal */
        int main_menu = title && U8(0xA449E1) == 0;
        static int kd[4], ka[4] = { A_MENU, A_HIST, A_CTRL, A_HELP }, kp[4] = { P_MAIN, P_HIST, P_CTRL, P_KEYS };
        nat_tick(title);
        for (i = 0; i < 4; i++) if (key_edge(hot[ka[i]], &kd[i]) && main_menu) nat_open(kp[i]);
        if (rp_back && !rp_on && main_menu && !nat_st) { rp_back = 0; nat_open(P_HIST); }   /* fin de relecture : retour dans l'historique */
        if (main_menu) title_nav(); else btn_on = 0;
        if (key_edge(hot[A_GL], &gdown) && title) opt_toggle(A_GL);   /* GL : seulement avant la run */
        if (title) { if (!title_t) title_t = GetTickCount(); if (!nat_st) title_screen(GetTickCount() - title_t); }
        rec_session();
    }
    if (rp_on) { static const char *SL[3] = { "REPLAY  SPACE PAUSE  UP/DOWN SPEED  F9 STOP", "REPLAY X1/2  SPACE PAUSE  UP/DOWN SPEED  F9 STOP", "REPLAY X1/4  SPACE PAUSE  UP/DOWN SPEED  F9 STOP" }; const char *m = SL[rp_slow]; text(m, 160 - (int)strlen(m) * 2, 14, 0x00FFFF, 1); }
    if (toast && GetTickCount() < toast) text(tmsg, 160 - (int)strlen(tmsg) * 2, 4, tcol, 1); else toast = 0;
    if (g_base[0x96A03A]) {   /* mode HUD (touche I) : drapeau pose par ddraw.dll ce frame-ci */
        int bhp = *(int *)(g_base + 0x96A03C), dt;
        unsigned col = hp_update(&dt);
        g_base[0x96A03A] = 0;
        if (lay[E_VIE].on) draw_vie(lay[E_VIE], jill.shown, jill.ghost, col, &ww, &hh);
        if (bhp > 0) { if (bhp > bmax) { bmax = bhp; if (!boss.shown) boss.shown = boss.ghost = 0; } }
        anim_step(&boss, bhp > 0 && bmax ? bhp * 1000 / bmax : 0, dt, 2);
        if (bhp <= 0 && !boss.ghost) bmax = 0;   /* boss mort : la barre se vide puis disparait */
        if (bmax && lay[E_BOSS].on) draw_boss(lay[E_BOSS], boss.shown, boss.ghost, boss.flash > 0 ? 0xFFFFFF : 0x3030E0, &ww, &hh);
    }
    if (g_base[0x96A038] && lay[E_FPS].on) {   /* images reelles (+ images simulees de Smooth 60, comptees sur 500 ms) */
        extern unsigned st_mid; static unsigned m0, sim; static DWORD t0;
        DWORD now = GetTickCount(); unsigned real = *(unsigned *)(g_base + 0x96A008);
        if (now - t0 >= 500) { sim = (st_mid - m0) * 1000 / max(1, now - t0); m0 = st_mid; t0 = now; }
        if (sim) sprintf(a, "FPS %u SIM", real + sim); else sprintf(a, "FPS %u", real);
        draw_text(lay[E_FPS], a, sim ? 0x60E0FF : 0xFFFFFF, &ww, &hh);
    }
    if (g_base[0x96A039] && lay[E_KEYS].on) draw_keys(lay[E_KEYS], 0, &ww, &hh);
    if (!visible) { flush(); return; }
    if (lay[E_ROOM].on) { Pos rp = lay[E_ROOM]; draw_room(&rp, room_name(), &ww, &hh); }
    if (!lay[E_TIMER].on) { flush(); return; }

    /* timer : temps total, puis ecart au meilleur run sur le dernier split (vert = en avance) */
    if (finished && ncur) t = cur[ncur - 1].t;
    fmt(a, t);
    i = ncur - 1;
    if (full_run && i >= 0 && npb) {   /* ecart toujours affiche : meme nom de split le plus proche, sinon meme numero */
        int j, k = -1, d; unsigned ad;
        for (j = max(0, i - LOOKAHEAD); j < npb && j <= i + LOOKAHEAD; j++)
            if (!strcmp(pb[j].name, cur[i].name) && (k < 0 || abs(j - i) < abs(k - i))) k = j;
        if (k < 0) k = min(i, npb - 1);
        d = (int)cur[i].t - (int)pb[k].t; ad = (unsigned)abs(d);
        sprintf(b, "%c%u.%02u", d < 0 ? '-' : '+', ad / 60, ad % 60 * 100 / 60);
        draw_timer(lay[E_TIMER], a, finished ? 0x40C8FF : 0xFFFFFF, b, d < 0 ? 0x40E040 : 0x4040E8, &ww, &hh);
    } else draw_timer(lay[E_TIMER], a, finished ? 0x40C8FF : 0xFFFFFF, "-.--", 0x808080, &ww, &hh);
    flush();
}
