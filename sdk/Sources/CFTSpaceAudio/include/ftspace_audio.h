#pragma once
#include <stdint.h>

// Interleaved mono or stereo. The caller owns the returned samples (free).
int16_t *fta_read(const char *path, int *rate, int *channels, int *frames);

// A single blocking stereo output, used only on the mixer thread.
struct fta_stream;
struct fta_stream *fta_open(const char *name, int rate);
int fta_write(struct fta_stream *s, const int16_t *samples, int frames);
void fta_close(struct fta_stream *s);
