/* Cubos DC v2 - mini "Minecraft" para Dreamcast (KallistiOS)
 *
 * Novedades: mundo 192x192, personaje visible (3a persona), cuevas, minerales,
 * biomas (desierto/nieve), dia y noche con sol y luna, cerdos, contador de FPS.
 *
 * Controles:
 *   Stick analogico : caminar (relativo a la camara)
 *   D-Pad           : mover la camara
 *   A               : saltar / nadar / subir (vuelo)
 *   X (mantener)    : romper bloque
 *   B (mantener)    : poner bloque
 *   Y               : camara 1a / 3a persona
 *   START           : volar ON/OFF  (con LT+RT apretados: mundo nuevo)
 *   Gatillos L / R  : cambiar bloque del hotbar
 */
#include <kos.h>
#include <math.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

/* ---------------- Configuracion ---------------- */
#define WX 192           /* tamano del mundo (max 255). 128 = carga mas rapido */
#define WZ 192
#define WY 32
#define SEA 11
#define VIEW_R 14        /* radio de dibujado: 12 = mas FPS, 16 = mas lejos */
#define USE_FOG 1
#define SHOW_FPS 1
#define NPIG 10
#define DAY_LEN 300.0f   /* segundos por dia completo */

#define G (VIEW_R * 2 + 2)
#define NEAR 0.08f
#define FOCAL 400.0f
#define PW 0.3f
#define PH 1.75f
#define EYE 1.55f
#define MAXW 1400
#define PI_F 3.14159265f

enum { AIR, GRASS, DIRT, STONE, SAND, WATER, LOG, LEAVES, SNOW, PLANKS, COBBLE, COAL };

static const uint8_t hotbar[8] = { GRASS, DIRT, STONE, COBBLE, PLANKS, LOG, SAND, LEAVES };

/* ---------------- Datos globales ---------------- */
static uint8_t world[WX][WZ][WY];
static uint8_t vmask[WX][WZ][WY];
static uint8_t ctop[WX][WZ];

static float gx[G][G], gz[G][G];
static int ox, oz;
static float ex, ey, ez, cyw, syw, cp, sp;
static float light = 1.0f;

static pvr_poly_hdr_t hdr_op, hdr_tr, hdr_sky;
static pvr_ptr_t tex;
static uint32_t facecol[6];

static const int DX[6] = { 0, 0, 1, -1, 0, 0 };
static const int DY[6] = { 1, -1, 0, 0, 0, 0 };
static const int DZ[6] = { 0, 0, 0, 0, 1, -1 };
static const float SHADE[6] = { 1.0f, 0.5f, 0.8f, 0.8f, 0.66f, 0.66f };

typedef struct { uint8_t x, y, z, m; } wat_t;
static wat_t wl[MAXW];
static int nwater;

static float px, py, pz, vy, yaw, pitch;
static int tgt[3], prv[3];

typedef struct { float x, y, z, u, v; } cv_t;

/* ---------------- Utilidades ---------------- */
static uint32_t hsh(int x, int y, int s) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static int cl255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

static inline int getb(int x, int y, int z) {
    if (y >= WY) return AIR;
    if (y < 0 || x < 0 || z < 0 || x >= WX || z >= WZ) return STONE;
    return world[x][z][y];
}

static inline int solid(int b) { return b != AIR && b != WATER; }

static uint32_t pack_lit(float r, float g, float b, float shade) {
    float l = light * shade;
    float lb = l * (1.0f + (1.0f - light) * 0.7f);
    if (lb > 1.0f) lb = 1.0f;
    return PVR_PACK_COLOR(1.0f, r * l, g * l, b * lb);
}

static void tile_uv(int tile, float *u0, float *u1, float *v0, float *v1) {
    *u0 = (tile & 7) * 0.125f; *u1 = *u0 + 0.124f;
    *v0 = (tile >> 3) * 0.5f;  *v1 = *v0 + 0.499f;
}

/* ---------------- Texturas procedurales (atlas 128x32) ------------------- */
static void tile_px(int t, int x, int y, int *r, int *g, int *b) {
    int n = (int)(hsh(x, y, t) & 31) - 16;
    int R = 128, Gc = 128, B = 128;
    switch (t) {
    case 0: R = 95; Gc = 159; B = 53; break;
    case 1:
        if (y < 4 + (int)(hsh(x, 0, 9) & 1)) { R = 95; Gc = 159; B = 53; }
        else { R = 134; Gc = 96; B = 67; }
        break;
    case 2: R = 134; Gc = 96; B = 67; break;
    case 3: R = 125; Gc = 125; B = 125; break;
    case 4: R = 219; Gc = 207; B = 142; n /= 2; break;
    case 5: R = 40; Gc = 90; B = 210; n = (((x + y * 2) & 7) < 2) ? 10 : -6; break;
    case 6: { int s = (int)(hsh(x, 0, 6) & 15) - 8; R = 102 + s; Gc = 81 + s; B = 49 + s; n /= 3; } break;
    case 7: { int dx = x - 8, dy = y - 8, ring = ((dx * dx + dy * dy) / 9) & 1;
              R = 170 - ring * 30; Gc = 135 - ring * 25; B = 80 - ring * 15; n /= 3; } break;
    case 8: R = 50; Gc = 125; B = 30;
            if (hsh(x, y, 88) % 5 == 0) { R -= 25; Gc -= 40; B -= 15; }
            break;
    case 9: R = 245; Gc = 248; B = 252; n /= 4; break;
    case 10:
        if (y < 4 + (int)(hsh(x, 0, 10) & 1)) { R = 245; Gc = 248; B = 252; n /= 4; }
        else { R = 134; Gc = 96; B = 67; }
        break;
    case 11: R = 170; Gc = 134; B = 79; n /= 3;
             if ((y & 3) == 3) { R -= 45; Gc -= 38; B -= 28; }
             if (((x + (y >> 2) * 5) & 15) == 0) { R -= 30; Gc -= 25; B -= 18; }
             break;
    case 12: R = Gc = B = 118;
             if ((y & 7) == 0 || ((x + ((y >> 3) & 1) * 4) & 7) == 0) { R = Gc = B = 78; n /= 3; }
             break;
    case 13: R = 235; Gc = 188; B = 148; n /= 4;                 /* cara */
             if (y < 4) { R = 90; Gc = 60; B = 35; n = (int)(hsh(x, y, 13) & 15) - 8; }
             else if ((y == 6 || y == 7) && ((x >= 3 && x <= 5) || (x >= 10 && x <= 12))) {
                 R = 30; Gc = 30; B = 50; n = 0;
                 if (x == 3 || x == 12) { R = Gc = B = 245; }
             }
             else if (y == 11 && x >= 6 && x <= 9) { R = 150; Gc = 80; B = 70; n = 0; }
             break;
    case 14: R = Gc = B = 125;                                   /* carbon */
             if (hsh(x >> 1, y >> 1, 140) % 5 == 0) { R = Gc = B = 35; n /= 3; }
             break;
    case 15: R = Gc = B = 255; n = 0; break;
    }
    *r = cl255(R + n); *g = cl255(Gc + n); *b = cl255(B + n);
}

static uint16_t atlas[32 * 128] __attribute__((aligned(32)));

static void build_texture(void) {
    for (int ty = 0; ty < 2; ty++)
        for (int tx = 0; tx < 8; tx++)
            for (int y = 0; y < 16; y++)
                for (int x = 0; x < 16; x++) {
                    int r, g, b;
                    tile_px(ty * 8 + tx, x, y, &r, &g, &b);
                    atlas[(ty * 16 + y) * 128 + tx * 16 + x] =
                        (uint16_t)((0xF << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4));
                }
    tex = pvr_mem_malloc(sizeof(atlas));
    pvr_txr_load(atlas, tex, sizeof(atlas));
}

static int tile_of(int b, int d) {
    switch (b) {
    case GRASS:  return d == 0 ? 0 : d == 1 ? 2 : 1;
    case DIRT:   return 2;
    case STONE:  return 3;
    case SAND:   return 4;
    case WATER:  return 5;
    case LOG:    return d < 2 ? 7 : 6;
    case LEAVES: return 8;
    case SNOW:   return d == 0 ? 9 : d == 1 ? 2 : 10;
    case PLANKS: return 11;
    case COBBLE: return 12;
    case COAL:   return 14;
    }
    return 15;
}

/* ---------------- HUD basico ---------------- */
static void hud_quad(float x0, float y0, float x1, float y1, int tile, uint32_t col, float z) {
    float u0, u1, v0, v1;
    pvr_vertex_t v;
    tile_uv(tile, &u0, &u1, &v0, &v1);
    v.oargb = 0; v.argb = col; v.z = z;
    v.flags = PVR_CMD_VERTEX; v.x = x0; v.y = y0; v.u = u0; v.v = v0; pvr_prim(&v, sizeof(v));
    v.x = x1; v.y = y0; v.u = u1; v.v = v0; pvr_prim(&v, sizeof(v));
    v.x = x0; v.y = y1; v.u = u0; v.v = v1; pvr_prim(&v, sizeof(v));
    v.flags = PVR_CMD_VERTEX_EOL; v.x = x1; v.y = y1; v.u = u1; v.v = v1; pvr_prim(&v, sizeof(v));
}

static void loading(float f) {
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    pvr_prim(&hdr_op, sizeof(hdr_op));
    hud_quad(166, 222, 474, 258, 15, PVR_PACK_COLOR(1.0f, 0.1f, 0.1f, 0.1f), 100.0f);
    hud_quad(170, 226, 170 + 300.0f * clampf(f, 0.01f, 1.0f), 254, 15,
             PVR_PACK_COLOR(1.0f, 0.3f, 0.85f, 0.3f), 101.0f);
    pvr_list_finish();
    pvr_scene_finish();
}

/* ---------------- Mundo ---------------- */
static uint8_t calcmask(int x, int y, int z) {
    int b = getb(x, y, z);
    uint8_t m = 0;
    if (!b) return 0;
    for (int d = 0; d < 6; d++) {
        int n = getb(x + DX[d], y + DY[d], z + DZ[d]);
        if (b == WATER ? (n == AIR) : (n == AIR || n == WATER)) m |= (uint8_t)(1 << d);
    }
    return m;
}

static void uptop(int x, int z) {
    int y = WY - 1;
    while (y > 0 && !world[x][z][y]) y--;
    ctop[x][z] = (uint8_t)y;
}

static void setb(int x, int y, int z, int b) {
    if (x < 0 || z < 0 || x >= WX || z >= WZ || y < 0 || y >= WY) return;
    world[x][z][y] = (uint8_t)b;
    uptop(x, z);
    for (int d = -1; d < 6; d++) {
        int a = x, c = y, e = z;
        if (d >= 0) { a += DX[d]; c += DY[d]; e += DZ[d]; }
        if (a >= 0 && a < WX && e >= 0 && e < WZ && c >= 0 && c < WY)
            vmask[a][e][c] = calcmask(a, c, e);
    }
}

static float vnoise(float x, float y, int s) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    float a = (hsh(xi, yi, s) & 1023) / 1023.0f;
    float b = (hsh(xi + 1, yi, s) & 1023) / 1023.0f;
    float c = (hsh(xi, yi + 1, s) & 1023) / 1023.0f;
    float d = (hsh(xi + 1, yi + 1, s) & 1023) / 1023.0f;
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}

static float h3(int x, int y, int z, int s) { return (hsh(x + z * 7919, y, s) & 1023) / 1023.0f; }

static float vnoise3(float x, float y, float z, int s) {
    int xi = (int)floorf(x), yi = (int)floorf(y), zi = (int)floorf(z);
    float fx = x - xi, fy = y - yi, fz = z - zi;
    float a000 = h3(xi, yi, zi, s),         a100 = h3(xi + 1, yi, zi, s);
    float a010 = h3(xi, yi + 1, zi, s),     a110 = h3(xi + 1, yi + 1, zi, s);
    float a001 = h3(xi, yi, zi + 1, s),     a101 = h3(xi + 1, yi, zi + 1, s);
    float a011 = h3(xi, yi + 1, zi + 1, s), a111 = h3(xi + 1, yi + 1, zi + 1, s);
    float x00 = a000 + (a100 - a000) * fx, x10 = a010 + (a110 - a010) * fx;
    float x01 = a001 + (a101 - a001) * fx, x11 = a011 + (a111 - a011) * fx;
    float y0 = x00 + (x10 - x00) * fy, y1 = x01 + (x11 - x01) * fy;
    return y0 + (y1 - y0) * fz;
}

static void generate(int seed) {
    memset(world, 0, sizeof(world));
    memset(vmask, 0, sizeof(vmask));
    loading(0.02f);

    /* terreno y biomas */
    for (int x = 0; x < WX; x++) {
        if ((x & 15) == 0) loading(0.02f + 0.30f * x / WX);
        for (int z = 0; z < WZ; z++) {
            float n = 0.5f * vnoise(x * 0.03f, z * 0.03f, seed)
                    + 0.3f * vnoise(x * 0.08f, z * 0.08f, seed + 1)
                    + 0.2f * vnoise(x * 0.20f, z * 0.20f, seed + 2);
            float temp = vnoise(x * 0.012f + 50.0f, z * 0.012f + 50.0f, seed + 9);
            int h = (int)((n - 0.2f) * 28.0f + 6.0f);
            if (h < 2) h = 2;
            if (h > WY - 9) h = WY - 9;
            int desert = temp > 0.66f, snowy = temp < 0.30f;
            int sandy = h <= SEA + 1 || desert;
            for (int y = 0; y <= h; y++) {
                int b;
                if (y == h) b = sandy ? SAND : ((h >= 20 || snowy) ? SNOW : GRASS);
                else if (y >= h - 3) b = sandy ? SAND : DIRT;
                else b = STONE;
                world[x][z][y] = (uint8_t)b;
            }
            for (int y = h + 1; y <= SEA; y++) world[x][z][y] = WATER;
        }
    }

    /* cuevas y carbon */
    for (int x = 1; x < WX - 1; x++) {
        if ((x & 15) == 0) loading(0.32f + 0.40f * x / WX);
        for (int z = 1; z < WZ - 1; z++) {
            int h = WY - 1;
            while (h > 0 && !world[x][z][h]) h--;
            int top = h;
            while (top > 0 && world[x][z][top] == WATER) top--;
            for (int y = 3; y <= top; y++) {
                if (world[x][z][y] == AIR || world[x][z][y] == WATER) continue;
                if (top <= SEA + 1 && y > top - 4) continue;
                float n1 = vnoise3(x * 0.07f, y * 0.10f, z * 0.07f, seed + 21);
                if (n1 > 0.43f && n1 < 0.57f) {
                    float n2 = vnoise3(x * 0.07f + 100.0f, y * 0.10f, z * 0.07f, seed + 22);
                    if (n2 > 0.43f && n2 < 0.57f) { world[x][z][y] = AIR; continue; }
                }
                if (world[x][z][y] == STONE && hsh(x * 31 + y, z, seed + 5) % 70 == 0)
                    world[x][z][y] = COAL;
            }
        }
    }

    for (int x = 0; x < WX; x++) for (int z = 0; z < WZ; z++) uptop(x, z);
    loading(0.75f);

    /* arboles */
    for (int x = 3; x < WX - 3; x++)
        for (int z = 3; z < WZ - 3; z++) {
            int y = ctop[x][z];
            int b = world[x][z][y];
            if (y < SEA + 2 || y > 22) continue;
            int rate = (b == GRASS) ? 55 : (b == SNOW && y < 20) ? 110 : 0;
            if (!rate || hsh(x, z, seed + 7) % rate != 0) continue;
            int th = 4 + (int)(hsh(x, z, seed + 8) % 2);
            for (int dy = th - 2; dy <= th + 1; dy++) {
                int r = dy >= th ? 1 : 2;
                for (int dx = -r; dx <= r; dx++)
                    for (int dz = -r; dz <= r; dz++) {
                        if (dy < th && abs(dx) == r && abs(dz) == r && (hsh(x + dx, z + dz, dy) & 1)) continue;
                        if (world[x + dx][z + dz][y + dy] == AIR) world[x + dx][z + dz][y + dy] = LEAVES;
                    }
            }
            for (int i = 1; i <= th; i++) world[x][z][y + i] = LOG;
        }

    for (int x = 0; x < WX; x++) for (int z = 0; z < WZ; z++) uptop(x, z);
    for (int x = 0; x < WX; x++) {
        if ((x & 15) == 0) loading(0.80f + 0.20f * x / WX);
        for (int z = 0; z < WZ; z++)
            for (int y = 0; y <= ctop[x][z]; y++) vmask[x][z][y] = calcmask(x, y, z);
    }
}

static void find_spawn(void) {
    float bd = 1e9f;
    int bx = WX / 2, bz = WZ / 2;
    for (int x = 2; x < WX - 2; x++)
        for (int z = 2; z < WZ - 2; z++) {
            int t = ctop[x][z], b = world[x][z][t];
            if (t > SEA + 1 && b != LEAVES && b != LOG && b != WATER) {
                float dd = (float)((x - WX / 2) * (x - WX / 2) + (z - WZ / 2) * (z - WZ / 2));
                if (dd < bd) { bd = dd; bx = x; bz = z; }
            }
        }
    px = bx + 0.5f; pz = bz + 0.5f; py = ctop[bx][bz] + 1.01f; vy = 0;
}

/* ---------------- Render base ---------------- */
static void emit_cam(const cv_t *in, uint32_t col, float bias) {
    cv_t out[5];
    int nin = 0, n = 0;
    for (int i = 0; i < 4; i++) if (in[i].z >= NEAR) nin++;
    if (!nin) return;

    if (nin == 4) {
        memcpy(out, in, 4 * sizeof(cv_t));
        n = 4;
    } else {
        for (int i = 0; i < 4; i++) {
            const cv_t *a = &in[i], *b = &in[(i + 1) & 3];
            int ai = a->z >= NEAR, bi = b->z >= NEAR;
            if (ai) out[n++] = *a;
            if (ai != bi) {
                float t = (NEAR - a->z) / (b->z - a->z);
                out[n].x = a->x + (b->x - a->x) * t;
                out[n].y = a->y + (b->y - a->y) * t;
                out[n].z = NEAR;
                out[n].u = a->u + (b->u - a->u) * t;
                out[n].v = a->v + (b->v - a->v) * t;
                n++;
            }
        }
    }

    float sx[5], sy[5], sz[5];
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (int i = 0; i < n; i++) {
        float inv = 1.0f / out[i].z;
        sx[i] = 320.0f + out[i].x * FOCAL * inv;
        sy[i] = 240.0f - out[i].y * FOCAL * inv;
        sz[i] = inv * bias;
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    if (maxx < 0 || minx > 640 || maxy < 0 || miny > 480) return;

    static const uint8_t ord3[3] = { 0, 1, 2 };
    static const uint8_t ord4[4] = { 0, 1, 3, 2 };
    static const uint8_t ord5[5] = { 0, 1, 4, 2, 3 };
    const uint8_t *ord = n == 3 ? ord3 : n == 4 ? ord4 : ord5;

    pvr_vertex_t v;
    v.oargb = 0;
    v.argb = col;
    for (int k = 0; k < n; k++) {
        int i = ord[k];
        v.flags = (k == n - 1) ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
        v.x = sx[i]; v.y = sy[i]; v.z = sz[i];
        v.u = out[i].u; v.v = out[i].v;
        pvr_prim(&v, sizeof(v));
    }
}

static void emit_grid(const int c[4][3], int tile, uint32_t col, float bias) {
    cv_t in[4];
    float u0, u1, v0, v1;
    tile_uv(tile, &u0, &u1, &v0, &v1);
    for (int i = 0; i < 4; i++) {
        int ix = c[i][0] - ox, iz = c[i][2] - oz;
        if (ix < 0 || ix >= G || iz < 0 || iz >= G) return;
        float x1 = gx[ix][iz], z1 = gz[ix][iz], dy = (float)c[i][1] - ey;
        in[i].x = x1;
        in[i].y = dy * cp - z1 * sp;
        in[i].z = dy * sp + z1 * cp;
        in[i].u = (i == 1 || i == 2) ? u1 : u0;
        in[i].v = (i >= 2) ? v1 : v0;
    }
    emit_cam(in, col, bias);
}

#define C(i, a, b, cc) do { c[i][0] = (a); c[i][1] = (b); c[i][2] = (cc); } while (0)

static void cube_face(int x, int y, int z, int d, int tile, uint32_t col, float bias) {
    int c[4][3];
    switch (d) {
    case 0: if (ey <= y + 1) return;
        C(0, x, y + 1, z); C(1, x + 1, y + 1, z); C(2, x + 1, y + 1, z + 1); C(3, x, y + 1, z + 1); break;
    case 1: if (ey >= y) return;
        C(0, x, y, z); C(1, x + 1, y, z); C(2, x + 1, y, z + 1); C(3, x, y, z + 1); break;
    case 2: if (ex <= x + 1) return;
        C(0, x + 1, y + 1, z); C(1, x + 1, y + 1, z + 1); C(2, x + 1, y, z + 1); C(3, x + 1, y, z); break;
    case 3: if (ex >= x) return;
        C(0, x, y + 1, z + 1); C(1, x, y + 1, z); C(2, x, y, z); C(3, x, y, z + 1); break;
    case 4: if (ez <= z + 1) return;
        C(0, x + 1, y + 1, z + 1); C(1, x, y + 1, z + 1); C(2, x, y, z + 1); C(3, x + 1, y, z + 1); break;
    default: if (ez >= z) return;
        C(0, x, y + 1, z); C(1, x + 1, y + 1, z); C(2, x + 1, y, z); C(3, x, y, z); break;
    }
    emit_grid(c, tile, col, bias);
}

static void render_world(void) {
    int pbx = (int)floorf(ex), pbz = (int)floorf(ez);
    float pm = fabsf(pitch) > 1.0f ? 5.0f : 0.0f;
    ox = pbx - VIEW_R;
    oz = pbz - VIEW_R;
    nwater = 0;

    for (int i = 0; i < G; i++)
        for (int j = 0; j < G; j++) {
            float dx = (float)(ox + i) - ex, dz = (float)(oz + j) - ez;
            gx[i][j] = dx * cyw - dz * syw;
            gz[i][j] = dx * syw + dz * cyw;
        }

    for (int i = 0; i < G - 1; i++) {
        int x = ox + i;
        if (x < 0 || x >= WX) continue;
        for (int j = 0; j < G - 1; j++) {
            int z = oz + j;
            if (z < 0 || z >= WZ) continue;
            int rx = i - VIEW_R, rz = j - VIEW_R;
            if (rx * rx + rz * rz > VIEW_R * VIEW_R) continue;
            float cx = gx[i][j], cz = gz[i][j];
            if (cz < -2.2f - pm) continue;
            if (fabsf(cx) > 0.9f * cz + 2.4f + pm) continue;

            int top = ctop[x][z];
            for (int y = 0; y <= top; y++) {
                int m = vmask[x][z][y];
                if (!m) continue;
                int b = world[x][z][y];
                if (b == WATER) {
                    if (nwater < MAXW) {
                        wl[nwater].x = (uint8_t)x; wl[nwater].y = (uint8_t)y;
                        wl[nwater].z = (uint8_t)z; wl[nwater].m = (uint8_t)m;
                        nwater++;
                    }
                    continue;
                }
                for (int d = 0; d < 6; d++)
                    if (m & (1 << d)) cube_face(x, y, z, d, tile_of(b, d), facecol[d], 1.0f);
            }
        }
    }
}

/* ---------------- Cielo: sol y luna ---------------- */
static void cam_xf(float dx, float dy, float dz, float *x, float *y, float *z) {
    float x1 = dx * cyw - dz * syw, z1 = dx * syw + dz * cyw;
    *x = x1;
    *y = dy * cp - z1 * sp;
    *z = dy * sp + z1 * cp;
}

static void sky_quad(float dx, float dy, float dz, float size, uint32_t col) {
    float x, y, z, u0, u1, v0, v1;
    cv_t q[4];
    cam_xf(dx, dy, dz, &x, &y, &z);
    if (z < 5.0f) return;
    tile_uv(15, &u0, &u1, &v0, &v1);
    q[0].x = x - size; q[0].y = y + size; q[0].u = u0; q[0].v = v0;
    q[1].x = x + size; q[1].y = y + size; q[1].u = u1; q[1].v = v0;
    q[2].x = x + size; q[2].y = y - size; q[2].u = u1; q[2].v = v1;
    q[3].x = x - size; q[3].y = y - size; q[3].u = u0; q[3].v = v1;
    for (int i = 0; i < 4; i++) q[i].z = z;
    emit_cam(q, col, 1.0f);
}

static void render_sky(float dayp) {
    float a = dayp * 2.0f * PI_F, sa = sinf(a), ca = cosf(a);
    if (sa > 0.02f)
        sky_quad(ca * 96.0f, sa * 96.0f, 28.0f, 9.0f, PVR_PACK_COLOR(1.0f, 1.0f, 0.95f, 0.6f));
    else if (sa < -0.02f)
        sky_quad(-ca * 96.0f, -sa * 96.0f, -28.0f, 6.0f, PVR_PACK_COLOR(1.0f, 0.85f, 0.9f, 1.0f));
}

/* ---------------- Modelos (jugador y cerdos) ---------------- */
typedef struct {
    float px, py, pz, hx, hy, hz, coy;
    float c[3], t[3];
    int front;
} prt_t;

static float mx_, my_, mz_, mcos, msin;

static void model_begin(float x, float y, float z, float yawm) {
    mx_ = x; my_ = y; mz_ = z; mcos = cosf(yawm); msin = sinf(yawm);
}

static void draw_part(const prt_t *p, float swing) {
    static const uint8_t fi[6][4] = { {2, 3, 7, 6}, {0, 1, 5, 4}, {3, 7, 5, 1},
                                      {6, 2, 0, 4}, {7, 6, 4, 5}, {2, 3, 1, 0} };
    cv_t cc[8], in[4];
    float cs = cosf(swing), ss = sinf(swing);
    for (int i = 0; i < 8; i++) {
        float lx = (i & 1) ? p->hx : -p->hx;
        float ly = p->coy + ((i & 2) ? p->hy : -p->hy);
        float lz = (i & 4) ? p->hz : -p->hz;
        float X = p->px + lx, Y = p->py + ly * cs - lz * ss, Z = p->pz + ly * ss + lz * cs;
        float wx = mx_ + X * mcos + Z * msin, wy = my_ + Y, wz = mz_ - X * msin + Z * mcos;
        cam_xf(wx - ex, wy - ey, wz - ez, &cc[i].x, &cc[i].y, &cc[i].z);
    }
    for (int f = 0; f < 6; f++) {
        int tile = (f == 4) ? p->front : 15;
        float u0, u1, v0, v1;
        const float *c = (f == 0) ? p->t : p->c;
        tile_uv(tile, &u0, &u1, &v0, &v1);
        for (int i = 0; i < 4; i++) {
            in[i] = cc[fi[f][i]];
            in[i].u = (i == 1 || i == 2) ? u1 : u0;
            in[i].v = (i >= 2) ? v1 : v0;
        }
        emit_cam(in, pack_lit(c[0], c[1], c[2], SHADE[f]), 1.0f);
    }
}

static const prt_t P_LEGL = { -0.125f, 0.70f, 0, 0.12f, 0.35f, 0.12f, -0.35f, { 0.25f, 0.28f, 0.62f }, { 0.25f, 0.28f, 0.62f }, 15 };
static const prt_t P_LEGR = {  0.125f, 0.70f, 0, 0.12f, 0.35f, 0.12f, -0.35f, { 0.25f, 0.28f, 0.62f }, { 0.25f, 0.28f, 0.62f }, 15 };
static const prt_t P_BODY = { 0, 1.00f, 0, 0.25f, 0.30f, 0.13f, 0, { 0.10f, 0.65f, 0.70f }, { 0.10f, 0.65f, 0.70f }, 15 };
static const prt_t P_ARML = { -0.37f, 1.28f, 0, 0.10f, 0.28f, 0.10f, -0.28f, { 0.10f, 0.65f, 0.70f }, { 0.93f, 0.74f, 0.58f }, 15 };
static const prt_t P_ARMR = {  0.37f, 1.28f, 0, 0.10f, 0.28f, 0.10f, -0.28f, { 0.10f, 0.65f, 0.70f }, { 0.93f, 0.74f, 0.58f }, 15 };
static const prt_t P_HEAD = { 0, 1.525f, 0, 0.225f, 0.225f, 0.225f, 0, { 0.93f, 0.74f, 0.58f }, { 0.35f, 0.23f, 0.12f }, 13 };

static const prt_t Q_BODY = { 0, 0.55f, 0, 0.28f, 0.22f, 0.45f, 0, { 0.95f, 0.65f, 0.70f }, { 0.95f, 0.65f, 0.70f }, 15 };
static const prt_t Q_HEAD = { 0, 0.62f, 0.50f, 0.20f, 0.20f, 0.20f, 0, { 0.95f, 0.68f, 0.72f }, { 0.95f, 0.68f, 0.72f }, 13 };
static const prt_t Q_LEG[4] = {
    { -0.17f, 0.33f,  0.30f, 0.09f, 0.165f, 0.09f, -0.165f, { 0.85f, 0.55f, 0.60f }, { 0.85f, 0.55f, 0.60f }, 15 },
    {  0.17f, 0.33f,  0.30f, 0.09f, 0.165f, 0.09f, -0.165f, { 0.85f, 0.55f, 0.60f }, { 0.85f, 0.55f, 0.60f }, 15 },
    { -0.17f, 0.33f, -0.30f, 0.09f, 0.165f, 0.09f, -0.165f, { 0.85f, 0.55f, 0.60f }, { 0.85f, 0.55f, 0.60f }, 15 },
    {  0.17f, 0.33f, -0.30f, 0.09f, 0.165f, 0.09f, -0.165f, { 0.85f, 0.55f, 0.60f }, { 0.85f, 0.55f, 0.60f }, 15 }
};

static void draw_player(float x, float y, float z, float yawm, float walk, float amp, float act) {
    float sw = sinf(walk) * 0.8f * amp;
    float armr = (act > 0) ? (-1.3f + sinf(act * 28.0f) * 0.45f) : -sw;
    model_begin(x, y, z, yawm);
    draw_part(&P_LEGL, sw);
    draw_part(&P_LEGR, -sw);
    draw_part(&P_BODY, 0);
    draw_part(&P_ARML, sw);
    draw_part(&P_ARMR, armr);
    draw_part(&P_HEAD, 0);
}

typedef struct { float x, y, z, vy, yaw, t, walk; int go, ground; } pig_t;
static pig_t pigs[NPIG];

static void draw_pig(const pig_t *p) {
    float sw = p->go ? sinf(p->walk) * 0.7f : 0.0f;
    model_begin(p->x, p->y, p->z, p->yaw);
    draw_part(&Q_BODY, 0);
    draw_part(&Q_HEAD, 0);
    draw_part(&Q_LEG[0], sw);
    draw_part(&Q_LEG[1], -sw);
    draw_part(&Q_LEG[2], -sw);
    draw_part(&Q_LEG[3], sw);
}

/* ---------------- HUD ---------------- */
static void render_hotbar(int sel) {
    for (int i = 0; i < 8; i++) {
        float sx = 144.0f + i * 44.0f, y0 = 412.0f;
        if (i == sel)
            hud_quad(sx - 4, y0 - 4, sx + 44, y0 + 44, 15, PVR_PACK_COLOR(1.0f, 1.0f, 0.85f, 0.3f), 99.0f);
        hud_quad(sx, y0, sx + 40, y0 + 40, 15, PVR_PACK_COLOR(1.0f, 0.15f, 0.15f, 0.15f), 100.0f);
        hud_quad(sx + 4, y0 + 4, sx + 36, y0 + 36, tile_of(hotbar[i], 2), PVR_PACK_COLOR(1.0f, 1.0f, 1.0f, 1.0f), 101.0f);
    }
}

static const int DIGS[10] = { 075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717 };

static void draw_num(int v, float x, float y, float sc) {
    char buf[8];
    int n = 0;
    if (v <= 0) buf[n++] = 0;
    else while (v > 0 && n < 7) { buf[n++] = (char)(v % 10); v /= 10; }
    for (int k = n - 1; k >= 0; k--) {
        int d = DIGS[(int)buf[k]];
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 3; c++)
                if ((d >> ((4 - r) * 3 + (2 - c))) & 1)
                    hud_quad(x + c * sc, y + r * sc, x + c * sc + sc, y + r * sc + sc, 15,
                             PVR_PACK_COLOR(1.0f, 1.0f, 1.0f, 0.3f), 102.0f);
        x += 4 * sc;
    }
}

/* ---------------- Fisica e interaccion ---------------- */
static int hit(float x, float y, float z, float pw, float ph) {
    int x0 = (int)floorf(x - pw), x1 = (int)floorf(x + pw);
    int y0 = (int)floorf(y), y1 = (int)floorf(y + ph);
    int z0 = (int)floorf(z - pw), z1 = (int)floorf(z + pw);
    for (int a = x0; a <= x1; a++)
        for (int b = y0; b <= y1; b++)
            for (int c = z0; c <= z1; c++)
                if (solid(getb(a, b, c))) return 1;
    return 0;
}

static int raycast(float ox_, float oy_, float oz_, float dx, float dy, float dz) {
    int lx = (int)floorf(ox_), ly = (int)floorf(oy_), lz = (int)floorf(oz_);
    for (float t = 0.05f; t < 6.0f; t += 0.04f) {
        int cx = (int)floorf(ox_ + dx * t), cy = (int)floorf(oy_ + dy * t), cz = (int)floorf(oz_ + dz * t);
        if (cx == lx && cy == ly && cz == lz) continue;
        if (cx < 0 || cz < 0 || cx >= WX || cz >= WZ || cy < 0 || cy >= WY) return 0;
        if (solid(world[cx][cz][cy])) {
            tgt[0] = cx; tgt[1] = cy; tgt[2] = cz;
            prv[0] = lx; prv[1] = ly; prv[2] = lz;
            return 1;
        }
        lx = cx; ly = cy; lz = cz;
    }
    return 0;
}

static void spawn_pigs(void) {
    for (int i = 0; i < NPIG; i++) {
        pig_t *p = &pigs[i];
        memset(p, 0, sizeof(*p));
        p->x = px; p->z = pz; p->y = -50.0f;      /* por defecto: fuera de juego */
        for (int k = 0; k < 60; k++) {
            int x = (int)px + (rand() % 61) - 30, z = (int)pz + (rand() % 61) - 30;
            if (x < 2 || z < 2 || x >= WX - 2 || z >= WZ - 2) continue;
            int t = ctop[x][z];
            if (world[x][z][t] == GRASS || world[x][z][t] == SNOW) {
                p->x = x + 0.5f; p->z = z + 0.5f; p->y = t + 1.01f;
                p->yaw = (rand() % 628) / 100.0f; p->t = 1.0f;
                break;
            }
        }
    }
}

static void pigs_update(float dt) {
    for (int i = 0; i < NPIG; i++) {
        pig_t *p = &pigs[i];
        float dx = p->x - px, dz = p->z - pz;
        if (p->y < -10.0f || dx * dx + dz * dz > 1600.0f) continue;
        p->t -= dt;
        if (p->t < 0) {
            p->t = 1.5f + (rand() % 300) / 100.0f;
            p->go = (rand() % 10) < 7;
            p->yaw += ((rand() % 628) / 100.0f) - 3.14f;
        }
        float spd = p->go ? 1.2f : 0.0f;
        float nx = p->x + sinf(p->yaw) * spd * dt;
        if (!hit(nx, p->y, p->z, 0.3f, 0.85f)) p->x = nx;
        else if (p->ground && p->go) p->vy = 7.0f;
        float nz = p->z + cosf(p->yaw) * spd * dt;
        if (!hit(p->x, p->y, nz, 0.3f, 0.85f)) p->z = nz;
        else if (p->ground && p->go) p->vy = 7.0f;
        if (p->go) p->walk += dt * 9.0f;

        p->vy -= 26.0f * dt;
        if (p->vy < -20.0f) p->vy = -20.0f;
        if (getb((int)floorf(p->x), (int)floorf(p->y + 0.3f), (int)floorf(p->z)) == WATER) p->vy = 1.5f;
        float ny = p->y + p->vy * dt;
        p->ground = 0;
        if (!hit(p->x, ny, p->z, 0.3f, 0.85f)) p->y = ny;
        else {
            if (p->vy < 0) {
                float sy2 = floorf(ny) + 1.001f;
                if (!hit(p->x, sy2, p->z, 0.3f, 0.85f)) p->y = sy2;
                p->ground = 1;
            }
            p->vy = 0;
        }
    }
}

/* ---------------- Main ---------------- */
int main(void) {
    pvr_poly_cxt_t cxt;
    int seed = 1, sel = 0, fly = 0, ground = 0, third = 1;
    int lt_old = 0, rt_old = 0;
    float cd = 0.0f, dayp = 0.2f, charYaw = 0.0f, walkT = 0.0f, walkAmp = 0.0f, act = 0.0f;
    float camdist = 4.0f;
    int fps = 0, frames = 0;
    float fpsT = 0.0f;
    uint32_t old = 0;

    pvr_init_defaults();
    pvr_set_bg_color(0.62f, 0.78f, 0.95f);
#if USE_FOG
    pvr_fog_table_color(1.0f, 0.62f, 0.78f, 0.95f);
    pvr_fog_table_linear(7.0f, (float)VIEW_R - 1.5f);
#endif

    build_texture();

    pvr_poly_cxt_txr(&cxt, PVR_LIST_OP_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED,
                     128, 32, tex, PVR_FILTER_NEAREST);
    cxt.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&hdr_sky, &cxt);            /* sin niebla */
#if USE_FOG
    cxt.gen.fog_type = PVR_FOG_TABLE;
#endif
    pvr_poly_compile(&hdr_op, &cxt);

    pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED,
                     128, 32, tex, PVR_FILTER_NEAREST);
    cxt.gen.culling = PVR_CULLING_NONE;
#if USE_FOG
    cxt.gen.fog_type = PVR_FOG_TABLE;
#endif
    pvr_poly_compile(&hdr_tr, &cxt);

    generate(seed);
    find_spawn();
    spawn_pigs();

    uint64_t last = timer_ms_gettime64();

    for (;;) {
        uint64_t now = timer_ms_gettime64();
        float dt = (float)(now - last) * 0.001f;
        last = now;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.033f) dt = 0.033f;

        float mvx = 0, mvz = 0;
        int jump = 0, breaking = 0, placing = 0;

        maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : NULL;
        if (s) {
            uint32_t bt = s->buttons, ed = bt & ~old;
            old = bt;
            if (bt & CONT_DPAD_LEFT)  yaw -= 2.2f * dt;
            if (bt & CONT_DPAD_RIGHT) yaw += 2.2f * dt;
            if (bt & CONT_DPAD_UP)    pitch += 1.6f * dt;
            if (bt & CONT_DPAD_DOWN)  pitch -= 1.6f * dt;
            if (pitch > 1.45f) pitch = 1.45f;
            if (pitch < -1.45f) pitch = -1.45f;

            int jx = s->joyx, jy = s->joyy;
            if (abs(jx) < 14) jx = 0;
            if (abs(jy) < 14) jy = 0;
            mvx = jx / 128.0f;
            mvz = -jy / 128.0f;

            jump = (bt & CONT_A) != 0;
            breaking = (bt & CONT_X) != 0;
            placing = (bt & CONT_B) != 0;
            if (ed & CONT_Y) third ^= 1;

            int lt = s->ltrig > 128, rt = s->rtrig > 128;
            if (ed & CONT_START) {
                if (lt && rt) { generate(seed += 13); find_spawn(); spawn_pigs(); }
                else fly ^= 1;
            } else {
                if (rt && !rt_old) sel = (sel + 1) & 7;
                if (lt && !lt_old) sel = (sel + 7) & 7;
            }
            lt_old = lt; rt_old = rt;
        }

        cyw = cosf(yaw); syw = sinf(yaw);
        cp = cosf(pitch); sp = sinf(pitch);

        /* dia y noche */
        dayp += dt / DAY_LEN;
        if (dayp >= 1.0f) dayp -= 1.0f;
        {
            float sa = sinf(dayp * 2.0f * PI_F);
            light = clampf(0.5f + sa * 1.1f, 0.2f, 1.0f);
            float k = (light - 0.2f) / 0.8f;
            float sr = 0.03f + 0.59f * k, sg = 0.04f + 0.74f * k, sb = 0.12f + 0.83f * k;
            pvr_set_bg_color(sr, sg, sb);
#if USE_FOG
            pvr_fog_table_color(1.0f, sr, sg, sb);
#endif
            for (int i = 0; i < 6; i++) facecol[i] = pack_lit(1.0f, 1.0f, 1.0f, SHADE[i]);
        }

        /* movimiento (relativo a la camara) */
        float len = sqrtf(mvx * mvx + mvz * mvz);
        if (len > 1.0f) { mvx /= len; mvz /= len; len = 1.0f; }
        int inwater = getb((int)floorf(px), (int)floorf(py + 0.4f), (int)floorf(pz)) == WATER;
        float speed = fly ? 9.0f : (inwater ? 2.6f : 4.3f);
        float vxw = (syw * mvz + cyw * mvx) * speed;
        float vzw = (cyw * mvz - syw * mvx) * speed;

        if (fly) {
            vy = mvz * sp * speed + (jump ? 6.0f : 0.0f);
        } else if (inwater) {
            vy -= 6.0f * dt;
            vy *= (1.0f - 3.0f * dt);
            if (jump) vy = 3.2f;
        } else {
            vy -= 26.0f * dt;
            if (vy < -20.0f) vy = -20.0f;
            if (jump && ground) vy = 8.6f;
        }

        float nx = px + vxw * dt;
        if (!hit(nx, py, pz, PW, PH)) px = nx;
        float nz = pz + vzw * dt;
        if (!hit(px, py, nz, PW, PH)) pz = nz;
        float ny = py + vy * dt;
        ground = 0;
        if (!hit(px, ny, pz, PW, PH)) {
            py = ny;
        } else {
            if (vy < 0) {
                float sy2 = floorf(ny) + 1.001f;
                if (!hit(px, sy2, pz, PW, PH)) py = sy2;
                ground = 1;
            }
            vy = 0;
        }

        /* animacion del personaje */
        if (len > 0.05f) {
            float target = atan2f(vxw, vzw), diff = target - charYaw;
            while (diff > PI_F) diff -= 2.0f * PI_F;
            while (diff < -PI_F) diff += 2.0f * PI_F;
            charYaw += diff * clampf(dt * 12.0f, 0.0f, 1.0f);
            walkT += dt * 9.0f * len;
        }
        walkAmp += ((len > 0.05f ? len : 0.0f) - walkAmp) * clampf(dt * 8.0f, 0.0f, 1.0f);
        if (act > 0) act -= dt;

        /* apuntar / romper / poner (desde los ojos del jugador) */
        float peyex = px, peyey = py + EYE, peyez = pz;
        float lkx = syw * cp, lky = sp, lkz = cyw * cp;
        int has = raycast(peyex, peyey, peyez, lkx, lky, lkz);
        if (cd > 0) cd -= dt;
        if (has && cd <= 0) {
            if (breaking && tgt[1] > 0) {
                setb(tgt[0], tgt[1], tgt[2], AIR);
                cd = 0.22f; act = 0.25f;
            } else if (placing) {
                int bx = prv[0], by = prv[1], bz = prv[2];
                int overlap = (px - PW < bx + 1 && px + PW > bx &&
                               py < by + 1 && py + PH > by &&
                               pz - PW < bz + 1 && pz + PW > bz);
                if (!overlap) { setb(bx, by, bz, hotbar[sel]); cd = 0.22f; act = 0.25f; }
            }
        }

        pigs_update(dt);

        /* camara */
        if (third) {
            float d = camdist;
            for (float t = 0.3f; t <= camdist; t += 0.15f) {
                int cx = (int)floorf(peyex - lkx * t), cy = (int)floorf(peyey - lky * t),
                    cz = (int)floorf(peyez - lkz * t);
                if (solid(getb(cx, cy, cz))) { d = t - 0.35f; break; }
            }
            if (d < 0.3f) d = 0.3f;
            ex = peyex - lkx * d; ey = peyey - lky * d; ez = peyez - lkz * d;
        } else {
            ex = peyex; ey = peyey; ez = peyez;
        }

        /* dibujar */
        pvr_wait_ready();
        pvr_scene_begin();

        pvr_list_begin(PVR_LIST_OP_POLY);
        pvr_prim(&hdr_sky, sizeof(hdr_sky));
        render_sky(dayp);
        pvr_prim(&hdr_op, sizeof(hdr_op));
        render_world();
        for (int i = 0; i < NPIG; i++) {
            float dx = pigs[i].x - ex, dz = pigs[i].z - ez;
            if (pigs[i].y > -10.0f && dx * dx + dz * dz < (float)((VIEW_R - 2) * (VIEW_R - 2)))
                draw_pig(&pigs[i]);
        }
        if (third) draw_player(px, py, pz, charYaw, walkT, walkAmp, act);
        render_hotbar(sel);
#if SHOW_FPS
        draw_num(fps, 36.0f, 34.0f, 3.0f);
#endif
        pvr_list_finish();

        pvr_list_begin(PVR_LIST_TR_POLY);
        pvr_prim(&hdr_tr, sizeof(hdr_tr));
        {
            uint32_t wc = PVR_PACK_COLOR(0.7f, light, light, light);
            for (int i = 0; i < nwater; i++)
                for (int d = 0; d < 6; d++)
                    if (wl[i].m & (1 << d)) cube_face(wl[i].x, wl[i].y, wl[i].z, d, 5, wc, 1.0f);
        }
        if (has) {
            uint32_t hc = PVR_PACK_COLOR(0.28f, 1.0f, 1.0f, 1.0f);
            for (int d = 0; d < 6; d++) cube_face(tgt[0], tgt[1], tgt[2], d, 15, hc, 1.004f);
        }
        {
            uint32_t cc = PVR_PACK_COLOR(0.8f, 1.0f, 1.0f, 1.0f);
            hud_quad(312, 239, 328, 241, 15, cc, 100.0f);
            hud_quad(319, 232, 321, 248, 15, cc, 100.0f);
        }
        pvr_list_finish();

        pvr_scene_finish();

        /* contador de FPS */
        frames++;
        fpsT += dt;
        if (fpsT >= 1.0f) { fps = frames; frames = 0; fpsT -= 1.0f; }
    }
    return 0;
}
