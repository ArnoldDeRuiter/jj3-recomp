/* waveOut as the games use it: one buffer that loops for ever, while a timer asks for the position and mixes ahead of it. */
#include "machine.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HANDLE = 0x5A5E0001, WAVERR_BADFORMAT = 32, MMSYSERR_BADDEVICEID = 2, TIME_BYTES = 4, WHDR_PREPARED = 2, WHDR_LOOPS = 4 | 8, WHDR_INQUEUE = 16 };
static uint32_t g_rate, g_block, g_bits, g_channels;
static uint32_t g_ring, g_ring_bytes;        /* guest address; 0 while nothing plays */
static uint64_t g_started, g_played;         /* when, and how many bytes since */
static SDL_AudioDeviceID g_device;
static SDL_AudioSpec g_spec;                 /* what g_device plays */
static FILE *g_file;
static uint64_t g_padded, g_dropped;
enum { CUSHION = 2, CUSHION_MOST = 8 };
static uint32_t g_cushion = CUSHION;         /* sound kept waiting at the card, in sixtieths of a second */

void sound_init(void)
{
    if (g_config.audio_out && !(g_file = fopen(g_config.audio_out, "wb"))) { perror(g_config.audio_out); exit(1); }
}

static uint64_t position(uint64_t now) { return (now - g_started) * g_rate / 1000000u * g_block; }

void sound_run(uint64_t now)
{
    if (!g_ring) return;
    uint64_t want = position(now) - g_played;
    if (want > g_ring_bytes) g_played += want - g_ring_bytes, want = g_ring_bytes;
    /* Slow pictures need more sound waiting; what the queue may hold is limited, so clocks that drift apart never add up. */
    const uint32_t frame = g_rate / 60u * g_block;
    const uint32_t queued = g_device ? SDL_GetQueuedAudioSize(g_device) : 0;
    if (g_device && want && !queued && g_played && want < 10 * frame && g_cushion < CUSHION_MOST) g_cushion++;
    if (g_device && want && !queued) for (uint32_t i = 0; i < g_cushion; i++) {
        static const uint8_t silence[8192];
        SDL_QueueAudio(g_device, silence, g_bits == 8 ? 0 : frame < sizeof silence ? frame : sizeof silence);
        g_padded += frame;
    }
    while (want) {
        const uint32_t at = (uint32_t)(g_played % g_ring_bytes), n = want < g_ring_bytes - at ? (uint32_t)want : g_ring_bytes - at;
        const void *bytes = hle_ptr(g_ring + at);
        if (g_device && queued < (g_cushion + 4) * frame) SDL_QueueAudio(g_device, bytes, n); else if (g_device) g_dropped += n;
        if (g_file && fwrite(bytes, 1, n, g_file) != n) { perror(g_config.audio_out); exit(1); }
        g_played += n, want -= n;
    }
}

static void stop(void)
{
    sound_run(g_now);
    g_ring = 0;
    if (g_device) SDL_ClearQueuedAudio(g_device);
}

void sound_end(void)
{
    if (g_config.verbose && g_device) fprintf(stderr, "sound: %llu bytes of silence added, %llu left out\n", (unsigned long long)g_padded, (unsigned long long)g_dropped);
    if (g_file && fclose(g_file)) { perror(g_config.audio_out); exit(1); }
    g_file = NULL;
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
/* SDL 2.32 opens the sound on the page's thread, then asks the game's own thread, a worker without any, for its rate. */
static void web_rate(void)
{
    const int rate = MAIN_THREAD_EM_ASM_INT({ const c = new AudioContext(); const rate = c.sampleRate; c.close(); return rate; });
    EM_ASM({ Module['SDL2'] = { 'audioContext': { 'sampleRate': $0 } }; }, rate);
}
#else
static void web_rate(void) { }
#endif

static void device_open(const SDL_AudioSpec *spec)
{
    const char *driver = SDL_GetCurrentAudioDriver();
    /* SDL 2.30's PulseAudio driver waits for ever closing a device whose card has stopped, so there it stays open, silent. */
    if (g_device && driver && !strcmp(driver, "pulseaudio")) SDL_ClearQueuedAudio(g_device);
    else if (g_device) SDL_CloseAudioDevice(g_device);
    web_rate();
    SDL_setenv("PULSE_LATENCY_MSEC", "60", 0);      /* else PipeWire drives the card in steps of 3 ms, which can stop a laptop's speaker */
    if ((!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO)) || !(g_device = SDL_OpenAudioDevice(NULL, 0, spec, NULL, 0))) { g_device = 0, fprintf(stderr, "sound: %s\n", SDL_GetError()); return; }
    g_spec = *spec;
    SDL_PauseAudioDevice(g_device, 0);
}

static void s_waveOutOpen(void)              /* (&handle, device, &format, callback, instance, flags) */
{
    const uint32_t format = A32(2), out = A32(0);
    const uint32_t tag = MEM16(format), channels = MEM16(format + 2), rate = MEM32(format + 4), block = MEM16(format + 12), bits = MEM16(format + 14);
    if (tag != 1 || channels < 1 || channels > 2 || (bits != 8 && bits != 16) || block != channels * bits / 8) RET(WAVERR_BADFORMAT, 6);
    if (A32(5) & 1) RET(0, 6);               /* WAVE_FORMAT_QUERY */
    if (A32(5)) hle_fatal("waveOutOpen: flags %x are not known", A32(5));
    g_rate = rate, g_block = block, g_bits = bits, g_channels = channels;
    if (g_config.window) {
        SDL_AudioSpec spec = { .freq = (int)rate, .format = bits == 8 ? AUDIO_U8 : AUDIO_S16LSB, .channels = (uint8_t)channels, .samples = 512 };
        if (!g_device || spec.freq != g_spec.freq || spec.format != g_spec.format || spec.channels != g_spec.channels) device_open(&spec);
    }
    if (g_config.verbose) fprintf(stderr, "sound: %u Hz, %u bits, %u channels\n", rate, bits, channels);
    if (out) MEM32(out) = HANDLE;
    RET(0, 6);
}
static void s_waveOutPrepareHeader(void) { MEM32(A32(1) + 16) |= WHDR_PREPARED; RET(0, 3); }
static void s_waveOutUnprepareHeader(void) { MEM32(A32(1) + 16) &= ~(uint32_t)WHDR_PREPARED; RET(0, 3); }
static void s_waveOutWrite(void)             /* (handle, &header, size) */
{
    const uint32_t header = A32(1), flags = MEM32(header + 16);
    if ((flags & WHDR_LOOPS) != WHDR_LOOPS || MEM32(header + 20) != 0xFFFFFFFFu || g_ring) hle_fatal("waveOutWrite: only one endless loop is known");
    g_ring = MEM32(header), g_ring_bytes = MEM32(header + 4), g_started = g_now, g_played = 0, g_cushion = CUSHION;
    MEM32(header + 16) = flags | WHDR_INQUEUE;
    if (g_config.verbose) fprintf(stderr, "sound: waveOutWrite at %llu, %u bytes\n", (unsigned long long)g_now, g_ring_bytes);
    RET(0, 3);
}
static void s_waveOutGetPosition(void)       /* (handle, &time, size) */
{
    const uint32_t time = A32(1);
    if (MEM32(time) != TIME_BYTES) MEM32(time) = TIME_BYTES;
    MEM32(time + 4) = g_ring ? (uint32_t)position(g_now) : 0;
    RET(0, 3);
}
static void s_waveOutReset(void) { stop(); RET(0, 1); }
static void s_waveOutClose(void) { stop(); RET(0, 1); }
static void s_waveOutGetDevCapsA(void)       /* (device, &caps, size): a stereo 16-bit card with volume */
{
    const uint32_t caps = A32(1), size = A32(2);
    uint8_t c[52] = { 1, 0, 1, 0, 0, 4, 0, 0, 'W', 'a', 'v', 'e', 'O', 'u', 't' };
    c[40] = 0xFF, c[41] = 0x0F, c[44] = 2, c[48] = 0x2C;
    if (A32(0) && A32(0) != 0xFFFFFFFFu) RET(MMSYSERR_BADDEVICEID, 3);
    memcpy(hle_ptr(caps), c, size < sizeof c ? size : sizeof c);
    RET(0, 3);
}
/* Without DirectSound the games use waveOut, which is all the sound they need. */
static void s_DirectSoundCreate(void) { RET(0x88780078u, 3); }

#define SHIM(name) { #name, s_##name }
const win32hle_shim sound_shims[] = { SHIM(waveOutOpen), SHIM(waveOutPrepareHeader), SHIM(waveOutUnprepareHeader), SHIM(waveOutWrite),
        SHIM(waveOutGetPosition), SHIM(waveOutReset), SHIM(waveOutClose), SHIM(waveOutGetDevCapsA), SHIM(DirectSoundCreate), { 0, 0 } };
