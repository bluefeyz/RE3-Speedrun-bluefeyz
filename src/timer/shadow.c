/* Vraies ombres portees (touche de la version, defaut J).
   Le jeu dessine sous chaque perso une tache ronde : 9 quads FT4 soustractifs (clut 0x78C0, uv 0x62..0x7E x 0xE1..0xFF)
   deja projetes sur le sol en perspective. On ne la dessine plus ; a sa place on dessine la silhouette du perso :
   - la tache donne le plan du sol (homographie : coordonnees de la tache -> ecran) ;
   - chaque sommet du modele (prims REbirth D4/D8, coordonnees flottantes) est descendu sur le sol le long de la
     direction de la lumiere, selon sa hauteur au-dessus des pieds ;
   - la silhouette est fusionnee ligne par ligne (pas de zones plus sombres ou elle se recouvre) et dessinee en
     bandes D8 soustractives avec la texture de la tache.
   Calcul sur l'image N, dessin a l'image N+1 recale sur la nouvelle position de la tache. */
#include <windows.h>
#include <math.h>
#include <string.h>

typedef void (__cdecl *Handler)(void *);
int shadow_on = 0;   /* mode immersif experimental : off par defaut */ unsigned shadow_cam, shadow_ammo;   /* shadow_ammo : emplacement<<16 | objet<<8 | munitions de l'arme en main (interp.c), 0 = inconnu */
static DWORD shot_t; static int budget, flash_done;   /* salle/camera, fournie par interp.c */
float shadow_lx = 0.55f, shadow_lz = -0.35f;   /* direction de la lumiere au sol par unite de hauteur (repere de la tache) */

#define MAXB 16
#define MAXT 1500
#define MAXS 4000
#define ROW 0.5f   /* hauteur d'une bande, en pixels du jeu (320x240) */
typedef struct { float x0, x1, y; unsigned col; } Span;
typedef struct { double h[9]; } Hm;
typedef struct {
    int n; Span s[MAXS];
    unsigned key[9]; short kx[9], ky[9]; int nk;   /* position de chaque case de la tache (cle = uv) a l'image N */
    float z, cx, cy, fy, ext, lum, lavg, k, top; double A[4]; Hm H; int drawn, age, flash; unsigned clut;   /* lum : eclairage du modele ; flash : images restantes du flash de tir */   /* A : forme du sol lissee ; ext : taille de l'ombre */   /* fy : ecrasement vertical du sol (flou plus fin en hauteur) */
} Shadow;
static Shadow sh[MAXB], old[MAXB]; static int nsh, nold;
static unsigned blob_tpage = 0xD9, blob_clut = 0x78C0;

static int is_blob(const unsigned *d) {
    unsigned c = d[1] >> 24;
    return (c & 0xFC) == 0x2C && (d[3] >> 16) == 0x78C0 && ((d[5] >> 16) & 0x60) == 0x40;   /* FT4, clut tache, soustractif */
}

/* ---------- homographie (8 inconnues, moindres carres) ---------- */
static int solve(double a[8][9]) {
    int i, j, k, p;
    for (i = 0; i < 8; i++) {
        for (p = i, j = i + 1; j < 8; j++) if (fabs(a[j][i]) > fabs(a[p][i])) p = j;
        if (fabs(a[p][i]) < 1e-9) return 0;
        if (p != i) for (k = 0; k < 9; k++) { double t = a[i][k]; a[i][k] = a[p][k]; a[p][k] = t; }
        for (j = 0; j < 8; j++) if (j != i) { double f = a[j][i] / a[i][i]; for (k = i; k < 9; k++) a[j][k] -= f * a[i][k]; }
    }
    for (i = 0; i < 8; i++) a[i][8] /= a[i][i];
    return 1;
}
static int fit(const float *u, const float *v, const float *x, const float *y, int n, Hm *H) {
    double A[8][9] = {{0}}; int i, j, k;
    for (i = 0; i < n; i++) {
        double r[2][9] = {{u[i], v[i], 1, 0, 0, 0, -u[i] * x[i], -v[i] * x[i], x[i]},
                          {0, 0, 0, u[i], v[i], 1, -u[i] * y[i], -v[i] * y[i], y[i]}};
        for (k = 0; k < 2; k++) for (j = 0; j < 8; j++) { int m; for (m = 0; m < 9; m++) A[j][m] += r[k][j] * r[k][m]; }
    }
    if (!solve(A)) return 0;
    for (i = 0; i < 8; i++) H->h[i] = A[i][8];
    H->h[8] = 1; return 1;
}
static int fit_aff(const float *u, const float *v, const float *x, const float *y, int n, Hm *H) {
    /* sol en affine (sans terme de perspective) : bien plus stable avec des sommets arrondis au pixel, et l'ombre est petite */
    double M[3][3] = {{0}}, bx[3] = {0}, by[3] = {0}, iv[3][3], det; int i, j;
    for (i = 0; i < n; i++) {
        double r[3] = {u[i], v[i], 1};
        for (j = 0; j < 3; j++) { int k; for (k = 0; k < 3; k++) M[j][k] += r[j] * r[k]; bx[j] += r[j] * x[i]; by[j] += r[j] * y[i]; }
    }
    det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
    if (fabs(det) < 1e-9) return 0;
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) {
        int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
        iv[i][j] = (M[a][c] * M[b][d] - M[a][d] * M[b][c]) / det;
    }
    for (i = 0; i < 3; i++) { H->h[i] = iv[i][0] * bx[0] + iv[i][1] * bx[1] + iv[i][2] * bx[2]; H->h[3 + i] = iv[i][0] * by[0] + iv[i][1] * by[1] + iv[i][2] * by[2]; }
    H->h[6] = H->h[7] = 0; H->h[8] = 1; return 1;
}
static void apply(const Hm *H, double u, double v, double *x, double *y) {
    const double *h = H->h; double w = h[6] * u + h[7] * v + h[8];
    *x = (h[0] * u + h[1] * v + h[2]) / w; *y = (h[3] * u + h[4] * v + h[5]) / w;
}
static void inv(const Hm *H, Hm *I) {
    const double *m = H->h; double *o = I->h, d;
    o[0] = m[4] * m[8] - m[5] * m[7]; o[1] = m[2] * m[7] - m[1] * m[8]; o[2] = m[1] * m[5] - m[2] * m[4];
    o[3] = m[5] * m[6] - m[3] * m[8]; o[4] = m[0] * m[8] - m[2] * m[6]; o[5] = m[2] * m[3] - m[0] * m[5];
    o[6] = m[3] * m[7] - m[4] * m[6]; o[7] = m[1] * m[6] - m[0] * m[7]; o[8] = m[0] * m[4] - m[1] * m[3];
    d = o[8]; if (fabs(d) > 1e-12) { int i; for (i = 0; i < 9; i++) o[i] /= d; }
}

/* ---------- calcul sur l'image terminee ---------- */
typedef struct { float x[3], y[3]; } Tri;
static Tri tri[MAXT];
static float fl(unsigned w) { float f; memcpy(&f, &w, 4); return f; }
static float zof(const unsigned *d, int v) { return fl(d[((d[1] >> 24) & 0x0C) == 0x08 ? 17 + v : 13 + v]); }   /* profondeur du sommet */

void shadow_frame(const unsigned char *ev, int stride, int n) {   /* ev : entrees {fn, prim...} */
    static float bu[MAXB][40], bv[MAXB][40], bx[MAXB][40], by[MAXB][40]; static int bn[MAXB];
    int i, j, k, nb = 0;
    static unsigned lastcam = ~0u; unsigned cam = shadow_cam;
    memcpy(old, sh, sizeof sh); nold = nsh; nsh = 0;
    if (cam != lastcam) { nold = 0; lastcam = cam; }   /* changement de camera : rien a reprendre de l'ancienne vue */
    if (!shadow_on) return;
    { static unsigned la; if (shadow_ammo && la && (shadow_ammo >> 8) == (la >> 8) && (shadow_ammo & 0xFF) < (la & 0xFF)) shot_t = GetTickCount(); la = shadow_ammo; }
    /* 1. taches : une tache = les cases qui partagent des coins (union-find) ; deux zombies colles ne se melangent plus */
    {
        static const unsigned *q[MAXB * 9 + 16]; static int par[MAXB * 9 + 16], cl[MAXB * 9 + 16];
        int nq = 0, a, c;
        for (i = 0; i < n && nq < MAXB * 9 + 16; i++) { const unsigned *d = (const unsigned *)(ev + i * stride + 4); if (is_blob(d)) { q[nq] = d; par[nq] = nq; nq++; } }
        for (a = 0; a < nq; a++) for (c = a + 1; c < nq; c++) {
            int e, f, same = 0;
            for (e = 0; e < 4 && !same; e++) for (f = 0; f < 4; f++) if (q[a][2 + 2 * e] == q[c][2 + 2 * f]) { same = 1; break; }
            if ((q[a][3] & 0xFFFF) == (q[c][3] & 0xFFFF)) same = 0;   /* meme case : forcement deux taches differentes */
            if (same) { int ra = a, rc = c; while (par[ra] != ra) ra = par[ra]; while (par[rc] != rc) rc = par[rc]; if (ra != rc) par[rc] = ra; }
        }
        for (a = 0; a < nq; a++) { int r = a; while (par[r] != r) r = par[r]; cl[a] = -1;
            for (c = 0; c < a; c++) { int r2 = c; while (par[r2] != r2) r2 = par[r2]; if (r2 == r) { cl[a] = cl[c]; break; } }
            if (cl[a] < 0) { if (nb == MAXB) continue; cl[a] = nb; bn[nb] = 0; sh[nb].nk = 0; nb++; } }
        for (a = 0; a < nq; a++) {
            const unsigned *d = q[a]; int b = cl[a];
            if (b < 0) continue;
            blob_clut = d[3] >> 16; blob_tpage = d[5] >> 16;
            if (sh[b].nk < 9) { Shadow *s = &sh[b]; s->key[s->nk] = d[3] & 0xFFFF; s->kx[s->nk] = (short)(d[2] & 0xFFFF); s->ky[s->nk] = (short)(d[2] >> 16); s->nk++; }
            for (j = 0; j < 4 && bn[b] < 40; j++) {
                unsigned uv = d[3 + 2 * j] & 0xFFFF;
                bu[b][bn[b]] = ((uv & 0xFF) - 0x62) / 28.0f; bv[b][bn[b]] = ((uv >> 8) - 0xE1) / 30.0f;
                bx[b][bn[b]] = (short)(d[2 + 2 * j] & 0xFFFF); by[b][bn[b]] = (short)(d[2 + 2 * j] >> 16); bn[b]++;
            }
        }
    }
    /* 2. pour chaque tache : silhouette du perso au-dessus */
    for (k = 0; k < nb; k++) {
        Hm H, I; double cx, cy, ax, ay, s1, s2, sc; int nt = 0, lcnt = 0; double lsum = 0; float best = 1e9f, zf = 0.5f, ymin = 1e9f, ymax = -1e9f;
        Shadow *s = &sh[k];
        s->n = 0; s->drawn = 0; s->z = 0.5f; s->age = 0; s->flash = 0; s->lum = s->lavg = 0; s->k = 1; s->cx = s->cy = -1e4f; s->fy = 1;
        int ob = -1;
        if (bn[k] < 4 || !fit_aff(bu[k], bv[k], bx[k], by[k], bn[k], &H)) continue;
        { double mx = 0, my = 0; float bd = 30; int o; apply(&H, 0.5, 0.5, &mx, &my);
          for (o = 0; o < nold; o++) { float d = fabsf(old[o].cx - (float)mx) + fabsf(old[o].cy - (float)my); if (d < bd) { bd = d; ob = o; } }
          if (ob >= 0) { H.h[0] = (H.h[0] + old[ob].A[0]) / 2; H.h[1] = (H.h[1] + old[ob].A[1]) / 2; H.h[3] = (H.h[3] + old[ob].A[2]) / 2; H.h[4] = (H.h[4] + old[ob].A[3]) / 2;
                         H.h[2] = mx - 0.5 * (H.h[0] + H.h[1]); H.h[5] = my - 0.5 * (H.h[3] + H.h[4]); }   /* forme lissee, centre actuel */
          s->A[0] = H.h[0]; s->A[1] = H.h[1]; s->A[2] = H.h[3]; s->A[3] = H.h[4]; }
        inv(&H, &I);
        apply(&H, 0.5, 0.5, &cx, &cy);
        apply(&H, 0.6, 0.5, &ax, &ay); s1 = hypot(ax - cx, ay - cy) / 0.1;
        apply(&H, 0.5, 0.6, &ax, &ay); s2 = hypot(ax - cx, ay - cy) / 0.1;
        sc = s1 > s2 ? s1 : s2;   /* pixels par unite de tache, axe le moins raccourci */
        if (sc < 1 || sc > 200) continue;
        s->cx = (float)cx; s->cy = (float)cy; s->fy = (float)((s1 < s2 ? s1 : s2) / sc);
        /* le perso : le sommet de modele le plus proche des pieds donne sa profondeur ; on garde les polygones
           de la colonne au-dessus de la tache a cette profondeur (Jill a plusieurs palettes, un autre perso devant est ecarte) */
        for (i = 0; i < n; i++) {
            const unsigned *d = (const unsigned *)(ev + i * stride + 4); unsigned c = d[1] >> 24; int nv, v;
            if ((c & 0xF0) != 0xD0 || (c & 2)) continue;
            nv = (c & 0x0C) == 0x08 ? 4 : 3;
            for (v = 0; v < nv; v++) {
                float x = fl(d[2 + 4 * v]), y = fl(d[3 + 4 * v]), e = fabsf(x - (float)cx) + 2 * fabsf(y - (float)cy);
                if (e < best) { best = e; zf = zof(d, v); s->clut = d[4] >> 16; }
            }
        }
        if (best > 3 * sc) continue;   /* pas de modele au-dessus de cette tache */
        for (i = 0; i < n && nt < MAXT - 1; i++) {
            const unsigned *d = (const unsigned *)(ev + i * stride + 4); unsigned c = d[1] >> 24; int nv, v; double px[4], py[4];
            if ((c & 0xF0) != 0xD0 || (c & 2)) continue;
            nv = (c & 0x0C) == 0x08 ? 4 : 3;
            for (v = 0; v < nv; v++) {
                float x = fl(d[2 + 4 * v]), y = fl(d[3 + 4 * v]); double fu, fv, hgt, ox, oy;
                float z = zof(d, v);
                if (fabsf(x - (float)cx) > 1.8 * sc || y > cy + sc || y < cy - 12 * sc) break;
                if (zf > 0 && z > 0 && fabsf(z - zf) > 0.15f * zf) break;   /* autre profondeur : pas ce perso */
                hgt = (cy - y) / sc; if (hgt < 0) hgt = 0; if (hgt > 4) hgt = 4;
                apply(&I, x, cy, &fu, &fv);                 /* point du sol sous le sommet */
                apply(&H, fu + shadow_lx * hgt, fv + shadow_lz * hgt, &ox, &oy);
                px[v] = ox; py[v] = oy;
            }
            if (v < nv) continue;
            { int q; for (q = 0; q < nv; q++) { unsigned w = q ? d[1 + 4 * q] : d[1]; unsigned r = w & 0xFF, g = (w >> 8) & 0xFF, b = (w >> 16) & 0xFF;
                lsum += r > g ? (r > b ? r : b) : (g > b ? g : b); lcnt++; } }
            tri[nt].x[0] = (float)px[0]; tri[nt].y[0] = (float)py[0]; tri[nt].x[1] = (float)px[1]; tri[nt].y[1] = (float)py[1];
            tri[nt].x[2] = (float)px[2]; tri[nt].y[2] = (float)py[2]; nt++;
            if (nv == 4) {   /* quad PSX : 0 1 2 / 1 3 2 */
                tri[nt].x[0] = (float)px[1]; tri[nt].y[0] = (float)py[1]; tri[nt].x[1] = (float)px[3]; tri[nt].y[1] = (float)py[3];
                tri[nt].x[2] = (float)px[2]; tri[nt].y[2] = (float)py[2]; nt++;
            }
        }
        s->z = zf > 0 ? zf : 0.5f; s->H = H; s->top = (float)cy;
        for (i = 0; i < n; i++) {   /* haut du perso (pour placer le flash a hauteur de l'arme) */
            const unsigned *d = (const unsigned *)(ev + i * stride + 4); unsigned c = d[1] >> 24; int v, nv;
            if ((c & 0xF0) != 0xD0 || (c & 2)) continue;
            nv = (c & 0x0C) == 0x08 ? 4 : 3;
            for (v = 0; v < nv; v++) { float x = fl(d[2 + 4 * v]), y = fl(d[3 + 4 * v]);
                if (fabsf(x - (float)cx) < 1.8 * sc && y < s->top && y > cy - 12 * sc && fabsf(zof(d, v) - zf) <= 0.15f * zf) s->top = y; }
        }
        /* eclairage : piece sombre -> ombre faible ; pic soudain (flash du tir) -> ombre effacee + lumiere au sol */
        if (lcnt) {
            s->lum = (float)(lsum / lcnt);
            s->lavg = ob >= 0 && old[ob].lavg > 0 ? old[ob].lavg : s->lum;
            s->flash = ob >= 0 && old[ob].flash > 0 ? old[ob].flash - 1 : 0;
            if (s->lum > s->lavg * 1.3f + 10) s->flash = 6;
            else s->lavg = s->lavg * 0.9f + s->lum * 0.1f;
            s->k = fmaxf(0.3f, fminf(1.0f, (s->lavg - 24) / 72));
            { float t = (float)(GetTickCount() - shot_t); if (shot_t && t < 280) s->k *= 1.0f - 0.75f * expf(-t / 85.0f); }   /* le flash du tir efface l'ombre */
        }
        for (i = 0; i < nt; i++) for (j = 0; j < 3; j++) { if (tri[i].y[j] < ymin) ymin = tri[i].y[j]; if (tri[i].y[j] > ymax) ymax = tri[i].y[j]; }
        /* garde-fous : ombre aberrante (sol mal estime, polygones d'autre chose) -> on n'en fait rien */
        if (nt && (ymax - ymin > 8 * sc || ymax < cy - 6 * sc || ymin > cy + 6 * sc)) nt = 0;
        if (nt) {   /* l'ombre ne change pas de taille d'un coup : sinon on garde la precedente (au plus 6 images) */
            float xmin = 1e9f, xmax = -1e9f;
            for (i = 0; i < nt; i++) for (j = 0; j < 3; j++) { if (tri[i].x[j] < xmin) xmin = tri[i].x[j]; if (tri[i].x[j] > xmax) xmax = tri[i].x[j]; }
            s->ext = (xmax - xmin + 2) * (ymax - ymin + 2);
            if (ob >= 0 && old[ob].n && old[ob].ext > 0 && old[ob].age < 6 && (s->ext > 1.7f * old[ob].ext || s->ext < 0.55f * old[ob].ext)) nt = 0;
        }
        /* 3. fusion ligne par ligne (demi-pixel du jeu) */
        if (nt && ymax - ymin < 240) {
            float y; static float iv[MAXT][2]; int ni;
            for (y = floorf(ymin * 4) / 4; y < ymax && s->n < MAXS; y += ROW) {
                float yc = y + ROW / 2, ya = y, yb = y + ROW, dist; int a, b2; unsigned g;
                for (ni = 0, i = 0; i < nt; i++) {   /* etendue du triangle dans toute la bande (les triangles tres fins ne passent pas entre deux lignes) */
                    float lo = 1e9f, hi = -1e9f; int e;
                    for (e = 0; e < 3; e++) {
                        float x0 = tri[i].x[e], y0 = tri[i].y[e], x1 = tri[i].x[(e + 1) % 3], y1 = tri[i].y[(e + 1) % 3], x, t;
                        if (y0 >= ya && y0 <= yb) { if (x0 < lo) lo = x0; if (x0 > hi) hi = x0; }
                        if (y1 == y0) continue;
                        for (t = ya; t <= yb; t += ROW) if ((y0 <= t) != (y1 <= t)) {
                            x = x0 + (t - y0) * (x1 - x0) / (y1 - y0);
                            if (x < lo) lo = x; if (x > hi) hi = x;
                        }
                    }
                    if (hi >= lo) { iv[ni][0] = lo; iv[ni][1] = hi + 0.05f; ni++; }
                }
                for (a = 1; a < ni; a++) for (b2 = a; b2 > 0 && iv[b2][0] < iv[b2 - 1][0]; b2--) {   /* tri par debut */
                    float t0 = iv[b2][0], t1 = iv[b2][1]; iv[b2][0] = iv[b2 - 1][0]; iv[b2][1] = iv[b2 - 1][1]; iv[b2 - 1][0] = t0; iv[b2 - 1][1] = t1; }
                dist = fabsf(yc - (float)cy) / (float)(ymax - ymin + 1);   /* plus pale loin des pieds */
                g = (unsigned)(0x80 * s->k * (1.0f - 0.45f * dist)); g = g | g << 8 | g << 16;
                for (a = 0; a < ni && s->n < MAXS; ) {
                    float lo = iv[a][0], hi = iv[a][1];
                    for (a++; a < ni && iv[a][0] <= hi + 0.2f; a++) if (iv[a][1] > hi) hi = iv[a][1];
                    s->s[s->n].x0 = lo; s->s[s->n].x1 = hi; s->s[s->n].y = y; s->s[s->n].col = g; s->n++;
                }
            }
        }
    }
    /* perso non detecte a cette image : on garde sa derniere ombre (decalee avec la tache) quelques images, sans clignoter */
    for (k = 0; k < nb; k++) if (!sh[k].n && sh[k].cx > -1e3f) {
        int o, bo = -1; float bd = 30;
        for (o = 0; o < nold; o++) { float d = fabsf(old[o].cx - sh[k].cx) + fabsf(old[o].cy - sh[k].cy); if (old[o].n && old[o].age < 10 && d < bd) { bd = d; bo = o; } }
        if (bo >= 0) {
            float dx = sh[k].cx - old[bo].cx, dy = sh[k].cy - old[bo].cy; int m;
            sh[k].n = old[bo].n; sh[k].z = old[bo].z; sh[k].fy = old[bo].fy; sh[k].ext = old[bo].ext; sh[k].lavg = old[bo].lavg; sh[k].k = old[bo].k; sh[k].H = old[bo].H;
            sh[k].flash = old[bo].flash > 0 ? old[bo].flash - 1 : 0; sh[k].age = old[bo].age + 1;
            for (m = 0; m < sh[k].n; m++) { sh[k].s[m] = old[bo].s[m]; sh[k].s[m].x0 += dx; sh[k].s[m].x1 += dx; sh[k].s[m].y += dy; }
        }
    }
    nsh = nb;
}

void shadow_begin(void) { int i; for (i = 0; i < nsh; i++) sh[i].drawn = 0; budget = 9000; flash_done = 0; }

static void quad(Handler d8, const float *x, const float *y, const unsigned *uv, unsigned col, unsigned tpage, float z) {
    unsigned p[21]; int q;
    p[0] = 0;
    for (q = 0; q < 4; q++) { p[1 + 4 * q] = col; memcpy(&p[2 + 4 * q], &x[q], 4); memcpy(&p[3 + 4 * q], &y[q], 4); p[4 + 4 * q] = uv[q]; }
    p[1] |= 0xDA000000; p[4] |= blob_clut << 16; p[8] |= tpage << 16;
    for (q = 17; q < 21; q++) memcpy(&p[q], &z, 4);
    d8(p);
}
static unsigned warm(float f, unsigned r, unsigned g, unsigned b) {   /* couleur 0xBBGGRR modulee */
    return (unsigned)(b * f) << 16 | (unsigned)(g * f) << 8 | (unsigned)(r * f);
}
/* flash du tir : la piece s'eclaire (chaud), halo autour du tireur, tache de lumiere au sol ; ~1/4 s */
static void shot_flash(Handler d8, const Shadow *s, float dx, float dy) {
    float t = (float)(GetTickCount() - shot_t), f, x[4], y[4], gx, gy, r;
    unsigned add = (blob_tpage & ~0x60u) | 0x20, flat[4] = {0xF070, 0xF070, 0xF070, 0xF070}, ruv[4] = {0xE162, 0xE17E, 0xFF62, 0xFF7E};
    static const double U[4] = {-3.5, 4.5, -3.5, 4.5}, V[4] = {-3.5, -3.5, 4.5, 4.5};
    int q;
    if (!shot_t || t > 280) return;
    f = expf(-t / 85.0f);
    (void)flat;
    if (!s) return;
    gx = s->cx + dx; gy = s->cy + dy - (s->cy - s->top) * 0.6f; r = 40 + (s->cy - s->top) * 1.6f;   /* halo a hauteur de l'arme */
    x[0] = x[2] = gx - r; x[1] = x[3] = gx + r; y[0] = y[1] = gy - r; y[2] = y[3] = gy + r;
    quad(d8, x, y, ruv, warm(f, 0xFF, 0xC0, 0x70), add, s->z);
    for (q = 0; q < 4; q++) { double ox, oy; apply(&s->H, U[q], V[q], &ox, &oy); x[q] = (float)ox + dx; y[q] = (float)oy + dy; }   /* sol, en perspective */
    quad(d8, x, y, ruv, warm(f, 0xFF, 0xB0, 0x60), add, s->z);
}

/* appele pour chaque prim avant de la dessiner ; 1 = ne pas la dessiner (case de tache) */
int shadow_prim(const unsigned *d, Handler d8) {
    int i, j; unsigned key; short x, y;
    if (!shadow_on || !is_blob(d)) return 0;
    key = d[3] & 0xFFFF; x = (short)(d[2] & 0xFFFF); y = (short)(d[2] >> 16);
    for (i = 0; i < nsh; i++) {
        Shadow *s = &sh[i]; float dx, dy; unsigned p[21]; int m;
        for (j = 0; j < s->nk; j++) if (s->key[j] == key && abs(s->kx[j] - x) < 40 && abs(s->ky[j] - y) < 40) break;
        if (j == s->nk) {   /* case pas vue a l'image N (tache coupee par le bord...) : on recale sur le centre */
            if (s->drawn || fabsf(s->cx - x) > 40 || fabsf(s->cy - y) > 40) continue;
            j = -1;   /* pas de case de reference : pas de recalage */
        }
        if (!s->n) return 0;        /* pas de perso trouve au-dessus : on garde la tache d'origine */
        if (s->drawn) return 1;
        s->drawn = 1;
        dx = j < 0 ? 0 : (float)(x - s->kx[j]); dy = j < 0 ? 0 : (float)(y - s->ky[j]);
        if (!flash_done) {   /* une fois par image, au niveau du sol : depuis le joueur s'il est a l'ecran */
            int pl; flash_done = 1;
            for (pl = 0; pl < nsh && !(sh[pl].n && (sh[pl].clut & 0xFFC0) >= 0x7840 && (sh[pl].clut & 0xFFC0) <= 0x7880); pl++);
            shot_flash(d8, pl < nsh ? &sh[pl] : s, pl < nsh && &sh[pl] != s ? 0 : dx, pl < nsh && &sh[pl] != s ? 0 : dy);
        }
        int nc = budget >= s->n * 7 ? 7 : budget >= s->n * 3 ? 3 : 1;   /* beaucoup de zombies : flou allege plutot que ralentir */
        budget -= s->n * nc;
        for (m = 0; m < s->n * nc; m++) {   /* nc copies decalees a 1/nc d'intensite = flou (le soustractif s'additionne) */
            static const float OX[7] = {0, 1, -1, 0.5f, -0.5f, 0.5f, -0.5f}, OY[7] = {0, 0, 0, 0.87f, 0.87f, -0.87f, -0.87f};
            const Span *b = &s->s[m / nc]; int c7 = m % nc;
            float dist = fminf(1.0f, fabsf(b->y - s->cy) / (40 * s->fy + 8)), r = 1.0f + 3.6f * dist;   /* net aux pieds, flou au loin */
            float X0 = b->x0 + dx + OX[c7] * r, X1 = b->x1 + dx + OX[c7] * r, Y0 = b->y + dy + OY[c7] * r * s->fy, Y1 = Y0 + ROW;
            unsigned uv = 0xF070, g = (b->col & 0xFF) / nc + 1, col = g | g << 8 | g << 16;   /* centre de la texture de la tache */
            p[0] = 0; p[1] = 0xDA000000 | col;
            memcpy(&p[2], &X0, 4); memcpy(&p[3], &Y0, 4); p[4] = blob_clut << 16 | uv;
            p[5] = col; memcpy(&p[6], &X1, 4); memcpy(&p[7], &Y0, 4); p[8] = blob_tpage << 16 | uv;
            p[9] = col; memcpy(&p[10], &X0, 4); memcpy(&p[11], &Y1, 4); p[12] = uv;
            p[13] = col; memcpy(&p[14], &X1, 4); memcpy(&p[15], &Y1, 4); p[16] = uv;
            memcpy(&p[17], &s->z, 4); memcpy(&p[18], &s->z, 4); memcpy(&p[19], &s->z, 4); memcpy(&p[20], &s->z, 4);
            d8(p);
        }
        return 1;
    }
    return 1;   /* tache apparue a cette image : cachee une image, son ombre arrive a la suivante */
}

/* ---------- atmosphere (mode immersif) : dessinee juste avant Present, par-dessus toute l'image ---------- */
int shadow_force, shadow_ingame;   /* en jeu (pas titre ni menus), fourni par interp.c */
static void quadc(Handler d8, const float *x, const float *y, const unsigned *col, unsigned tpage) {   /* couleurs par sommet (degrade) */
    unsigned p[21], uv = 0xF070; int q; float z = 0.5f;
    p[0] = 0;
    for (q = 0; q < 4; q++) { p[1 + 4 * q] = col[q]; memcpy(&p[2 + 4 * q], &x[q], 4); memcpy(&p[3 + 4 * q], &y[q], 4); p[4 + 4 * q] = uv; }
    p[1] |= 0xDA000000; p[4] |= blob_clut << 16; p[8] |= tpage << 16;
    for (q = 17; q < 21; q++) memcpy(&p[q], &z, 4);
    d8(p);
}
static unsigned gray(unsigned g) { return g | g << 8 | g << 16; }
void shadow_post(Handler d8) {
    unsigned sub = blob_tpage, add = (blob_tpage & ~0x60u) | 0x20, c[4];
    float x[4], y[4], t = (float)(GetTickCount() - shot_t);
    if (!shadow_on || !(shadow_ingame || shadow_force) || !blob_clut) return;
    /* ombres plus profondes : on enfonce un peu les sombres sur toute l'image */
    x[0] = x[2] = -8; x[1] = x[3] = 328; y[0] = y[1] = -8; y[2] = y[3] = 248;
    c[0] = c[1] = c[2] = c[3] = gray(0x14); quadc(d8, x, y, c, sub);
    /* vignette : 4 bandes en degrade vers les bords */
    { const unsigned V = 0x70, E = 0;
      x[0] = x[2] = -8; x[1] = x[3] = 328; y[0] = y[1] = -8; y[2] = y[3] = 60;  c[0] = c[1] = gray(V); c[2] = c[3] = gray(E); quadc(d8, x, y, c, sub);
      y[0] = y[1] = 180; y[2] = y[3] = 248; c[0] = c[1] = gray(E); c[2] = c[3] = gray(V); quadc(d8, x, y, c, sub);
      x[0] = x[2] = -8; x[1] = x[3] = 70; y[0] = y[1] = -8; y[2] = y[3] = 248; c[0] = c[2] = gray(V); c[1] = c[3] = gray(E); quadc(d8, x, y, c, sub);
      x[0] = x[2] = 250; x[1] = x[3] = 328; c[0] = c[2] = gray(E); c[1] = c[3] = gray(V); quadc(d8, x, y, c, sub); }
    /* flash du tir sur toute l'image (persos compris) */
    if (shot_t && t < 280) {
        float f = expf(-t / 85.0f);
        x[0] = x[2] = -8; x[1] = x[3] = 328; y[0] = y[1] = -8; y[2] = y[3] = 248;
        c[0] = c[1] = c[2] = c[3] = warm(f, 0x50, 0x36, 0x18); quadc(d8, x, y, c, add);
    }
}
