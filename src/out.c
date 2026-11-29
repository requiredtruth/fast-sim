// the sound card, without miniaudio: the mixer in audio.c fills 44.1 kHz stereo float blocks, this just plays them
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#define FR 1024
typedef void (*fill_fn)(float *out, unsigned frames);
static fill_fn fill;

#if defined(PLATFORM_WEB)
// the browser pulls blocks through a ScriptProcessor; it starts on the first tap or key
#include <emscripten.h>
static float wbuf[8192 * 2];
EMSCRIPTEN_KEEPALIVE float *web_audio_pull(int frames)
{
    if (frames > 8192) frames = 8192;
    if (fill) fill(wbuf, (unsigned)frames);
    return wbuf;
}
EM_JS(int, web_audio_start, (void), {
    var AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return 0;
    var ctx;
    try { ctx = new AC({ sampleRate: 44100 }); } catch (e) { ctx = new AC(); }
    var node = ctx.createScriptProcessor(2048, 0, 2);
    var rate = ctx.sampleRate, step = 44100 / rate;
    node.onaudioprocess = function (ev) {
        var L = ev.outputBuffer.getChannelData(0), R = ev.outputBuffer.getChannelData(1), n = L.length;
        var need = Math.ceil(n * step) + 1;
        var p = Module._web_audio_pull(need) >> 2, h = HEAPF32;
        for (var i = 0; i < n; i++) {
            var t = i * step, k = t | 0, f = t - k;
            L[i] = h[p + k * 2] * (1 - f) + h[p + k * 2 + 2] * f;
            R[i] = h[p + k * 2 + 1] * (1 - f) + h[p + k * 2 + 3] * f;
        }
    };
    node.connect(ctx.destination);
    var resume = function () { if (ctx.state !== 'running') ctx.resume(); };
    ['pointerdown', 'touchstart', 'keydown', 'mousedown'].forEach(function (e) { window.addEventListener(e, resume, { passive: true }); });
    Module.audioCtx = ctx;
    return 1;
});
int out_open(fill_fn f)
{
    fill = f;
    return web_audio_start();
}
#elif defined(__ANDROID__)
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <stdatomic.h>
#include <pthread.h>
static atomic_bool reopening;
static aaudio_data_callback_result_t acb(AAudioStream *s, void *u, void *data, int32_t frames)
{
    if(fill&&frames>0)fill((float *)data,(unsigned)frames);
    else if(frames>0)memset(data,0,(size_t)frames*2*sizeof(float));
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
static AAudioStream *astream;
static void aerr(AAudioStream *s, void *u, aaudio_result_t e);
static int aopen(void)
{
    AAudioStreamBuilder *b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return 0;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(b, 2);
    AAudioStreamBuilder_setSampleRate(b, 44100);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_NONE);
    AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setDataCallback(b, acb, NULL);
    AAudioStreamBuilder_setErrorCallback(b, aerr, NULL);
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &astream);
    AAudioStreamBuilder_delete(b);
    if(r!=AAUDIO_OK){__android_log_print(ANDROID_LOG_WARN,"LongRoad","AAudio open failed: %d",r);astream=NULL;return 0;}
    if(AAudioStream_getFormat(astream)!=AAUDIO_FORMAT_PCM_FLOAT||AAudioStream_getChannelCount(astream)!=2){AAudioStream_close(astream);astream=NULL;return 0;}
    int32_t burst=AAudioStream_getFramesPerBurst(astream),cap=AAudioStream_getBufferCapacityInFrames(astream);
    if(burst>0&&cap>0){int32_t wanted=burst*6;if(wanted>cap)wanted=cap;AAudioStream_setBufferSizeInFrames(astream,wanted);}
    r=AAudioStream_requestStart(astream);if(r!=AAUDIO_OK){AAudioStream_close(astream);astream=NULL;return 0;}
    __android_log_print(ANDROID_LOG_INFO,"LongRoad","AAudio started: %d Hz",AAudioStream_getSampleRate(astream));return 1;
}
static void *areopen(void *u) { AAudioStream *old=u;if(astream==old){astream=NULL;AAudioStream_close(old);aopen();}atomic_store(&reopening,false);return NULL; }
static void aerr(AAudioStream *s, void *u, aaudio_result_t e)
{
    // headphones pulled or the device changed: reopen from another thread, as AAudio asks
    pthread_t t;
    if(e==AAUDIO_ERROR_DISCONNECTED&&!atomic_exchange(&reopening,true)){if(pthread_create(&t,NULL,areopen,s)==0)pthread_detach(t);else atomic_store(&reopening,false);}
}
int out_open(fill_fn f)
{
    fill = f;
    return aopen();
}
#elif defined(_WIN32)
#include <windows.h>
#define NB 4
static short pcm[NB][FR * 2];
static WAVEHDR hdr[NB];
static HWAVEOUT wo;

static void mix(WAVEHDR *h)
{
    float f[FR * 2];
    short *s = (short *)h->lpData;
    fill(f, FR);
    for (int i = 0; i < FR * 2; i++) s[i] = f[i] > 1 ? 32767 : f[i] < -1 ? -32767 : (short)(f[i] * 32767);
}

static void CALLBACK done(HWAVEOUT h, UINT msg, DWORD_PTR inst, DWORD_PTR a, DWORD_PTR b)
{
    if (msg != WOM_DONE) return;
    mix((WAVEHDR *)a);
    waveOutWrite(h, (WAVEHDR *)a, sizeof(WAVEHDR));
}

int out_open(fill_fn f)
{
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 };
    fill = f;
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, (DWORD_PTR)done, 0, CALLBACK_FUNCTION)) return 0;
    for (int i = 0; i < NB; i++) {
        hdr[i].lpData = (char *)pcm[i];
        hdr[i].dwBufferLength = sizeof pcm[i];
        waveOutPrepareHeader(wo, &hdr[i], sizeof hdr[i]);
        mix(&hdr[i]);
        waveOutWrite(wo, &hdr[i], sizeof hdr[i]);
    }
    return 1;
}
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>

static void cb(void *u, AudioQueueRef q, AudioQueueBufferRef b)
{
    fill(b->mAudioData, FR);
    b->mAudioDataByteSize = FR * 8;
    AudioQueueEnqueueBuffer(q, b, 0, NULL);
}

int out_open(fill_fn f)
{
    AudioStreamBasicDescription d = { 44100, kAudioFormatLinearPCM, kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked, 8, 1, 8, 2, 32, 0 };
    AudioQueueRef q;
    fill = f;
    if (AudioQueueNewOutput(&d, cb, NULL, NULL, NULL, 0, &q)) return 0;
    for (int i = 0; i < 4; i++) {
        AudioQueueBufferRef b;
        AudioQueueAllocateBuffer(q, FR * 8, &b);
        cb(NULL, q, b);
    }
    return !AudioQueueStart(q, NULL);
}
#else
#include <dlfcn.h>
#include <pthread.h>

static int (*snd_open)(void **, const char *, int, int);
static int (*snd_params)(void *, int, int, unsigned, unsigned, int, unsigned);
static long (*snd_writei)(void *, const void *, unsigned long);
static int (*snd_recover)(void *, int, int);
static void *pcm;

static void *run(void *u)
{
    float f[FR * 2];
    short s[FR * 2];
    for (;;) {
        fill(f, FR);
        for (int i = 0; i < FR * 2; i++) s[i] = f[i] > 1 ? 32767 : f[i] < -1 ? -32767 : (short)(f[i] * 32767);
        long n = snd_writei(pcm, s, FR);
        if (n < 0) snd_recover(pcm, (int)n, 1);
    }
    return NULL;
}

int out_open(fill_fn f)
{
    void *lib = dlopen("libasound.so.2", RTLD_LAZY);
    pthread_t t;
    fill = f;
    if (!lib) return 0;
    snd_open = dlsym(lib, "snd_pcm_open");
    snd_params = dlsym(lib, "snd_pcm_set_params");
    snd_writei = dlsym(lib, "snd_pcm_writei");
    snd_recover = dlsym(lib, "snd_pcm_recover");
    if (!snd_open || !snd_params || !snd_writei || !snd_recover) return 0;
    // format 2 is S16_LE, access 3 is interleaved
    if (snd_open(&pcm, "default", 0, 0) || snd_params(pcm, 2, 3, 2, 44100, 1, 100000)) return 0;
    return !pthread_create(&t, NULL, run, NULL);
}
#endif
