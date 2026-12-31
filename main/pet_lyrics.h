#pragma once
#include <stdbool.h>
#include <stdint.h>
#define LYRIC_W 400
#define LYRIC_H 224
#define LYRIC_BYTES (LYRIC_W*LYRIC_H/8)
#define LYRIC_TTL_MS 20000
typedef enum {LYRIC_WAITING, LYRIC_PLAYING, LYRIC_PAUSED} lyric_mode_t;
/* Caller serializes access. Keep transport heartbeat separate from drawing revision. */
typedef struct {
    uint8_t bits[LYRIC_BYTES];
    uint64_t seen_ms;
    uint32_t revision;
    lyric_mode_t mode;
} lyric_frame_t;
void lyrics_accept(lyric_frame_t *f,lyric_mode_t mode,const uint8_t *bits,uint64_t now);
lyric_mode_t lyrics_mode(const lyric_frame_t *f,uint64_t now);
/* One sender holds a 20s lease. The authenticated console can change policy
 * or explicitly release the current lease, even between clients of one type. */
typedef enum {LYRIC_AUTO=0, LYRIC_WINDOWS, LYRIC_ANDROID, LYRIC_WEB, LYRIC_LEGACY} lyric_source_t;
#define LYRIC_CLIENT_LEN 32
typedef struct {
    lyric_frame_t frame;
    lyric_source_t policy,owner;
    char client[LYRIC_CLIENT_LEN+1];
} lyric_bus_t;
const char *lyrics_source_name(lyric_source_t source);
bool lyrics_source_parse(const char *name,lyric_source_t *source);
bool lyrics_client_valid(lyric_source_t source,const char *id);
lyric_source_t lyrics_owner(const lyric_bus_t *bus,uint64_t now);
bool lyrics_submit(lyric_bus_t *bus,lyric_source_t source,const char *id,lyric_mode_t mode,const uint8_t *bits,uint64_t now);
bool lyrics_select(lyric_bus_t *bus,lyric_source_t policy,uint64_t now);
#ifdef ESP_PLATFORM
void pet_lyrics_init(void);
bool pet_lyrics_set(lyric_source_t source,const char *id,lyric_mode_t mode,const uint8_t *bits);
bool pet_lyrics_select(lyric_source_t policy);
void pet_lyrics_sources(lyric_source_t *policy,lyric_source_t *owner);
lyric_mode_t pet_lyrics_get(uint8_t *out,uint32_t *revision);
#endif
