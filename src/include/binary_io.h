#ifndef BINARY_IO_H
#define BINARY_IO_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline bool BinWriteU8(FILE *f, uint8_t v){
    return fwrite(&v, 1, 1, f) == 1;
}
static inline bool BinWriteU32(FILE*f, uint32_t v){
    uint8_t b[4] = {
        (uint8_t)(v & 0xFFu),
        (uint8_t)((v >> 8) & 0xFFu),
        (uint8_t)((v >> 16) & 0xFFu),
        (uint8_t)((v >> 24) & 0xFFu)
    };
    return fwrite(b, 1, 4, f) == 4;
}
static inline bool BinWriteI32(FILE *f, int32_t v){
    return BinWriteU32(f, (uint32_t)v);
}
static inline bool BinWriteF32(FILE *f, float v){
    uint32_t bits = 0;
    memcpy(&bits, &v, sizeof(bits));
    return BinWriteU32(f, bits);
}

static inline bool BinReadU8(FILE *f, uint8_t *out){
    return fread(out, 1, 1, f) == 1;
}

static inline bool BinReadU32(FILE *f, uint32_t *out){
    uint8_t b[4];
    if(fread(b,1,4,f)!=4) return false;
    *out = (uint32_t)b[0] |
        ((uint32_t)b[1] << 8) |
        ((uint32_t)b[2] << 16) |
        ((uint32_t)b[3] << 24);
    return true;
}
static inline bool BinReadI32(FILE *f, int32_t *out){
    uint32_t v = 0;
    if(!BinReadU32(f, &v)) return false;
    *out = (int32_t)v;
    return true;
}

static inline bool BinReadF32(FILE *f, float *out){
    uint32_t bits = 0;
    if(!BinReadU32(f, &bits)) return false;
    memcpy(out, &bits, sizeof(*out));
    return true;
}
#endif
