// SteamOS supplies libsndfile and the PulseAudio simple API (PipeWire).
// Load them on demand so apps still run without an audio device or libraries.
// ABI: libsndfile.github.io/libsndfile/api.html and PulseAudio's simple.h.
#include "include/ftspace_audio.h"
#include <dlfcn.h>
#include <stdlib.h>

struct info { int64_t frames; int rate, channels, format, sections, seekable; };

int16_t *fta_read(const char *path, int *rate, int *channels, int *frames) {
    void *lib = dlopen("libsndfile.so.1", RTLD_LOCAL | RTLD_NOW);
    if (!lib) return NULL;
    void *(*open)(const char *, int, struct info *) = dlsym(lib, "sf_open");
    int64_t (*read)(void *, int16_t *, int64_t) = dlsym(lib, "sf_readf_short");
    int (*close)(void *) = dlsym(lib, "sf_close");
    struct info i = {0};
    enum { SFM_READ = 0x10 };
    void *file = open && read && close ? open(path, SFM_READ, &i) : NULL;
    int16_t *pcm = NULL;
    if (file) {
        if (i.rate >= 8000 && i.rate <= 48000 && (i.channels == 1 || i.channels == 2) &&
            i.frames > 0 && i.frames <= 32000000 / i.channels) {
            pcm = malloc(i.frames * i.channels * sizeof(*pcm));
            if (pcm && read(file, pcm, i.frames) != i.frames) {
                free(pcm);
                pcm = NULL;
            }
            *rate = i.rate;
            *channels = i.channels;
            *frames = (int)i.frames;
        }
        close(file);
    }
    dlclose(lib);
    return pcm;
}

struct spec { int format; uint32_t rate; uint8_t channels; };
struct attr { uint32_t maxlength, tlength, prebuf, minreq, fragsize; };
struct fta_stream {
    void *lib, *pulse;
    int (*write)(void *, const void *, size_t, int *);
    int (*drain)(void *, int *);
    void (*release)(void *);
};

struct fta_stream *fta_open(const char *name, int rate) {
    void *lib = dlopen("libpulse-simple.so.0", RTLD_LOCAL | RTLD_NOW);
    if (!lib) return NULL;
    void *(*create)(const char *, const char *, int, const char *, const char *,
                    const struct spec *, const void *, const struct attr *, int *) = dlsym(lib, "pa_simple_new");
    struct fta_stream *s = calloc(1, sizeof(*s));
    if (s) {
        s->lib = lib;
        s->write = dlsym(lib, "pa_simple_write");
        s->drain = dlsym(lib, "pa_simple_drain");
        s->release = dlsym(lib, "pa_simple_free");
        enum { PA_SAMPLE_S16LE = 3, PA_STREAM_PLAYBACK = 1 };
        struct spec spec = { PA_SAMPLE_S16LE, rate, 2 };
        // Request 36 ms of sound, in 12 ms writes to keep PipeWire wakeups low.
        struct attr attr = { UINT32_MAX, rate * 4 * 36 / 1000, UINT32_MAX, rate * 4 * 12 / 1000, UINT32_MAX };
        if (create && s->write && s->drain && s->release)
            s->pulse = create(NULL, name, PA_STREAM_PLAYBACK, NULL, "Game audio", &spec, NULL, &attr, NULL);
        if (s->pulse) return s;
        free(s);
    }
    dlclose(lib);
    return NULL;
}

int fta_write(struct fta_stream *s, const int16_t *samples, int frames) {
    return s->write(s->pulse, samples, frames * 2 * sizeof(*samples), NULL);
}

void fta_close(struct fta_stream *s) {
    s->drain(s->pulse, NULL);
    s->release(s->pulse);
    dlclose(s->lib);
    free(s);
}
