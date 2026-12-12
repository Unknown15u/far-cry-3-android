// From the repository root on Linux:
// cc -O2 -ffunction-sections -fdata-sections -Iruntime/include -Iruntime/src -Ithird_party/pcrecomp/runtime/recomp32 tests/xaudio_routes.c -Wl,--gc-sections -lm -pthread -o /tmp/routes && /tmp/routes
#include "fc3_xaudio2.c"
#include <assert.h>

ptrdiff_t g_mem_base;
void tm_log(int level, const char *fmt, ...) { abort(); }

static void route(xa_voice_t *v, int index, xa_voice_t *dst, const float *matrix) {
    xa_send_t *sd = &v->sends[index];
    v->n_sends = index + 1;
    sd->dest_obj = dst->obj_va;
    sd->dst_ch = 0;
    init_default_matrix(sd, v->channels);
    if (matrix) {
        g_mem_base = (ptrdiff_t)matrix - 4;
        set_send_matrix(sd, v->channels, dst->channels, 4);
    }
}

static void check(xa_voice_t *s, float l, float r) {
    reset_gains_locked();
    voice_gains_locked(s, 0);
    assert(fabsf(s->left[0] - l) < 1e-5f);
    assert(fabsf(s->right[0] - r) < 1e-5f);
}

int main(void) {
    xa_voice_t *m = alloc_voice(3), *b = alloc_voice(2), *s = alloc_voice(1);
    g_master_obj = m->obj_va = 1;
    b->obj_va = 2;
    b->channels = s->channels = 1;
    route(s, 0, b, NULL);
    route(b, 0, m, (float[]){0, 1});
    check(s, 0, 1);
    route(b, 0, m, (float[]){-0.5f, 0.25f});
    check(s, -0.5f, 0.25f);
    m->channels = 6;
    route(b, 0, m, (float[]){0,0,1,0,0,0});
    check(s, 0.7071f, 0.7071f);
    m->ch_vol[2] = 0;
    check(s, 0, 0);
    m->ch_vol[2] = 1;
    b->channels = 6;
    float identity[36] = {0};
    for (int i = 0; i < 6; i++) identity[7*i] = 1;
    route(b, 0, m, identity);
    route(s, 0, b, (float[]){0,0,0,0,1,0});
    check(s, 0.7071f, 0);
    b->ch_vol[4] = 0.5f;
    route(s, 1, m, (float[]){0,0.25f,0,0,0,0});
    check(s, 0.35355f, 0.25f);
    b->volume = 0;
    check(s, 0, 0.25f);
    apply_send_list_locked(s, 0);
    check(s, 1, 1);
    int16_t samples[] = {-16384, 8192};
    assert(xa_read_sample(s, (uint8_t *)samples, sizeof samples, 0, 0) == -0.5f);
    assert(xa_read_sample(s, (uint8_t *)samples, sizeof samples, 1, 0) == 0.25f);
    s->channels = 2;
    apply_send_list_locked(s, 0);
    check(s, 1, 0);
    assert(s->left[1] == 0 && s->right[1] == 1);
    assert(xa_read_sample(s, (uint8_t *)samples, sizeof samples, 0, 1) == 0.25f);
    s->channels = 6;
    apply_send_list_locked(s, 0);
    check(s, 1, 0);
    assert(s->left[2] == 0.7071f && s->right[2] == 0.7071f);
    assert(s->left[5] == 0 && s->right[5] == 0.7071f);
    puts("PASS mono/stereo PCM16, pan, signed sends, 5.1 center, mute, surround, parallel sends, default routing");
}
