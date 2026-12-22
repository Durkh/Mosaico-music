#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    uint64_t session, last;
    uint8_t key[32];
    bool received;
} audio_session_t;

typedef struct {
    uint64_t generation;
    char track[1024];
    size_t used, total;
} cover_t;

bool packet_read(audio_session_t *s, const uint8_t *raw, size_t len, uint8_t *levels);
bool cover_accept(cover_t *cover, uint64_t generation, const char *track,
                  size_t offset, size_t total, size_t chunk);
