#include "music.h"
#include <SDL3/SDL.h>
#include "sfx.h"
#include "util.h"

/* A playing track: the level's (music.tsv) or a Special Edition theme on channel 0, an SE ambience on channel 1. */
typedef struct channel {
    SDL_AudioStream *stream;
    SDL_IOStream *file;
    Sint64 data_start, data_size, pos;  /* the WAV's PCM data chunk; pos = bytes played into it */
    int frame_size;
    /* A theme's loop, after its intro (the file above) ends: then the intro is closed and this loops. */
    SDL_IOStream *loop_file;
    Sint64 loop_start, loop_size;
    float gain;                  /* the theme's own volume (1 for the table's tracks) */
    char current[512];
} channel;

static struct {
    channel ch[2];               /* 0: the music, 1: an ambience (the Special Edition's) */
    bool muted;
    float volume;                /* the menus' MUSIC VOLUME less 1: 0 = full, so the zeroed state plays as recorded */
} music;

static Uint32 le32(const Uint8 *p) { return (Uint32)p[0] | (Uint32)p[1] << 8 | (Uint32)p[2] << 16 | (Uint32)p[3] << 24; }
static Uint16 le16(const Uint8 *p) { return (Uint16)(p[0] | p[1] << 8); }

/* Finds the fmt and data chunks; leaves the file at the start of the data. */
static bool parse_wav(SDL_IOStream *f, SDL_AudioSpec *spec, int *frame_size, Sint64 *data_start, Sint64 *data_size) {
    Uint8 h[12];
    if (SDL_ReadIO(f, h, 12) != 12 || SDL_memcmp(h, "RIFF", 4) != 0 || SDL_memcmp(h + 8, "WAVE", 4) != 0)
        return SDL_SetError("not a RIFF/WAVE file");
    bool have_fmt = false;
    for (;;) {
        Uint8 c[8];
        if (SDL_ReadIO(f, c, 8) != 8) return SDL_SetError("no data chunk");
        Uint32 size = le32(c + 4);
        if (SDL_memcmp(c, "fmt ", 4) == 0) {
            Uint8 fmt[40];
            Uint32 n = SDL_min(size, (Uint32)sizeof fmt);
            if (n < 16 || SDL_ReadIO(f, fmt, n) != n) return SDL_SetError("bad fmt chunk");
            Uint16 tag = le16(fmt), channels = le16(fmt + 2), bits = le16(fmt + 14);
            if (tag == 0xFFFE && n >= 26) tag = le16(fmt + 24);  /* WAVE_FORMAT_EXTENSIBLE: the subformat GUID */
            spec->channels = channels;
            spec->freq = (int)le32(fmt + 4);
            if (tag == 1 && bits == 16) spec->format = SDL_AUDIO_S16LE;
            else if (tag == 1 && bits == 8) spec->format = SDL_AUDIO_U8;
            else if (tag == 1 && bits == 32) spec->format = SDL_AUDIO_S32LE;
            else if (tag == 3 && bits == 32) spec->format = SDL_AUDIO_F32LE;
            else return SDL_SetError("unsupported WAV format (tag %u, %u bits)", (unsigned)tag, (unsigned)bits);
            *frame_size = channels * bits / 8;
            have_fmt = channels > 0;
            size -= n;
        } else if (SDL_memcmp(c, "data", 4) == 0) {
            if (!have_fmt) return SDL_SetError("data before fmt");
            *data_start = SDL_TellIO(f);
            *data_size = size;
            /* Streams written without a final size (0 / 0xFFFFFFFF): up to the end of the file. */
            Sint64 end = SDL_GetIOSize(f);
            if (size == 0 || size == 0xFFFFFFFFu || *data_start + size > end) *data_size = end - *data_start;
            *data_size -= *data_size % *frame_size;
            return *data_size > 0 ? true : SDL_SetError("empty data chunk");
        }
        if (SDL_SeekIO(f, size + (size & 1), SDL_IO_SEEK_CUR) < 0) return false;  /* chunks are word-aligned */
    }
}

/* Audio thread: keep the stream fed, wrapping to the start of the data at the end (one loop per track); a theme's intro
 * goes on into its loop. */
static void SDLCALL feed(void *user, SDL_AudioStream *stream, int additional, int total) {
    channel *c = user;
    (void)total;
    Uint8 buf[16384];
    int chunk_max = (int)sizeof buf - (int)sizeof buf % c->frame_size;
    while (additional > 0) {
        Sint64 left = c->data_size - c->pos;
        if (left <= 0 && c->loop_file) {
            SDL_CloseIO(c->file);
            c->file = c->loop_file;
            c->data_start = c->loop_start;
            c->data_size = c->loop_size;
            c->loop_file = NULL;
            if (SDL_SeekIO(c->file, c->data_start, SDL_IO_SEEK_SET) < 0) return;
            c->pos = 0;
            left = c->data_size;
        } else if (left <= 0) {
            if (SDL_SeekIO(c->file, c->data_start, SDL_IO_SEEK_SET) < 0) return;
            c->pos = 0;
            left = c->data_size;
        }
        int n = (int)SDL_min((Sint64)chunk_max, left);
        size_t got = SDL_ReadIO(c->file, buf, (size_t)n);
        if (got == 0) { c->pos = c->data_size; return; }  /* read error: retry from the start next time */
        SDL_PutAudioStreamData(stream, buf, (int)got);
        c->pos += (Sint64)got;
        additional -= (int)got;
    }
}

static float channel_gain(const channel *c) { return music_gain() * c->gain; }

static void channel_stop(channel *c) {
    if (c->stream) SDL_DestroyAudioStream(c->stream);  /* also closes the device; no more callbacks */
    if (c->file) SDL_CloseIO(c->file);
    if (c->loop_file) SDL_CloseIO(c->loop_file);
    c->stream = NULL;
    c->file = c->loop_file = NULL;
    c->current[0] = 0;
}

/* Plays `path` on the channel (looping; with `intro`, that first, once: it must have the same format, else it is left
 * out). `key` names what plays: the same key again just continues. */
static void channel_play(channel *c, const char *path, const char *intro, const char *key, float gain) {
    if (c->stream && SDL_strcmp(key, c->current) == 0) return;
    channel_stop(c);
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("Music: no audio (%s)", SDL_GetError());
        return;
    }
    SDL_AudioSpec spec, ispec;
    Sint64 start, size;
    int frame_size, iframe;
    SDL_IOStream *f = SDL_IOFromFile(path, "rb");
    if (!f || !parse_wav(f, &spec, &frame_size, &start, &size)) {
        SDL_Log("Music: cannot open %s: %s", path, SDL_GetError());
        if (f) SDL_CloseIO(f);
        return;
    }
    c->file = f, c->data_start = start, c->data_size = size, c->frame_size = frame_size;
    SDL_IOStream *i = intro ? SDL_IOFromFile(intro, "rb") : NULL;
    if (i && parse_wav(i, &ispec, &iframe, &start, &size) && iframe == frame_size && ispec.freq == spec.freq
        && ispec.format == spec.format && ispec.channels == spec.channels) {
        c->loop_file = c->file, c->loop_start = c->data_start, c->loop_size = c->data_size;
        c->file = i, c->data_start = start, c->data_size = size;
    } else if (i) {
        SDL_CloseIO(i);
    }
    if (SDL_SeekIO(c->file, c->data_start, SDL_IO_SEEK_SET) < 0) { channel_stop(c); return; }
    c->pos = 0;
    c->gain = gain;
    c->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, c);
    if (!c->stream) {
        SDL_Log("Music: %s", SDL_GetError());
        channel_stop(c);
        return;
    }
    SDL_strlcpy(c->current, key, sizeof c->current);
    SDL_SetAudioStreamGain(c->stream, channel_gain(c));
    SDL_ResumeAudioStreamDevice(c->stream);
}

/* The track for `level` in music.tsv (case-insensitive level match), or false. */
static bool track_for(const char *level, const char *audio_dir, char *out, size_t out_size) {
    char *path = path_join(audio_dir, "music.tsv");
    char *table = path ? SDL_LoadFile(path, NULL) : NULL;
    SDL_free(path);
    if (!table) return false;
    bool found = false;
    char *save = NULL;
    for (char *line = SDL_strtok_r(table, "\n", &save); line && !found; line = SDL_strtok_r(NULL, "\n", &save)) {
        if (line[0] == '#') continue;
        /* Tab-separated columns, empty ones skipped, spaces (and a CR) trimmed. */
        char *cols[2] = {NULL, NULL};
        int n = 0;
        char *col_save = NULL;
        for (char *c = SDL_strtok_r(line, "\t", &col_save); c && n < 2; c = SDL_strtok_r(NULL, "\t", &col_save)) {
            while (*c == ' ') c++;
            char *e = c + SDL_strlen(c);
            while (e > c && (e[-1] == ' ' || e[-1] == '\r')) *--e = 0;
            cols[n++] = c;
        }
        if (n == 2 && cols[1][0] && SDL_strcasecmp(cols[0], level) == 0) {
            SDL_strlcpy(out, cols[1], out_size);
            found = true;
        }
    }
    SDL_free(table);
    return found;
}

void music_stop(void) {
    channel_stop(&music.ch[0]);
    channel_stop(&music.ch[1]);
}

void music_play(const char *level, const char *audio_dir) {
    char file[256];
    if (!track_for(level, audio_dir, file, sizeof file)) { music_stop(); return; }
    char *dir = path_join(audio_dir, "music");
    char *path = dir ? path_join(dir, file) : NULL;
    SDL_free(dir);
    if (!path) return;
    channel_stop(&music.ch[1]);  /* a new level: the last one's ambience ends (a playing track goes on) */
    channel_play(&music.ch[0], path, NULL, path, 1);
    SDL_free(path);
}

void music_play_theme(const char *file, bool ambience, float gain, const char *music_dir) {
    if (!file || !file[0] || !music_dir) return;
    char *path = path_join(music_dir, file);
    char intro_name[300];
    const char *dot = SDL_strrchr(file, '.');
    int stem = dot ? (int)(dot - file) : (int)SDL_strlen(file);
    SDL_snprintf(intro_name, sizeof intro_name, "%.*s.intro.wav", stem, file);
    char *intro = path_join(music_dir, intro_name);
    SDL_IOStream *probe = intro ? SDL_IOFromFile(intro, "rb") : NULL;
    if (probe) SDL_CloseIO(probe);
    if (path) channel_play(&music.ch[ambience ? 1 : 0], path, probe ? intro : NULL, path, gain);
    SDL_free(path);
    SDL_free(intro);
}

void music_stop_theme(bool ambience) { channel_stop(&music.ch[ambience ? 1 : 0]); }

/* M: the sound effects follow. */
void music_set_muted(bool muted) {
    music.muted = muted;
    sfx_set_muted(muted);
    for (int i = 0; i < 2; i++)
        if (music.ch[i].stream) SDL_SetAudioStreamGain(music.ch[i].stream, channel_gain(&music.ch[i]));
}

void music_set_volume(float volume) {
    music.volume = SDL_clamp(volume, 0.0f, 1.0f) - 1;
    for (int i = 0; i < 2; i++)
        if (music.ch[i].stream) SDL_SetAudioStreamGain(music.ch[i].stream, channel_gain(&music.ch[i]));
}

float music_gain(void) { return music.muted ? 0.0f : music.volume + 1; }

bool music_muted(void) { return music.muted; }
