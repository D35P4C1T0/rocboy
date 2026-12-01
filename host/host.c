#define _POSIX_C_SOURCE 200809L
#include "roc_abi.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

static uint64_t g_alloc_count = 0;

void* roc_alloc(size_t size, size_t align) {
    g_alloc_count++;
    size_t min_align = align < sizeof(void*) ? sizeof(void*) : align;
    size_t header = min_align;
    void* raw = NULL;
    if (posix_memalign(&raw, min_align, size + header) != 0) {
        fprintf(stderr, "roc_alloc: out of memory (size=%zu align=%zu)\n", size, align);
        abort();
    }
    *(size_t*)((char*)raw + header - sizeof(size_t)) = size;
    return (char*)raw + header;
}

void roc_dealloc(void* ptr, size_t align) {
    if (!ptr) return;
    size_t min_align = align < sizeof(void*) ? sizeof(void*) : align;
    size_t header = min_align;
    free((char*)ptr - header);
}

void* roc_realloc(void* ptr, size_t new_size, size_t align) {
    if (!ptr) return roc_alloc(new_size, align);
    size_t old_size = *(size_t*)((char*)ptr - sizeof(size_t));
    void* nptr = roc_alloc(new_size, align);
    memcpy(nptr, ptr, old_size < new_size ? old_size : new_size);
    roc_dealloc(ptr, align);
    return nptr;
}

void roc_dbg(const char* bytes, size_t len) {
    fprintf(stderr, "[dbg] %.*s\n", (int)len, bytes);
}

void roc_expect_failed(const char* bytes, size_t len) {
    fprintf(stderr, "[expect failed] %.*s\n", (int)len, bytes);
}

void roc_crashed(const char* bytes, size_t len) {
    fprintf(stderr, "[roc crash] %.*s\n", (int)len, bytes);
    exit(1);
}

static char* roc_str_to_cstr_dup(const RocStr* s) {
    size_t len = roc_str_len(s);
    const char* p = roc_str_ptr(s);
    char* out = (char*)malloc(len + 1);
    if (!out) abort();
    if (len > 0) memcpy(out, p, len);
    out[len] = '\0';
    return out;
}

void roc_print_line(RocStr s) {
    size_t len = roc_str_len(&s);
    const char* p = roc_str_ptr(&s);
    fwrite(p, 1, len, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    roc_str_decref(s);
}

void roc_eprint_line(RocStr s) {
    size_t len = roc_str_len(&s);
    const char* p = roc_str_ptr(&s);
    fwrite(p, 1, len, stderr);
    fputc('\n', stderr);
    fflush(stderr);
    roc_str_decref(s);
}

RocList roc_read_file(RocStr path_str) {
    char* path = roc_str_to_cstr_dup(&path_str);
    roc_str_decref(path_str);

    FILE* f = fopen(path, "rb");
    free(path);
    if (!f) {
        return roc_list_empty();
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return roc_list_empty();
    }
    long sz = ftell(f);
    if (sz <= 0) {
        fclose(f);
        return roc_list_empty();
    }
    rewind(f);

    RocList list = roc_list_alloc_pod((size_t)sz, 1, 1);
    size_t nread = fread(list.elements, 1, (size_t)sz, f);
    fclose(f);
    if (nread != (size_t)sz) {
        roc_list_decref_pod(list, 1);
        return roc_list_empty();
    }
    return list;
}

uint8_t roc_write_file(RocStr path_str, RocList data) {
    char* path = roc_str_to_cstr_dup(&path_str);
    roc_str_decref(path_str);

    FILE* f = fopen(path, "wb");
    free(path);
    if (!f) {
        roc_list_decref_pod(data, 1);
        return 1;
    }
    size_t written = 0;
    if (data.length > 0 && data.elements) {
        written = fwrite(data.elements, 1, data.length, f);
    }
    fclose(f);
    roc_list_decref_pod(data, 1);
    return (written == data.length) ? 0 : 1;
}

uint8_t roc_write_ppm(RocStr path_str, RocList pixels, uint32_t width, uint32_t height) {
    char* path = roc_str_to_cstr_dup(&path_str);
    roc_str_decref(path_str);

    FILE* f = fopen(path, "wb");
    free(path);
    if (!f) {
        roc_list_decref_pod(pixels, 4);
        return 1;
    }
    fprintf(f, "P6\n%u %u\n255\n", width, height);
    size_t count = (size_t)width * (size_t)height;
    if (count > pixels.length) count = pixels.length;
    const uint32_t* src = (const uint32_t*)pixels.elements;
    uint8_t* rgb = (uint8_t*)malloc(count * 3);
    if (!rgb) {
        fclose(f);
        roc_list_decref_pod(pixels, 4);
        return 1;
    }
    for (size_t i = 0; i < count; i++) {
        uint32_t px = src[i];
        rgb[i * 3 + 0] = (uint8_t)((px >> 16) & 0xFF);
        rgb[i * 3 + 1] = (uint8_t)((px >> 8) & 0xFF);
        rgb[i * 3 + 2] = (uint8_t)(px & 0xFF);
    }
    size_t written = fwrite(rgb, 1, count * 3, f);
    free(rgb);
    fclose(f);
    roc_list_decref_pod(pixels, 4);
    return (written == count * 3) ? 0 : 1;
}

/* ---- SDL2 frontend ---- */

static SDL_Window* g_window = NULL;
static SDL_Renderer* g_renderer = NULL;
static SDL_Texture* g_texture = NULL;
static SDL_AudioDeviceID g_audio_dev = 0;
static int g_quit_requested = 0;
static int g_muted = 0;
static int g_paused = 0;
static uint64_t g_last_frame_ns = 0;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

uint8_t roc_sdl_init(RocStr title_str, uint32_t scale) {
    char* title = roc_str_to_cstr_dup(&title_str);
    roc_str_decref(title_str);

    if (scale < 1) scale = 4;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        free(title);
        return 1;
    }

    g_window = SDL_CreateWindow(
        title,
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        (int)(160 * scale),
        (int)(144 * scale),
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE
    );
    free(title);
    if (!g_window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }

    g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
    if (!g_renderer) {
        g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!g_renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_RenderSetLogicalSize(g_renderer, 160, 144);
    g_texture = SDL_CreateTexture(
        g_renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        160,
        144
    );

    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    g_audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (g_audio_dev != 0) {
        SDL_PauseAudioDevice(g_audio_dev, 0);
    }

    g_last_frame_ns = now_ns();
    g_quit_requested = 0;
    g_muted = 0;
    g_paused = 0;
    fprintf(stdout,
        "RocBoy controls: D-Pad=Arrows/WASD | B=Z/J | A=X/K | Start=Enter | Select=RShift/Backspace | "
        "Fast-Fwd=Tab/Space | Pause=P | Mute=M | Reset=Ctrl+R/F1 | Quit=Esc\n");
    return 0;
}

void roc_sdl_present(RocList pixels, uint8_t sync_frame) {
    if (g_texture && pixels.elements && pixels.length >= 160 * 144) {
        SDL_UpdateTexture(g_texture, NULL, pixels.elements, 160 * 4);
        SDL_RenderClear(g_renderer);
        SDL_RenderCopy(g_renderer, g_texture, NULL, NULL);
        SDL_RenderPresent(g_renderer);
    }
    roc_list_decref_pod(pixels, 4);

    if (sync_frame) {
        /* 59.7275 FPS = 16,742,706 ns per frame */
        const uint64_t frame_ns = 16742706ULL;
        uint64_t target = g_last_frame_ns + frame_ns;
        uint64_t cur = now_ns();
        if (cur < target) {
            uint64_t diff_ms = (target - cur) / 1000000ULL;
            if (diff_ms > 1) {
                SDL_Delay((uint32_t)(diff_ms - 1));
            }
            while (now_ns() < target) {}
        }
        g_last_frame_ns = now_ns();
    } else {
        g_last_frame_ns = now_ns();
    }
}

void roc_sdl_push_audio(RocList samples) {
    if (g_audio_dev != 0 && !g_muted && samples.elements && samples.length > 0) {
        /* Avoid unbounded queue latency during fast-forward */
        if (SDL_GetQueuedAudioSize(g_audio_dev) < 44100 * 2 * 2 / 4) {
            SDL_QueueAudio(g_audio_dev, samples.elements, (Uint32)(samples.length * sizeof(int16_t)));
        }
    }
    roc_list_decref_pod(samples, 2);
}

uint32_t roc_sdl_poll_input(void) {
    SDL_Event ev;
    uint32_t pulse = 0;

    do {
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                g_quit_requested = 1;
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                SDL_Scancode sc = ev.key.keysym.scancode;
                SDL_Keymod mod = (SDL_Keymod)ev.key.keysym.mod;
                if (sc == SDL_SCANCODE_ESCAPE) {
                    g_quit_requested = 1;
                } else if (sc == SDL_SCANCODE_F1 || (sc == SDL_SCANCODE_R && (mod & KMOD_CTRL))) {
                    pulse |= (1u << 10); /* Reset */
                    g_paused = 0;
                } else if (sc == SDL_SCANCODE_M) {
                    g_muted = !g_muted;
                    if (g_audio_dev != 0) {
                        if (g_muted) SDL_ClearQueuedAudio(g_audio_dev);
                        SDL_PauseAudioDevice(g_audio_dev, g_muted || g_paused ? 1 : 0);
                    }
                } else if (sc == SDL_SCANCODE_P) {
                    g_paused = !g_paused;
                    if (g_audio_dev != 0) {
                        SDL_PauseAudioDevice(g_audio_dev, g_muted || g_paused ? 1 : 0);
                    }
                    if (!g_paused) {
                        g_last_frame_ns = now_ns();
                    }
                }
            }
        }
        if (g_paused && !g_quit_requested) {
            SDL_Delay(16);
        }
    } while (g_paused && !g_quit_requested);

    /* Sample held keys via scancodes (layout-independent, supports dual Arrows+Z/X and WASD+J/K!) */
    const Uint8* ks = SDL_GetKeyboardState(NULL);
    int right  = ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D];
    int left   = ks[SDL_SCANCODE_LEFT]  || ks[SDL_SCANCODE_A];
    int up     = ks[SDL_SCANCODE_UP]    || ks[SDL_SCANCODE_W];
    int down   = ks[SDL_SCANCODE_DOWN]  || ks[SDL_SCANCODE_S];
    /* Prevent impossible opposite D-pad presses (matches physical Game Boy hardware) */
    if (left && right) { left = 0; right = 0; }
    if (up && down)    { up = 0; down = 0; }

    int btn_a      = ks[SDL_SCANCODE_X] || ks[SDL_SCANCODE_K];
    int btn_b      = ks[SDL_SCANCODE_Z] || ks[SDL_SCANCODE_J];
    int btn_select = ks[SDL_SCANCODE_RSHIFT] || ks[SDL_SCANCODE_BACKSPACE];
    int btn_start  = ks[SDL_SCANCODE_RETURN] || ks[SDL_SCANCODE_KP_ENTER];
    int fast_fwd   = ks[SDL_SCANCODE_TAB] || ks[SDL_SCANCODE_SPACE];

    uint32_t state = 0;
    if (right)      state |= (1u << 0);
    if (left)       state |= (1u << 1);
    if (up)         state |= (1u << 2);
    if (down)       state |= (1u << 3);
    if (btn_a)      state |= (1u << 4);
    if (btn_b)      state |= (1u << 5);
    if (btn_select) state |= (1u << 6);
    if (btn_start)  state |= (1u << 7);
    if (g_quit_requested) state |= (1u << 8);
    if (fast_fwd)   state |= (1u << 9);
    return state | pulse;
}

void roc_sdl_quit(void) {
    if (g_audio_dev) { SDL_CloseAudioDevice(g_audio_dev); g_audio_dev = 0; }
    if (g_texture) { SDL_DestroyTexture(g_texture); g_texture = NULL; }
    if (g_renderer) { SDL_DestroyRenderer(g_renderer); g_renderer = NULL; }
    if (g_window) { SDL_DestroyWindow(g_window); g_window = NULL; }
    SDL_Quit();
}

uint64_t roc_time_now_ms(void) {
    return now_ns() / 1000000ULL;
}

uint64_t roc_unix_time_secs(void) {
    return (uint64_t)time(NULL);
}

uint64_t roc_alloc_count(void) {
    return g_alloc_count;
}

extern int32_t roc_main(RocList args);

int main(int argc, char** argv) {
    /* Build RocList(RocStr) with elements_refcounted=true:
       header is 2*sizeof(size_t): [element_count, refcount, data...] */
    RocList args = roc_list_empty();
    if (argc > 0) {
        size_t header = 2 * sizeof(size_t);
        uint8_t* base = (uint8_t*)roc_alloc(header + (size_t)argc * sizeof(RocStr), sizeof(size_t));
        uint8_t* data = base + header;
        *((size_t*)(data - 2 * sizeof(size_t))) = (size_t)argc;
        *((intptr_t*)(data - sizeof(intptr_t))) = 1;
        RocStr* items = (RocStr*)data;
        for (int i = 0; i < argc; i++) {
            items[i] = roc_str_from_cstr(argv[i]);
        }
        args.elements = data;
        args.length = (size_t)argc;
        args.capacity_or_alloc_ptr = (size_t)argc << 1;
    }
    return (int)roc_main(args);
}
