// Build like xaudio_routes.c. Run without arguments, with "stale", and with "once".
#define _GNU_SOURCE
#include "tmrt.h"
#include <assert.h>
#undef g_ecx
static uint32_t test_ecx;
#define g_ecx test_ecx
#include "fc3_xaudio2.c"

enum { N=2880, PERIOD=4320, TOTAL=16*PERIOD, CB=65536, VT=CB+4, PCM=VT+8 };
static uint32_t memory[(PCM+N*4)/4];
static float output[TOTAL*2];
static int stale, once, frames, halves;
ptrdiff_t g_mem_base;
void tm_thread_attach_worker(uint32_t size) {}
int tm_parallel_jit_enabled(void) { return 1; }
void tm_machine_lock(void) { abort(); }
void tm_machine_unlock(void) { abort(); }
void tm_log(int level, const char *fmt, ...) {}

static int16_t value(int i, int channel) {
    uint32_t x = (uint32_t)(2*i+channel+1)*2654435761u;
    x ^= x>>15;
    x *= 2246822519u;
    return (int16_t)((int)(x>>17)-16384);
}
static void fill(int start, int length) {
    for (int i=start; i<start+length; ++i) {
        int16_t pair[2]={value(i,0),value(i,1)};
        memcpy(&memory[PCM/4+i%N],pair,4);
    }
}
static int source_index(int i) {
    if (stale) return i%N;
    return once && i/N==5 ? i-N : i;
}
static void verify(void) {
    unsigned repeated=0;
    // Exclude the final interpolated frame that already samples the next loop.
    for (int lap=1;lap<TOTAL/PERIOD;lap++) {
        double delta=0;
        for (int i=2*lap*PERIOD;i<2*((lap+1)*PERIOD-1);i++)
            delta=fmax(delta,fabs(output[i]-output[i-2*PERIOD]));
        if (delta<1e-6) repeated|=1u<<lap;
        if (getenv("FC3_TEST_TRACE"))
            printf("lap=%d max_delta=%.9g\n",lap+1,delta);
    }
    assert(repeated==(stale ? 0xfffeu : once ? 1u<<5 : 0u));
    double err=0, dot=0, a=0, b=0;
    for (int i=0;i<TOTAL;i++) for (int c=0;c<2;c++) {
        int j=i*2/3, k=j+1;
        j=source_index(j); k=source_index(k);
        double t=(i*2%3)/3.0;
        double expected=((1-t)*value(j,c)+t*value(k,c))/32768.;
        double y=output[2*i+c];
        assert(isfinite(y));
        err=fmax(err,fabs(y-expected));
        if (i>=PERIOD) {
            double prev=output[2*(i-PERIOD)+c];
            dot+=prev*y; a+=prev*prev; b+=y*y;
        }
    }
    double r=dot/sqrt(a*b);
    printf("stale=%d once=%d frames=%d max_error=%.9g lag4320=%.9f underruns=%u\n",
           stale,once,frames,err,r,g_ring_underruns);
    assert(err<1e-6 && !g_ring_underruns);
    assert(stale ? r>0.999999 : once ? r>0.05 && r<0.08 : fabs(r)<0.02);
}
// Replace only guest pass callbacks. Refill a consumed half ahead of its next read.
uint32_t tm_call_guest(uint32_t fn, int nargs, ...) {
    assert(fn==CB || fn==CB+4);
    if (fn==CB) return 0;
    assert(g_ring_w-g_ring_r==XA_QUANTUM);
    fc3_xaudio2_mix(output+2*frames,XA_QUANTUM);
    frames+=XA_QUANTUM;
    if (frames==TOTAL) { verify(); exit(0); }
    if (!stale && frames*2/3 >= (halves+1)*(N/2)) {
        if (!once || halves/2!=4) fill(N+halves*(N/2),N/2);
        halves++;
    }
    return 0;
}
int main(int argc,char **argv) {
    stale=argc==2 && !strcmp(argv[1],"stale");
    once=argc==2 && !strcmp(argv[1],"once");
    assert(argc==1 || stale || once);
    g_mem_base=(ptrdiff_t)memory;
    memory[CB/4]=VT; memory[VT/4]=CB; memory[VT/4+1]=CB+4;
    g_eng_cbs[g_eng_cb_n++]=CB;
    xa_voice_t *m=alloc_voice(3), *v=alloc_voice(1);
    g_master_obj=m->obj_va=1;
    m->channels=6;
    v->sample_rate=32000;
    v->playing=v->qn=1;
    v->q[0]=(xa_buf_t){.flags=0x40,.bytes=N*4,.data_va=PCM,.loop_len=N,.loop_count=255};
    v->loops_left=255;
    apply_send_list_locked(v,0);
    fill(0,N);
    g_xa_running=1;
    xa_worker_main(NULL);
    return 1;
}
