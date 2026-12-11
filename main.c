/* Demo base Dreamcast: terreno de bloques con camara orbital */
#include <kos.h>
#include <math.h>
#define N 24

static int hgt[N][N];
static pvr_poly_hdr_t hdr;
static float yaw = 0.7f, dist = 30.0f, cs, sn;

static void quad(float p[4][3], float r, float g, float b, float shade) {
    pvr_vertex_t v[4];
    for (int i = 0; i < 4; i++) {
        float x = p[i][0] - N / 2, y = p[i][1] - 3, z = p[i][2] - N / 2;
        float rx = x * cs - z * sn, rz = x * sn + z * cs;
        float vy = y * 0.82f + rz * 0.57f;            /* inclinacion de 35 grados */
        float vz = rz * 0.82f - y * 0.57f + dist;
        if (vz < 1.0f) return;
        float inv = 1.0f / vz;
        float fog = (vz - dist) / 28.0f;              /* niebla hacia el cielo */
        fog = fog < 0 ? 0 : fog > 0.8f ? 0.8f : fog;
        v[i].flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
        v[i].x = 320 + rx * 520 * inv;
        v[i].y = 240 - vy * 520 * inv;
        v[i].z = inv;
        v[i].u = v[i].v = 0;
        v[i].argb = PVR_PACK_COLOR(1.0f, r * shade * (1 - fog) + 0.6f * fog,
                                   g * shade * (1 - fog) + 0.75f * fog, b * shade * (1 - fog) + 0.95f * fog);
        v[i].oargb = 0;
    }
    for (int i = 0; i < 4; i++) pvr_prim(&v[i], sizeof(v[i]));
}

static void side(float x0, float z0, float x1, float z1, float top, float low, float shade) {
    if (low >= top) return;
    float p[4][3] = {{x0, top, z0}, {x1, top, z1}, {x0, low, z0}, {x1, low, z1}};
    quad(p, 0.55f, 0.38f, 0.22f, shade);
}

static void terrain(void) {
    for (int x = 0; x < N; x++) for (int z = 0; z < N; z++) {
        int h = hgt[x][z];
        float t = h < 2 ? 1 : h, c = ((x + z) & 1) ? 1.0f : 0.92f;
        float p[4][3] = {{x, t, z + 1}, {x + 1, t, z + 1}, {x, t, z}, {x + 1, t, z}};
        if (h < 2) quad(p, 0.2f, 0.45f, 0.9f, c);
        else if (h == 2) quad(p, 0.9f, 0.82f, 0.55f, c);
        else quad(p, 0.35f, 0.72f, 0.25f, c);
        side(x, z, x + 1, z, t, z ? hgt[x][z - 1] : 0, 0.8f);
        side(x, z + 1, x + 1, z + 1, t, z < N - 1 ? hgt[x][z + 1] : 0, 0.8f);
        side(x, z, x, z + 1, t, x ? hgt[x - 1][z] : 0, 0.65f);
        side(x + 1, z, x + 1, z + 1, t, x < N - 1 ? hgt[x + 1][z] : 0, 0.65f);
    }
}

static void generate(float seed) {
    for (int x = 0; x < N; x++) for (int z = 0; z < N; z++) {
        int h = (int)(3.5f + 2.0f * sinf(x * 0.35f + seed) + 2.0f * cosf(z * 0.28f + seed * 1.7f));
        hgt[x][z] = h < 1 ? 1 : h;
    }
}

int main(void) {
    pvr_poly_cxt_t cxt;
    float seed = 1.0f;
    uint32_t old = 0;
    pvr_init_defaults();
    pvr_set_bg_color(0.6f, 0.75f, 0.95f);
    pvr_poly_cxt_col(&cxt, PVR_LIST_OP_POLY);
    cxt.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&hdr, &cxt);
    generate(seed);

    for (;;) {
        maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
        cont_state_t *s = dev ? (cont_state_t *)maple_dev_status(dev) : NULL;
        if (s) {
            if (s->buttons & CONT_DPAD_LEFT) yaw -= 0.03f;
            if (s->buttons & CONT_DPAD_RIGHT) yaw += 0.03f;
            if ((s->buttons & CONT_DPAD_UP) && dist > 18) dist -= 0.4f;
            if ((s->buttons & CONT_DPAD_DOWN) && dist < 50) dist += 0.4f;
            if ((s->buttons & ~old) & CONT_A) generate(seed += 1.9f);
            old = s->buttons;
        }
        cs = cosf(yaw);
        sn = sinf(yaw);
        pvr_wait_ready();
        pvr_scene_begin();
        pvr_list_begin(PVR_LIST_OP_POLY);
        pvr_prim(&hdr, sizeof(hdr));
        terrain();
        pvr_list_finish();
        pvr_scene_finish();
    }
    return 0;
}
