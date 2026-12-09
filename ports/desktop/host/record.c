// This file is part of the CircuitPython project: https://circuitpython.org
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Vladimir Smitka
//
// SPDX-License-Identifier: MIT

// --record. The picture: a frame every 1/fps s of the program's clock, each the display as it was
// last looked at in its span (at the span's first tick, and again before the clock jumps or the
// VM idles), sent as raw RGB to ffmpeg as it comes. A long sleep in fast time is as many frames
// of the same picture: the video is the program's time. The sound: each output's samples put at
// the program time they play, resampled to 48 kHz stereo and mixed, written to a file once no
// output can add to them any more. At the end ffmpeg puts the two together.

#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "py/mpconfig.h"

#include "desktop_port.h"
#include "platform.h"
#include "record.h"
#include "epaper_virtual.h"
#include "vdisplay.h"
#if CIRCUITPY_SDL
#include "sdl_host.h"
#endif

#define NS_PER_S 1000000000ULL
#define RATE 48000
// Sound not yet final is held at most this many frames (a minute) behind the newest.
#define HELD_MAX (RATE * 60)
// What the resampling of a source may still add before its cursor: a sample's span at 4 kHz.
#define MARGIN 16
#define SOURCES 8

static pthread_mutex_t _lock = PTHREAD_MUTEX_INITIALIZER;
static bool _on;
static char _path[PATH_MAX];
static char _video_part[PATH_MAX + 16];
static char _audio_part[PATH_MAX + 16];
static const char *_ffmpeg;
static const char *_display;
static int _fps;
static bool _gif;
static uint64_t _t0;

// The picture.
static platform_child_t *_encoder;
static FILE *_frames;
static int _width, _height;
static uint8_t *_picture;       // the open frame's, RGB
static uint64_t _slot;          // the open frame; the ones before it are written
static bool _broken;            // ffmpeg stopped taking frames

// The frames on their way to ffmpeg: a thread of their own writes them, so a slow encoder does not
// hold the VM (and in fast time move the program's clock on). A picture held for a long sleep is
// one entry with its count.
#define QUEUED 16
typedef struct {
    uint8_t *picture;
    uint64_t count;
} queued_t;
static queued_t _queue[QUEUED];
static int _queue_head, _queue_len;
static bool _writing, _closing;
static pthread_t _writer;
static pthread_cond_t _queue_changed = PTHREAD_COND_INITIALIZER;

// The sound: _mix holds frames from _mix_at on, stereo, summed; the file has those before it.
static FILE *_pcm;
static int32_t *_mix;
static size_t _mix_len, _mix_cap;
static uint64_t _mix_at;
static uint64_t _late;          // frames that came after their place was written

typedef struct {
    const void *source;
    uint32_t rate;
    uint8_t channels;
    uint64_t next_ns;           // where its next samples go when it plays on without a gap
    int16_t last[2];            // its last frame, for the span to the next one
} source_t;

static source_t _sources[SOURCES];

bool record_on(void) {
    return __atomic_load_n(&_on, __ATOMIC_ACQUIRE);
}

static bool _is(const char *ext, const char *what) {
    return ext != NULL && strcasecmp(ext, what) == 0;
}

static const char *_extension(const char *path) {
    const char *dot = strrchr(path, '.');
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    if (dot == NULL || (slash != NULL && dot < slash) || (backslash != NULL && dot < backslash)) {
        return NULL;
    }
    return dot;
}

bool record_start(void) {
    const char *given = desktop_options.record;
    if (given == NULL) {
        return true;
    }
    _ffmpeg = desktop_options.ffmpeg != NULL ? desktop_options.ffmpeg : getenv("CIRCUITPY_FFMPEG");
    if (_ffmpeg == NULL || *_ffmpeg == '\0') {
        _ffmpeg = "ffmpeg";
    }
    const char *probe[] = { _ffmpeg, "-hide_banner", "-version", NULL };
    platform_child_t *child = platform_spawn(probe, NULL, true);
    int status = child != NULL ? platform_child_wait(child) : -1;
    if (status != 0) {
        fprintf(stderr, "circuitpython: --record needs ffmpeg, and %s %s; install it, or give its path "
            "with --ffmpeg PATH or CIRCUITPY_FFMPEG\n", _ffmpeg, child == NULL ? "is not there" : "does not run");
        return false;
    }
    _display = desktop_options.record_display != NULL ? desktop_options.record_display : "DISPLAY";
    // A board file's e-paper board.DISPLAY makes its panel only at the start.
    if (strcasecmp(_display, "DISPLAY") != 0 && vdisplay_by_name(_display) == NULL && !desktop_board_epaper.on) {
        fprintf(stderr, "circuitpython: --record-display: no display %s; DISPLAY or a board file's\n", _display);
        return false;
    }
    _fps = desktop_options.record_fps > 0 ? desktop_options.record_fps : 30;
    int len = platform_is_absolute(given)
        ? snprintf(_path, sizeof(_path), "%s", given)
        : snprintf(_path, sizeof(_path), "%s/%s", desktop_options.start_dir, given);
    if (len < 0 || (size_t)len >= sizeof(_path) - 8) {
        fprintf(stderr, "circuitpython: --record: path too long\n");
        return false;
    }
    // A reset starts the program again with the same options: each process its own video.
    const char *restarts = getenv(DESKTOP_RESTARTS_ENV);
    if (restarts != NULL && atoi(restarts) > 0) {
        const char *ext = _extension(_path);
        char tail[32] = "";
        if (ext != NULL) {
            snprintf(tail, sizeof(tail), "%s", ext);
            _path[ext - _path] = '\0';
        }
        len = (int)strlen(_path);
        snprintf(_path + len, sizeof(_path) - len, "-%d%s", atoi(restarts) + 1, tail);
        fprintf(stderr, "circuitpython: after the reset the recording goes on in %s\n", _path);
    }
    _gif = _is(_extension(_path), ".gif");
    snprintf(_video_part, sizeof(_video_part), "%s.part.mkv", _path);
    snprintf(_audio_part, sizeof(_audio_part), "%s.part.pcm", _path);
    _t0 = desktop_program_ns();
    __atomic_store_n(&_on, true, __ATOMIC_RELEASE);
    return true;
}

// ---- the picture ----

typedef struct {
    uint16_t width, height;
    const uint16_t *pixels;
    bool on;
    float level;
} source_picture_t;

static bool _source_picture(source_picture_t *s) {
    s->on = true;
    s->level = 1;
    const char *name = epaper_virtual_display_name(_display);
    if (strcasecmp(name, "DISPLAY") == 0) {
        #if CIRCUITPY_SDL
        if (!desktop_sdl_frame(&s->width, &s->height, &s->pixels)) {
            return false;
        }
        s->level = desktop_sdl_brightness();
        return true;
        #else
        return false;
        #endif
    }
    const vdisplay_t *d = vdisplay_by_name(name);
    if (d == NULL || d->pixels == NULL) {
        return false;
    }
    s->width = d->width;
    s->height = d->height;
    s->pixels = d->pixels;
    s->on = d->on;
    return true;
}

// The display into _picture: black where it does not reach (a size changed since), dark when off.
static void _grab(void) {
    source_picture_t s;
    memset(_picture, 0, (size_t)_width * _height * 3);
    if (!_source_picture(&s) || !s.on) {
        return;
    }
    unsigned level = (unsigned)(s.level * 256 + 0.5f);
    int w = s.width < _width ? s.width : _width;
    int h = s.height < _height ? s.height : _height;
    for (int y = 0; y < h; y++) {
        const uint16_t *in = s.pixels + (size_t)y * s.width;
        uint8_t *out = _picture + (size_t)y * _width * 3;
        for (int x = 0; x < w; x++) {
            uint16_t c = in[x];
            out[3 * x] = (uint8_t)((((c >> 11) & 0x1f) * 255 / 31) * level >> 8);
            out[3 * x + 1] = (uint8_t)((((c >> 5) & 0x3f) * 255 / 63) * level >> 8);
            out[3 * x + 2] = (uint8_t)(((c & 0x1f) * 255 / 31) * level >> 8);
        }
    }
}

static uint64_t _slot_at(uint64_t program_ns) {
    return program_ns > _t0 ? (program_ns - _t0) * (uint64_t)_fps / NS_PER_S : 0;
}

// The writer thread: each queued picture its count of times, until the queue is closed and empty.
static void *_write_main(void *arg) {
    (void)arg;
    size_t bytes = (size_t)_width * _height * 3;
    pthread_mutex_lock(&_lock);
    for (;;) {
        while (_queue_len == 0 && !_closing) {
            pthread_cond_wait(&_queue_changed, &_lock);
        }
        if (_queue_len == 0) {
            break;
        }
        queued_t q = _queue[_queue_head];
        _writing = true;
        pthread_mutex_unlock(&_lock);
        bool failed = false;
        for (uint64_t i = 0; i < q.count && !failed; i++) {
            failed = fwrite(q.picture, bytes, 1, _frames) != 1;
        }
        free(q.picture);
        pthread_mutex_lock(&_lock);
        _queue_head = (_queue_head + 1) % QUEUED;
        _queue_len--;
        _writing = false;
        if (failed && !_broken) {
            _broken = true;
            fprintf(stderr, "circuitpython: --record: ffmpeg stopped taking frames\r\n");
        }
        pthread_cond_broadcast(&_queue_changed);
    }
    pthread_mutex_unlock(&_lock);
    return NULL;
}

// With the lock: the open frame and the ones after it up to until (not included), all of the
// open picture, queued for the writer. Waits while the queue is full; final: the end's own, which
// goes on after the recording is off.
static void _write_frames(uint64_t until, bool final) {
    while (_queue_len == QUEUED && !_broken && until > _slot) {
        pthread_cond_wait(&_queue_changed, &_lock);
    }
    // The end may have come while this waited: then its own call writes these frames.
    if (until <= _slot || _broken || (!_on && !final)) {
        return;
    }
    uint8_t *copy = malloc((size_t)_width * _height * 3);
    if (copy == NULL) {
        return;
    }
    memcpy(copy, _picture, (size_t)_width * _height * 3);
    _queue[(_queue_head + _queue_len) % QUEUED] = (queued_t) { copy, until - _slot };
    _queue_len++;
    _slot = until;
    pthread_cond_broadcast(&_queue_changed);
}

// ffmpeg for the picture, once the display's size is known: the video as it will stay.
static bool _open_video(int width, int height) {
    _width = width;
    _height = height;
    _picture = calloc((size_t)width * height, 3);
    int scale = desktop_options.record_scale;
    if (scale <= 0) {
        // Whole pixels, about 480 high and not wider than 1920.
        scale = 480 / height;
        if (scale * width > 1920) {
            scale = 1920 / width;
        }
        scale = scale > 0 ? scale : 1;
    }
    char size[32], rate[16], filter[256];
    snprintf(size, sizeof(size), "%dx%d", width, height);
    snprintf(rate, sizeof(rate), "%d", _fps);
    const char *ext = _extension(_path);
    const char *argv[32] = {
        _ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24",
        "-video_size", size, "-framerate", rate, "-i", "-", "-vf", filter,
    };
    int n = 17;
    if (_gif) {
        snprintf(filter, sizeof(filter), "scale=iw*%d:ih*%d:flags=neighbor,split[a][b];"
            "[a]palettegen[p];[b][p]paletteuse=dither=none", scale, scale);
        argv[n++] = _path;
    } else {
        // 4:2:0 wants even sides.
        snprintf(filter, sizeof(filter), "scale=iw*%d:ih*%d:flags=neighbor,pad=ceil(iw/2)*2:ceil(ih/2)*2", scale, scale);
        if (_is(ext, ".webm")) {
            const char *vp9[] = { "-c:v", "libvpx-vp9", "-b:v", "0", "-crf", "32" };
            memcpy(argv + n, vp9, sizeof(vp9));
            n += 6;
        } else {
            const char *h264[] = { "-c:v", "libx264", "-preset", "veryfast", "-crf", "18" };
            memcpy(argv + n, h264, sizeof(h264));
            n += 6;
        }
        argv[n++] = "-pix_fmt";
        argv[n++] = "yuv420p";
        argv[n++] = _video_part;
    }
    argv[n] = NULL;
    _encoder = _picture != NULL ? platform_spawn(argv, &_frames, false) : NULL;
    if (_encoder == NULL || _frames == NULL || pthread_create(&_writer, NULL, _write_main, NULL) != 0) {
        fprintf(stderr, "circuitpython: --record: ffmpeg did not start\r\n");
        _broken = true;
        if (_frames != NULL) {
            fclose(_frames);
            _frames = NULL;
        }
        if (_encoder != NULL) {
            platform_child_wait(_encoder);
            _encoder = NULL;
        }
        return false;
    }
    return true;
}

void record_task(bool now) {
    if (!record_on()) {
        return;
    }
    pthread_mutex_lock(&_lock);
    if (_on && !_broken) {
        uint64_t slot = _slot_at(desktop_program_ns());
        bool open = _frames != NULL;
        if (!open) {
            source_picture_t s;
            open = _source_picture(&s) && _open_video(s.width, s.height);
            now = open;
        }
        if (open && slot > _slot) {
            _write_frames(slot, false);
            now = true;
        }
        if (open && now && !_broken) {
            _grab();
        }
    }
    pthread_mutex_unlock(&_lock);
}

// ---- the sound ----

static void _write_silence(uint64_t frames) {
    static const int16_t zero[1024];
    while (frames > 0) {
        size_t n = frames < sizeof(zero) / 4 ? (size_t)frames : sizeof(zero) / 4;
        fwrite(zero, 4, n, _pcm);
        frames -= n;
    }
}

// The sound before frame until is final: written, or only passed over while there is none yet.
static void _settle(uint64_t until) {
    if (until <= _mix_at) {
        return;
    }
    uint64_t n = until - _mix_at;
    if (_pcm != NULL) {
        size_t held = n < _mix_len ? (size_t)n : _mix_len;
        int16_t out[2048];
        for (size_t done = 0; done < held;) {
            size_t k = held - done < sizeof(out) / 4 ? held - done : sizeof(out) / 4;
            for (size_t i = 0; i < 2 * k; i++) {
                int32_t v = _mix[2 * done + i];
                out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            fwrite(out, 4, k, _pcm);
            done += k;
        }
        _write_silence(n - held);
        memmove(_mix, _mix + 2 * held, (_mix_len - held) * 2 * sizeof(int32_t));
        _mix_len -= held;
    }
    _mix_at = until;
}

static void _mix_add(int64_t at, int32_t left, int32_t right) {
    if (at < 0 || (uint64_t)at < _mix_at) {
        _late++;
        return;
    }
    if (_pcm == NULL) {
        // The first sound: what came before it was silence.
        _pcm = fopen(_audio_part, "wb");
        if (_pcm == NULL) {
            return;
        }
        _write_silence(_mix_at);
    }
    uint64_t offset = (uint64_t)at - _mix_at;
    if (offset >= HELD_MAX) {
        _settle((uint64_t)at - HELD_MAX + 1);
        offset = (uint64_t)at - _mix_at;
    }
    if (offset >= _mix_len) {
        if (offset >= _mix_cap) {
            size_t cap = _mix_cap ? _mix_cap : RATE;
            while (cap <= offset) {
                cap *= 2;
            }
            int32_t *grown = realloc(_mix, cap * 2 * sizeof(int32_t));
            if (grown == NULL) {
                _late++;
                return;
            }
            _mix = grown;
            _mix_cap = cap;
        }
        memset(_mix + 2 * _mix_len, 0, (offset + 1 - _mix_len) * 2 * sizeof(int32_t));
        _mix_len = offset + 1;
    }
    _mix[2 * offset] += left;
    _mix[2 * offset + 1] += right;
}

static source_t *_source(const void *source) {
    for (int i = 0; i < SOURCES; i++) {
        if (_sources[i].source == source) {
            return &_sources[i];
        }
    }
    for (int i = 0; i < SOURCES; i++) {
        if (_sources[i].source == NULL) {
            _sources[i].source = source;
            return &_sources[i];
        }
    }
    memset(&_sources[0], 0, sizeof(_sources[0]));
    _sources[0].source = source;
    return &_sources[0];
}

void record_audio(const void *source, uint64_t program_ns, uint32_t rate, uint8_t channels,
    const int16_t *samples, size_t count) {
    if (!record_on() || rate == 0 || channels == 0) {
        return;
    }
    size_t frames = count / channels;
    pthread_mutex_lock(&_lock);
    source_t *s = _source(source);
    if (_on && frames > 0) {
        // Right after the source's last samples: the span from its last frame is this call's.
        int64_t gap = (int64_t)(program_ns - s->next_ns);
        bool on_from_last = s->next_ns != 0 && s->rate == rate && s->channels == channels
            && gap > -2000000 && gap < 2000000;
        double step = (double)RATE / rate;
        double p0 = (double)(program_ns - _t0) * RATE / NS_PER_S;
        int64_t from = (int64_t)ceil(p0 - (on_from_last ? step : 0));
        int64_t to = (int64_t)ceil(p0 + (double)(frames - 1) * step);
        for (int64_t i = from; i < to; i++) {
            double at = ((double)i - p0) / step;
            int64_t j = (int64_t)floor(at);
            double f = at - (double)j;
            int32_t out[2];
            for (int c = 0; c < 2; c++) {
                int k = channels == 1 ? 0 : c;
                double a = j < 0 ? s->last[c] : samples[(size_t)j * channels + k];
                double b = samples[(size_t)(j + 1) * channels + k];
                out[c] = (int32_t)lround(a + (b - a) * f);
            }
            _mix_add(i, out[0], out[1]);
        }
        const int16_t *last = samples + (frames - 1) * channels;
        s->last[0] = last[0];
        s->last[1] = last[channels == 1 ? 0 : 1];
        s->rate = rate;
        s->channels = channels;
        s->next_ns = program_ns + (uint64_t)((double)frames * NS_PER_S / rate);
    }
    pthread_mutex_unlock(&_lock);
}

void record_audio_settled(uint64_t program_ns) {
    if (!record_on()) {
        return;
    }
    pthread_mutex_lock(&_lock);
    if (_on && program_ns > _t0) {
        uint64_t at = (program_ns - _t0) * RATE / NS_PER_S;
        if (at > MARGIN) {
            _settle(at - MARGIN);
        }
    }
    pthread_mutex_unlock(&_lock);
}

// ---- the end ----

static int _run(const char *const *argv) {
    platform_child_t *child = platform_spawn(argv, NULL, false);
    return child != NULL ? platform_child_wait(child) : -1;
}

void record_finish(bool faulted) {
    if (faulted) {
        // The VM thread may have faulted holding the lock, and a fault is no place to wait.
        if (pthread_mutex_trylock(&_lock) != 0) {
            return;
        }
    } else {
        pthread_mutex_lock(&_lock);
    }
    if (!_on) {
        pthread_mutex_unlock(&_lock);
        return;
    }
    __atomic_store_n(&_on, false, __ATOMIC_RELEASE);
    if (_frames == NULL) {
        if (!_broken) {
            fprintf(stderr, "circuitpython: --record: nothing recorded, display %s never showed\r\n", _display);
        }
        if (_pcm != NULL) {
            fclose(_pcm);
            remove(_audio_part);
        }
        pthread_mutex_unlock(&_lock);
        return;
    }
    if (faulted) {
        // Closed only when the writer is not in it: then ffmpeg ends the file it has.
        if (!_writing && _queue_len == 0) {
            fclose(_frames);
        }
        if (_pcm != NULL) {
            fclose(_pcm);
        }
        fprintf(stderr, "circuitpython: --record: a fault ended the recording; the video up to it is %s\r\n",
            _gif ? _path : _video_part);
        pthread_mutex_unlock(&_lock);
        return;
    }
    if (desktop_on_vm_thread() && !_broken) {
        _grab();
    }
    _write_frames(_slot_at(desktop_program_ns()) + 1, true);
    uint64_t frames = _slot;
    _closing = true;
    pthread_cond_broadcast(&_queue_changed);
    pthread_mutex_unlock(&_lock);
    pthread_join(_writer, NULL);
    pthread_mutex_lock(&_lock);
    fclose(_frames);
    int status = platform_child_wait(_encoder);
    if (_pcm != NULL) {
        // As long as the picture, to the sample.
        _settle(frames * RATE / (uint64_t)_fps);
        fclose(_pcm);
    }
    bool ok = status == 0 && !_broken;
    if (ok && !_gif) {
        const char *ext = _extension(_path);
        const char *argv[32] = {
            _ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", _video_part,
        };
        int n = 8;
        if (_pcm != NULL) {
            const char *sound[] = { "-f", "s16le", "-ar", "48000", "-ac", "2", "-i", _audio_part,
                                    "-map", "0:v", "-map", "1:a", "-c:a", _is(ext, ".webm") ? "libopus" : "aac" };
            memcpy(argv + n, sound, sizeof(sound));
            n += 14;
        }
        argv[n++] = "-c:v";
        argv[n++] = "copy";
        if (_is(ext, ".mp4") || _is(ext, ".m4v") || _is(ext, ".mov")) {
            argv[n++] = "-movflags";
            argv[n++] = "+faststart";
        }
        argv[n++] = _path;
        argv[n] = NULL;
        status = _run(argv);
        ok = status == 0;
        if (ok) {
            remove(_video_part);
        }
    }
    if (_pcm != NULL && (ok || _gif)) {
        remove(_audio_part);
    }
    if (ok) {
        fprintf(stderr, "circuitpython: recorded %s: %.2f s, %lu frames%s\r\n", _path,
            (double)frames / _fps, (unsigned long)frames, _pcm != NULL && !_gif ? ", with sound" : "");
        if (_late > 0) {
            fprintf(stderr, "circuitpython: --record: %lu ms of sound came too late for the video\r\n",
                (unsigned long)(_late * 1000 / RATE));
        }
    } else {
        fprintf(stderr, "circuitpython: --record: ffmpeg could not make %s (status %d)%s%s\r\n", _path, status,
            _gif ? "" : "; the picture so far is ", _gif ? "" : _video_part);
    }
    pthread_mutex_unlock(&_lock);
}
