#include "include/file_saving.h"
#include "include/command_system.h"
#include "include/binary_io.h"
#include "include/memory.h"
#include "include/raylib.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <winbase.h>
#include <windows.h>
#ifndef MAX_PATH
#define MAX_PATH 1024
#endif

#define IO_STREAM_BUF_SIZE 65536u
#define COPY_CHUNK_SIZE 16384u
#define POINT_BATCH_COUNT  256u
#define NOTEBOOK_MAX_ENTRIES 256
#define MAX_DOC_PAGES 100000
#define MAX_PAGE_LAYERS 1024
#define MAX_STROKE_POINTS (16 * 1024 * 1024)

static size_t BoundedStrLen(const char *s, size_t maxLen){
    size_t len = 0;
    if(!s) return 0;
    while(len< maxLen && s[len]!='\0') len++;
    return len;
}

static void CopyStringSafe(char *dst, size_t dstSize, const char *src){
    if(!dst || dstSize == 0) return;
    size_t len = BoundedStrLen(src, dstSize-1);
    if(len > 0) memcpy(dst, src, len);
    dst[len] = '\0';
}
static inline void PackF32LE(uint8_t out[4], float v){
    uint32_t bits = 0;
    memcpy(&bits, &v, sizeof(bits));
    out[0] = (uint8_t)(bits & 0xFFu);
    out[1] = (uint8_t)((bits >> 8) & 0xFFu);
    out[2] = (uint8_t)((bits >> 16) & 0xFFu);
    out[3] = (uint8_t)((bits >> 24) & 0xFFu);
}

static inline float UnpackF32LE(const uint8_t in[4]){
    uint32_t bits = (uint32_t)in[0] |
        ((uint32_t)in[1] << 8) |
        ((uint32_t)in[2] << 16) |
        ((uint32_t)in[3] << 24);
    float v = 0.0f;
    memcpy(&v, &bits, sizeof(v));
    return v;
}
static bool WriteChunkHeader(FILE *f, const char tag[4], uint32_t size){
    return fwrite(tag, 1, 4, f) == 4 && BinWriteU32(f, size);
}

static void WriteU8(FILE *f, uint8_t v)  { BinWriteU8(f, v); }
static void WriteU32(FILE *f, uint32_t v){ BinWriteU32(f, v); }
static void WriteI32(FILE *f, int32_t v) { BinWriteI32(f, v); }
static void WriteF32(FILE *f, float v)   { BinWriteF32(f, v); }

static bool ReadU32Safe(FILE *f, uint32_t *out) { return BinReadU32(f, out); }
static uint8_t ReadU8(FILE *f)   { uint8_t v = 0;  BinReadU8(f, &v);  return v; }
static uint32_t ReadU32(FILE *f) { uint32_t v = 0; BinReadU32(f, &v); return v; }
static int32_t ReadI32(FILE *f)  { int32_t v = 0;  BinReadI32(f, &v); return v; }
static float ReadF32(FILE *f)    { float v = 0.0f; BinReadF32(f, &v); return v; }

static bool CopyBytes(FILE *src, FILE *dst, uint32_t size){
    char buffer[COPY_CHUNK_SIZE];
    uint32_t remaining = size;
    while(remaining > 0){
        uint32_t toRead = remaining > sizeof(buffer) ? (uint32_t)sizeof(buffer) : remaining;
        size_t n = fread(buffer, 1, toRead, src);
        if  (n==0) return false;
        if(fwrite(buffer, 1, n, dst) != n) return false;
        remaining -=(uint32_t)n;
    }
    return true;
}
static bool WriteChunk(FILE *file, const char tag[4], void *data, uint32_t size) {
    if(!WriteChunkHeader(file, tag, size)) return false;
    if(size > 0 && data != NULL){
        if(fwrite(data, 1, size, file) != size) return false;
    }
    return true;
}

static bool ReplaceFileAtomic(const char *srcPath, const char *dstPath){
    #ifdef _WIN32
        return MoveFileExA(srcPath, dstPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    #else
        return rename(srcPath, dstPath) == 0;
    #endif
}

static bool BuildTempPath(const char *dstPath,char *outPath, size_t outSize){
    int n = snprintf(outPath, outSize, "%.tmp", dstPath);
    return (n > 0 && (size_t)n < outSize);
}
static long GetFileSizeChecked(FILE *f){
    long cur = ftell(f);
    if(cur < 0) return -1;
    if(fseek(f, 0, SEEK_END) != 0) return -1;
    long end = ftell(f);
    if(fseek(f, cur, SEEK_SET) != 0) return -1;
    return end;
}
static bool WritePointsBuffered(FILE *f, const StrokePoint *points, int pointCount){
    if(pointCount <=0) return true;
    if(!points) return false;

    uint8_t batch[POINT_BATCH_COUNT * 12u];
    int offset = 0;
    while(offset < pointCount){
        int chunk = pointCount - offset;
        if(chunk > (int)POINT_BATCH_COUNT) chunk = (int)POINT_BATCH_COUNT;

        for(int i = 0; i < chunk; i++){
            uint8_t *dst = batch + ((size_t)i * 12u);
            PackF32LE(dst+0, points[offset+i].pos.x);
            PackF32LE(dst+4, points[offset+i].pos.y);
            PackF32LE(dst + 8, points[offset+i].pressure);
        }
        size_t bytes = (size_t)chunk * 12u;
        if(fwrite(batch, 1, bytes, f) != bytes) return false;
        offset+= chunk;
    }
    return true;
}

static bool ReadPointsBuffered(FILE *f, StrokePoint *points, int pointCount){
    if(pointCount <=0) return true;

    uint8_t batch[POINT_BATCH_COUNT * 12u];
    int offset = 0;
    while(offset < pointCount){
        int chunk = pointCount - offset;
        if(chunk > (int)POINT_BATCH_COUNT) chunk = (int)POINT_BATCH_COUNT;

        size_t bytes = (size_t)chunk * 12u;
        if(fread(batch, 1, bytes, f) != bytes)return false;

        for(int i = 0; i < chunk;i++){
            const uint8_t *src = batch + ((size_t)i * 12u);
            points[offset + i].pos.x = UnpackF32LE(src + 0);
            points[offset + i].pos.y = UnpackF32LE(src + 4);
            points[offset + i].pressure = UnpackF32LE(src + 8);
        }
        offset += chunk;
    }
    return true;
}

static bool CalcDocumentNTZ4Size(const Document *doc, uint32_t *outSize){
    if(!doc || doc->pageCount < 0) return false;

    //magic number (4) + DOC (34) + BKGD ( 16)
    uint64_t total = 4u + 34u + 16u;

    for(int p = 0; p < doc->pageCount; p++){
        const Page *page = &doc->pages[p];
        if(page->layerCount < 0) return false;
        total += 16u;

        for(int l = 0; l < page->layerCount; l++){
            const Layer *layer = &page->layers[l];
            if(layer->strokeCount < 0) return false;
            total += 13u;

            for(int s = 0; s < layer->strokeCount ; s++){
                const Stroke *stroke = &layer->strokes[s];
                int pts = (stroke->points != NULL && stroke->pointCount > 0) ? stroke->pointCount : 0;
                total += 152u;
                total += 8u + (uint64_t)pts * 12u;
                if(total > UINT32_MAX) return false;
            }
        }

    }
    *outSize = (uint32_t)total;
    return true;
}

static bool SaveDocumentToStream(FILE *file, const Document *doc){
    if(!file || !doc) return false;
    if(fwrite("NTZ4", 1, 4, file) != 4) return false;

    if (!WriteChunkHeader(file, "DOC ", 26u) ||
        !BinWriteF32(file, doc->pageWidth) ||
        !BinWriteF32(file, doc->pageHeight) ||
        !BinWriteI32(file, doc->ppi) ||
        !BinWriteI32(file, doc->pageCount) ||
        !BinWriteI32(file, (int32_t)doc->pattern) ||
        !BinWriteU8(file, doc->enableLayers ? 1u : 0u) ||
        !BinWriteU8(file, doc->pressureEnabled ? 1u : 0u) ||
        !BinWriteF32(file, doc->renderScale)) {
        return false;
    }
    if (!WriteChunkHeader(file, "BKGD", 8u) ||
        !BinWriteU8(file, doc->patternColor.r) ||
        !BinWriteU8(file, doc->patternColor.g) ||
        !BinWriteU8(file, doc->patternColor.b) ||
        !BinWriteU8(file, doc->patternColor.a) ||
        !BinWriteF32(file, doc->patternSpacing)) {
        return false;
    }
    for (int p = 0; p < doc->pageCount; p++) {
        const Page *page = &doc->pages[p];
        if (!WriteChunkHeader(file, "PAGE", 8u) ||
            !BinWriteI32(file, page->layerCount) ||
            !BinWriteI32(file, page->activeLayer)) {
            return false;
        }

        for (int l = 0; l < page->layerCount; l++) {
            const Layer *layer = &page->layers[l];
            if (!WriteChunkHeader(file, "LAYR", 5u) ||
                !BinWriteU8(file, layer->isVisible ? 1u : 0u) ||
                !BinWriteI32(file, layer->strokeCount)) {
                return false;
            }

            for (int s = 0; s < layer->strokeCount; s++) {
                const Stroke *stroke = &layer->strokes[s];
                int pts = (stroke->points != NULL && stroke->pointCount > 0) ? stroke->pointCount : 0;

                char textBuf[128] = {0};
                CopyStringSafe(textBuf, sizeof(textBuf), stroke->text);

                if (!WriteChunkHeader(file, "STRM", 144u) ||
                    !BinWriteI32(file, (int32_t)stroke->type) ||
                    !BinWriteU8(file, stroke->color.r) ||
                    !BinWriteU8(file, stroke->color.g) ||
                    !BinWriteU8(file, stroke->color.b) ||
                    !BinWriteU8(file, stroke->color.a) ||
                    !BinWriteF32(file, stroke->thickness) ||
                    !BinWriteI32(file, pts) ||
                    fwrite(textBuf, 1, sizeof(textBuf), file) != sizeof(textBuf)) {
                    return false;
                }

                if (!WriteChunkHeader(file, "STRP", (uint32_t)((uint64_t)pts * 12u)) ||
                    !WritePointsBuffered(file, stroke->points, pts)) {
                    return false;
                }
            }
        }
    }
    return ferror(file) == 0;
}
static bool EnsurePageCapacity(Document *doc, int needed){
    if(needed <= doc->pageCapacity) return true;
    int newCap = doc->pageCapacity == 0 ? 4 : doc->pageCapacity;
    while (newCap < needed) newCap *=2;
    Page *grown = (Page*)realloc(doc->pages, (size_t)newCap * sizeof(Page));
    if(!grown) return false;
    doc->pages = grown;
    doc->pageCapacity = newCap;
    return true;
}
static bool EnsureLayerCapacity(Page *page, int needed) {
    if (needed <= page->layerCapacity) return true;
    int newCap = page->layerCapacity == 0 ? 4 : page->layerCapacity;
    while (newCap < needed) newCap *= 2;
    Layer *grown = (Layer *)realloc(page->layers, (size_t)newCap * sizeof(Layer));
    if (!grown) return false;
    page->layers = grown;
    page->layerCapacity = newCap;
    return true;
}

static bool EnsureStrokeCapacity(Layer *layer, int needed) {
    if (needed <= layer->capacity) return true;
    int newCap = layer->capacity == 0 ? 32 : layer->capacity;
    while (newCap < needed) newCap *= 2;
    Stroke *grown = (Stroke *)realloc(layer->strokes, (size_t)newCap * sizeof(Stroke));
    if (!grown) return false;
    layer->strokes = grown;
    layer->capacity = newCap;
    return true;
}

static void ResetDocumentFieldsPreservingTextures(Document *doc, Texture2D brushTex, Texture2D pencilTex) {
    *doc = (Document){0};
    doc->brushTex = brushTex;
    doc->pencilTex = pencilTex;
    doc->ppi = 150;
    doc->pattern = BG_BLANK;
    doc->patternColor = (Color){200, 215, 230, 255};
    doc->patternSpacing = 30.0f;
    doc->renderScale = 2.0f;
    doc->pressureEnabled = true;
    doc->notebookIndex = -1;
    CopyStringSafe(doc->documentTitle, sizeof(doc->documentTitle), "Untitled Note");
}

static bool LoadDocumentFromStream(FILE *file, long streamEnd, Document *doc) {
    if (!file || !doc) return false;

    long streamStart = ftell(file);
    if (streamStart < 0 || streamEnd < streamStart || (streamEnd - streamStart) < 4) {
        return false;
    }

    char magic[4] = {0};
    if (fread(magic, 1, 4, file) != 4 || strncmp(magic, "NTZ", 3) != 0) {
        return false;
    }
    if (magic[3] != '2' && magic[3] != '4') {
        return false;
    }

    //reading from temp file so a corrupt file doenst delete the document
    Document temp = {0};
    ResetDocumentFieldsPreservingTextures(&temp, doc->brushTex, doc->pencilTex);

    if (magic[3] == '2') {
        if (!LoadLegacyNTZ2(file, &temp)) {
            FreeDocument(&temp);
            return false;
        }
        ClearCommandHistory();
        FreeDocument(doc);
        *doc = temp;
        return true;
    }

    Page *currentPage = NULL;
    Layer *currentLayer = NULL;
    Stroke *currentStroke = NULL;
    bool ok = true;

    while (ftell(file) < streamEnd) {
        long pos = ftell(file);
        if (pos < 0 || (streamEnd - pos) < 8) break;

        char tag[5] = {0};
        uint32_t chunkSize = 0;
        if (fread(tag, 1, 4, file) != 4 || !BinReadU32(file, &chunkSize)) {
            ok = false;
            break;
        }

        long chunkStart = ftell(file);
        if (chunkStart < 0 || (uint64_t)chunkSize > (uint64_t)(streamEnd - chunkStart)) {
            ok = false;
            break;
        }
        long chunkEnd = chunkStart + (long)chunkSize;

        if (strcmp(tag, "DOC ") == 0) {
            if (chunkSize < 26u) { ok = false; break; }
            int32_t expectedPages = 0;
            int32_t pat = 0;
            uint8_t enLayers = 0;
            uint8_t enPressure = 0;
            float scale = 0.0f;

            if (!BinReadF32(file, &temp.pageWidth) ||
                !BinReadF32(file, &temp.pageHeight) ||
                !BinReadI32(file, &temp.ppi) ||
                !BinReadI32(file, &expectedPages) ||
                !BinReadI32(file, &pat) ||
                !BinReadU8(file, &enLayers) ||
                !BinReadU8(file, &enPressure) ||
                !BinReadF32(file, &scale)) {
                ok = false;
                break;
            }
            if (!isfinite(temp.pageWidth) || temp.pageWidth <= 0.0f ||
                !isfinite(temp.pageHeight) || temp.pageHeight <= 0.0f) {
                ok = false;
                break;
            }
            temp.pattern = (BgPattern)pat;
            temp.enableLayers = enLayers != 0;
            temp.pressureEnabled = enPressure != 0;
            temp.renderScale = (isfinite(scale) && scale > 0.0f) ? scale : 2.0f;

            if (expectedPages > 0 && expectedPages <= MAX_DOC_PAGES) {
                (void)EnsurePageCapacity(&temp, expectedPages);
            }
        } else if (strcmp(tag, "BKGD") == 0) {
            if (chunkSize < 8u) { ok = false; break; }
            if (!BinReadU8(file, &temp.patternColor.r) ||
                !BinReadU8(file, &temp.patternColor.g) ||
                !BinReadU8(file, &temp.patternColor.b) ||
                !BinReadU8(file, &temp.patternColor.a) ||
                !BinReadF32(file, &temp.patternSpacing)) {
                ok = false;
                break;
            }
            if (!isfinite(temp.patternSpacing) || temp.patternSpacing <= 0.0f) {
                temp.patternSpacing = 30.0f;
            }
        } else if (strcmp(tag, "PAGE") == 0) {
            if (chunkSize < 8u) { ok = false; break; }
            int32_t expectedLayers = 0;
            int32_t activeLayer = 0;
            if (!BinReadI32(file, &expectedLayers) || !BinReadI32(file, &activeLayer)) {
                ok = false;
                break;
            }
            if (!EnsurePageCapacity(&temp, temp.pageCount + 1)) {
                ok = false;
                break;
            }
            currentPage = &temp.pages[temp.pageCount];
            *currentPage = (Page){0};
            currentPage->activeLayer = activeLayer;
            currentLayer = NULL;
            currentStroke = NULL;
            temp.pageCount++;

            if (expectedLayers > 0 && expectedLayers <= MAX_PAGE_LAYERS) {
                (void)EnsureLayerCapacity(currentPage, expectedLayers);
            }
        } else if (strcmp(tag, "LAYR") == 0) {
            if (chunkSize < 5u) { ok = false; break; }
            if (currentPage) {
                uint8_t vis = 1;
                int32_t expectedStrokes = 0;
                if (!BinReadU8(file, &vis) || !BinReadI32(file, &expectedStrokes)) {
                    ok = false;
                    break;
                }
                if (!EnsureLayerCapacity(currentPage, currentPage->layerCount + 1)) {
                    ok = false;
                    break;
                }
                currentLayer = &currentPage->layers[currentPage->layerCount];
                *currentLayer = (Layer){0};
                currentLayer->isVisible = vis != 0;
                currentStroke = NULL;
                currentPage->layerCount++;


                long rem = streamEnd - chunkEnd;
                long maxPossible = (rem > 0) ? (rem / 160L) : 0L;
                if (expectedStrokes > 0 && (long)expectedStrokes <= maxPossible) {
                    (void)EnsureStrokeCapacity(currentLayer, expectedStrokes);
                }
            }
        } else if (strcmp(tag, "STRM") == 0) {
            if (chunkSize < 144u) { ok = false; break; }
            if (currentLayer) {
                int32_t stype = 0;
                int32_t ptCount = 0;
                if (!EnsureStrokeCapacity(currentLayer, currentLayer->strokeCount + 1)) {
                    ok = false;
                    break;
                }
                currentStroke = &currentLayer->strokes[currentLayer->strokeCount];
                *currentStroke = (Stroke){0};

                if (!BinReadI32(file, &stype) ||
                    !BinReadU8(file, &currentStroke->color.r) ||
                    !BinReadU8(file, &currentStroke->color.g) ||
                    !BinReadU8(file, &currentStroke->color.b) ||
                    !BinReadU8(file, &currentStroke->color.a) ||
                    !BinReadF32(file, &currentStroke->thickness) ||
                    !BinReadI32(file, &ptCount) ||
                    fread(currentStroke->text, 1, sizeof(currentStroke->text), file) != sizeof(currentStroke->text)) {
                    ok = false;
                    break;
                }
                currentStroke->type = (BrushType)stype;
                currentStroke->text[sizeof(currentStroke->text) - 1] = '\0';
                currentStroke->pointCount = (ptCount > 0 && ptCount <= MAX_STROKE_POINTS) ? ptCount : 0;
                currentStroke->capacity = 0;
                currentStroke->points = NULL;
                currentStroke->hasBounds = false;
                currentLayer->strokeCount++;
            }
        } else if (strcmp(tag, "STRP") == 0) {
            if (currentStroke && currentStroke->pointCount > 0) {
                uint64_t expectedBytes = (uint64_t)currentStroke->pointCount * 12u;
                if (expectedBytes > chunkSize) {
                    ok = false;
                    break;
                }
                currentStroke->points = (StrokePoint *)malloc((size_t)currentStroke->pointCount * sizeof(StrokePoint));
                if (!currentStroke->points) {
                    ok = false;
                    break;
                }
                if (!ReadPointsBuffered(file, currentStroke->points, currentStroke->pointCount)) {
                    free(currentStroke->points);
                    currentStroke->points = NULL;
                    currentStroke->pointCount = 0;
                    ok = false;
                    break;
                }
                currentStroke->capacity = currentStroke->pointCount;
            }
        }

        if (fseek(file, chunkEnd, SEEK_SET) != 0) {
            ok = false;
            break;
        }
    }

    if (!ok) {
        FreeDocument(&temp);
        return false;
    }


    for (int p = 0; p < temp.pageCount; p++) {
        Page *pg = &temp.pages[p];
        if (pg->layerCount <= 0) {
            pg->activeLayer = 0;
        } else if (pg->activeLayer < 0) {
            pg->activeLayer = 0;
        } else if (pg->activeLayer >= pg->layerCount) {
            pg->activeLayer = pg->layerCount - 1;
        }
        for (int l = 0; l < pg->layerCount; l++) {
            Layer *ly = &pg->layers[l];
            for (int s = 0; s < ly->strokeCount; s++) {
                if (!ly->strokes[s].points) {
                    ly->strokes[s].pointCount = 0;
                    ly->strokes[s].capacity = 0;
                }
            }
        }
    }

    ClearCommandHistory();
    FreeDocument(doc);
    *doc = temp;
    RebakeAllLayers(doc);
    doc->activePage = 0;
    return true;
}
void SaveDocumentBinary(const char *filename, Document *doc){
    if (!filename || !doc) return;

    char tempPath[MAX_PATH];
    bool useAtomicTemp = BuildTempPath(filename, tempPath, sizeof(tempPath));
    const char *writePath = useAtomicTemp ? tempPath : filename;

    FILE *file = fopen(writePath, "wb");
    if (!file) return;
    setvbuf(file, NULL, _IOFBF, IO_STREAM_BUF_SIZE);

    bool ok = SaveDocumentToStream(file, doc);
    if (fclose(file) != 0) ok = false;

    if (useAtomicTemp) {
        if (!ok || !ReplaceFileAtomic(tempPath, filename)) {
            remove(tempPath);
        }
    }
}
bool LoadDocumentBinary(const char *filename, Document *doc){
    if (!filename || !doc) return false;

    FILE *file = fopen(filename, "rb");
    if (!file) return false;
    setvbuf(file, NULL, _IOFBF, IO_STREAM_BUF_SIZE);

    long fileLen = GetFileSizeChecked(file);
    bool ok = (fileLen >= 4) && LoadDocumentFromStream(file, fileLen, doc);
    fclose(file);
    return ok;
}
NotebookIndex ScanNotebook(const char *filename){
    NotebookIndex idx = {0};
    if (!filename) return idx;
    FILE *file = fopen(filename, "rb");
    if(!file) return idx;
    setvbuf(file, NULL, _IOFBF, IO_STREAM_BUF_SIZE);
    long fileLen = GetFileSizeChecked(file);
    if (fileLen < 4) {
        fclose(file);
        return idx;
    }
    char magic[4] = {0};
    if(fread(magic, 1, 4, file) != 4 || memcmp(magic, "NTZB", 4) != 0) {
        fclose(file);
        return idx;
    }

    char tempTitle[64] = "Untitled Note";

    while (idx.count < NOTEBOOK_MAX_ENTRIES) {
        long pos = ftell(file);
        if (pos < 0 || (fileLen - pos) < 8) break;

        char tag[5] = {0};
        uint32_t size = 0;
        if (fread(tag, 1, 4, file) != 4 || !BinReadU32(file, &size)) break;

        long chunkStart = ftell(file);
        if (chunkStart < 0 || (uint64_t)size > (uint64_t)(fileLen - chunkStart)) break;
        long chunkEnd = chunkStart + (long)size;

        if (strcmp(tag, "TITL") == 0) {
            uint32_t readSize = size < 63u ? size : 63u;
            if (readSize > 0 && fread(tempTitle, 1, readSize, file) != readSize) break;
            tempTitle[readSize] = '\0';
        } else if (strcmp(tag, "FILE") == 0) {
            NotebookEntry *entry = &idx.entries[idx.count];
            CopyStringSafe(entry->title, sizeof(entry->title), tempTitle);
            entry->fileOffset = chunkStart;
            entry->fileSize = size;

            if (size >= 38u) {
                char ntzMagic[4] = {0};
                char docTag[4] = {0};
                uint32_t docSize = 0;
                int32_t ppi = 0;
                if (fread(ntzMagic, 1, 4, file) == 4 && memcmp(ntzMagic, "NTZ4", 4) == 0 &&
                    fread(docTag, 1, 4, file) == 4 && memcmp(docTag, "DOC ", 4) == 0 &&
                    BinReadU32(file, &docSize) && docSize >= 26u) {

                    (void)BinReadF32(file, &entry->w);
                    (void)BinReadF32(file, &entry->h);
                    (void)BinReadI32(file, &ppi);
                    (void)BinReadI32(file, &entry->pageCount);
                }
            }

            idx.count++;
            CopyStringSafe(tempTitle, sizeof(tempTitle), "Untitled Note");
        }

        if (fseek(file, chunkEnd, SEEK_SET) != 0) break;
        }
    fclose(file);
    return idx;
}
bool LoadLegacyNTZ2(FILE *file, Document *doc){
    size_t bytes_read;
    bytes_read = fread(&doc->pageWidth, sizeof(float),1,file);
    bytes_read = fread(&doc->pageHeight, sizeof(float), 1, file);
    bytes_read = fread(&doc->ppi, sizeof(int), 1, file);

    int totalPages = 0;
    bytes_read = fread(&totalPages, sizeof(int), 1, file);
    bytes_read = fread(&doc->pattern, sizeof(int),1,file);
    bytes_read = fread(&doc->enableLayers, sizeof(bool),1,file);

    bytes_read = fread(&doc->renderScale, sizeof(float), 1, file);

    bytes_read = fread(&doc->pressureEnabled, sizeof(bool),1,file);

    for(int p = 0; p < totalPages; p++){
        AddPageToDocument(doc);
        Page *page = &doc->pages[p];

        FreePage(page);
        page->layerCount = 0;
        page->layerCapacity = 0;
        page->layers = NULL;

        bytes_read = fread(&page->layerCount, sizeof(int),1,file);
        bytes_read = fread(&page->activeLayer, sizeof(int), 1, file);

        page->layerCapacity = page->layerCount;
        page->layers = (Layer *)malloc(page->layerCapacity * sizeof(Layer));

        for(int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];
            layer->capacity = 0;
            layer->strokes = NULL;
            layer->tiles = NULL;
            layer->gridCols = 0;
            layer->gridRows = 0;
            bytes_read = fread(&layer->isVisible, sizeof(bool),1,file);
            bytes_read = fread(&layer->strokeCount, sizeof(int), 1, file);

            layer->capacity = layer->strokeCount;
            if(layer->capacity > 0)
                layer->strokes = (Stroke *)malloc(layer->capacity * sizeof(Stroke));

            for(int s = 0; s < layer->strokeCount; s++){
                Stroke stroke = {0};
                bytes_read = fread(&stroke.type, sizeof(int), 1, file);
                bytes_read = fread(&stroke.color, sizeof(Color),1,file);
                bytes_read = fread(&stroke.thickness, sizeof(float),1,file);
                bytes_read = fread(&stroke.pointCount, sizeof(int),1,file);
                stroke.capacity = stroke.pointCount;
                stroke.points = (StrokePoint *)malloc(stroke.capacity * sizeof(StrokePoint));
                bytes_read = fread(stroke.points, sizeof(StrokePoint), stroke.pointCount, file);

                stroke.hasBounds = false; // Fix și aici

                layer->strokes[s] = stroke;
            }
        }
    }

    RebakeAllLayers(doc);

    doc->activePage = 0;
    return true;
}
#ifdef __linux__
static const char *RunZenityDialog(const char *cmd, const char *requiredExt,
                                   char *outBuf, size_t outBufSize) {
    outBuf[0] = '\0';
    FILE *pipe = popen(cmd, "r");
    if (!pipe) return NULL;

    if (fgets(outBuf, (int)outBufSize, pipe) != NULL) {
        outBuf[strcspn(outBuf, "\r\n")] = '\0';
    }
    int status = pclose(pipe);
    if (status != 0 || outBuf[0] == '\0') {
        outBuf[0] = '\0';
        return NULL;
    }

    if (requiredExt && requiredExt[0] != '\0') {
        size_t len = strlen(outBuf);
        size_t extLen = strlen(requiredExt);
        if (len < extLen || strcmp(outBuf + len - extLen, requiredExt) != 0) {
            if (len + extLen + 1 <= outBufSize) {
                strcat(outBuf, requiredExt);
            }
        }
    }
    return outBuf;
}
#endif
const char *ShowSaveFileDialog(){
#ifdef _WIN32
    static char filename[MAX_PATH] = "";
    OPENFILENAME ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFilter = "Notitze Files (*.ntz)\0*.ntz\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "ntz";
    return GetSaveFileNameA(&ofn) ? filename : NULL;
#elif defined(__linux__)
    static char filename[1024];
    return RunZenityDialog(
            "zenity --file-selection --save --confirm-overwrite --title=\"Save Document\" --file-filter=\"*.ntz\" 2>/dev/null",
            ".ntz", filename, sizeof(filename));
#else
    return NULL;
#endif
}

const char* ShowOpenFileDialog() {
#ifdef _WIN32
    static char filename[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFilter = "Notitze Files (*.ntz)\0*.ntz\0All Files (*.*)\0*.*\0";    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrDefExt = "ntz";

    return GetOpenFileNameA(&ofn) ? filename : NULL;
#elif defined(__linux__)
    static char filename[1024];
    return RunZenityDialog(
            "zenity --file-selection --title=\"Open Document\" --file-filter=\"*.ntz\" 2>/dev/null",
            NULL, filename, sizeof(filename));


#else
    return NULL;
#endif
}
const char *ShowExportPNGDialog(void) {
#ifdef _WIN32
    static char filename[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFilter = "PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "png";
    return GetSaveFileNameA(&ofn) ? filename : NULL;
#elif defined(__linux__)
    static char filename[1024];
    return RunZenityDialog(
        "zenity --file-selection --save --confirm-overwrite --title=\"Export PNG\" --file-filter=\"*.png\" 2>/dev/null",
        ".png", filename, sizeof(filename));
#else
    return NULL;
#endif
}


void LoadFromNotebook(const char *notebookPath, int index, Document *doc) {
    if (!notebookPath || !doc) return;
    NotebookIndex idx = ScanNotebook(notebookPath);
    if (index < 0 || index >= idx.count) return;

    FILE *nb = fopen(notebookPath, "rb");
    if (!nb) return;
    setvbuf(nb, NULL, _IOFBF, IO_STREAM_BUF_SIZE);

    long offset = idx.entries[index].fileOffset;
    long end = offset + (long)idx.entries[index].fileSize;
    if (fseek(nb, offset, SEEK_SET) == 0 && LoadDocumentFromStream(nb, end, doc)) {
        doc->notebookIndex = index;
        CopyStringSafe(doc->documentTitle, sizeof(doc->documentTitle), idx.entries[index].title);
    }
    fclose(nb);
}

static bool OpenNotebookRewrite(const char *notebookPath, char *rewritePath, size_t rewriteSize, FILE **outOld, FILE **outNew, long *outFileLen) {
    if (!BuildTempPath(notebookPath, rewritePath, rewriteSize)) {
        CopyStringSafe(rewritePath, rewriteSize, "temp_rewrite.ntzbook");
    }

    FILE *oldNb = fopen(notebookPath, "rb");
    if (!oldNb) return false;
    setvbuf(oldNb, NULL, _IOFBF, IO_STREAM_BUF_SIZE);

    long fileLen = GetFileSizeChecked(oldNb);
    if (fileLen < 4 || fseek(oldNb, 4, SEEK_SET) != 0) {
        fclose(oldNb);
        return false;
    }

    FILE *newNb = fopen(rewritePath, "wb");
    if (!newNb) {
        fclose(oldNb);
        return false;
    }
    setvbuf(newNb, NULL, _IOFBF, IO_STREAM_BUF_SIZE);

    if (fwrite("NTZB", 1, 4, newNb) != 4) {
        fclose(oldNb);
        fclose(newNb);
        remove(rewritePath);
        return false;
    }

    *outOld = oldNb;
    *outNew = newNb;
    *outFileLen = fileLen;
    return true;
}

static void FinishNotebookRewrite(FILE *oldNb, FILE *newNb, bool ok,const char *rewritePath, const char *notebookPath) {
    fclose(oldNb);
    if (fclose(newNb) != 0) ok = false;
    if (!ok || !ReplaceFileAtomic(rewritePath, notebookPath)) {
        remove(rewritePath);
    }
}
void SaveToNotebook(const char *notebookPath, Document *doc) {
    if (!notebookPath || !doc) return;

    uint32_t newFileSize = 0;
    if (!CalcDocumentNTZ4Size(doc, &newFileSize)) return;

    NotebookIndex idx = ScanNotebook(notebookPath);

    if (doc->notebookIndex >= 0 && doc->notebookIndex < idx.count) {
        char rewritePath[MAX_PATH];
        FILE *oldNb = NULL;
        FILE *newNb = NULL;
        long fileLen = 0;
        if (!OpenNotebookRewrite(notebookPath, rewritePath, sizeof(rewritePath),
                                 &oldNb, &newNb, &fileLen)) return;

        bool ok = true;
        int currentIndex = 0;
        while (currentIndex < idx.count) {
            long pos = ftell(oldNb);
            if (pos < 0 || (fileLen - pos) < 8) break;

            char tag[5] = {0};
            uint32_t size = 0;
            if (fread(tag, 1, 4, oldNb) != 4 || !BinReadU32(oldNb, &size)) {
                ok = false;
                break;
            }
            long chunkStart = ftell(oldNb);
            if (chunkStart < 0 || (uint64_t)size > (uint64_t)(fileLen - chunkStart)) {
                ok = false;
                break;
            }

            if (currentIndex == doc->notebookIndex) {
                if (strcmp(tag, "TITL") == 0) {
                    size_t titleLen = BoundedStrLen(doc->documentTitle, sizeof(doc->documentTitle) - 1);
                    if (!WriteChunk(newNb, "TITL", doc->documentTitle, (uint32_t)titleLen)) {
                        ok = false;
                        break;
                    }
                } else if (strcmp(tag, "FILE") == 0) {
                    if (!WriteChunkHeader(newNb, "FILE", newFileSize) ||
                        !SaveDocumentToStream(newNb, doc)) {
                        ok = false;
                        break;
                    }
                    currentIndex++;
                }
            } else {
                if (!WriteChunkHeader(newNb, tag, size) ||
                    !CopyBytes(oldNb, newNb, size)) {
                    ok = false;
                    break;
                }
                if (strcmp(tag, "FILE") == 0) currentIndex++;
            }

            if (fseek(oldNb, chunkStart + (long)size, SEEK_SET) != 0) {
                ok = false;
                break;
            }
        }

        FinishNotebookRewrite(oldNb, newNb, ok, rewritePath, notebookPath);
    } else {
        if (idx.count >= NOTEBOOK_MAX_ENTRIES) return;

        bool needsHeader = true;
        FILE *check = fopen(notebookPath, "rb");
        if (check) {
            long sz = GetFileSizeChecked(check);
            needsHeader = (sz <= 0);
            fclose(check);
        }

        FILE *nb = fopen(notebookPath, needsHeader ? "wb" : "ab");
        if (!nb) return;
        setvbuf(nb, NULL, _IOFBF, IO_STREAM_BUF_SIZE);

        bool ok = true;
        if (needsHeader && fwrite("NTZB", 1, 4, nb) != 4) {
            ok = false;
        }

        size_t titleLen = BoundedStrLen(doc->documentTitle, sizeof(doc->documentTitle) - 1);
        if (titleLen == 0) {
            CopyStringSafe(doc->documentTitle, sizeof(doc->documentTitle), "Untitled");
            titleLen = 8;
        }

        if (ok && (!WriteChunk(nb, "TITL", doc->documentTitle, (uint32_t)titleLen) ||
                   !WriteChunkHeader(nb, "FILE", newFileSize) ||
                   !SaveDocumentToStream(nb, doc))) {
            ok = false;
        }

        if (fclose(nb) != 0) ok = false;
        if (ok) {
            doc->notebookIndex = idx.count;
        }
    }
}

void DeleteFromNotebook(const char *notebookPath, int targetIndex) {
    if (!notebookPath) return;
    NotebookIndex idx = ScanNotebook(notebookPath);
    if (targetIndex < 0 || targetIndex >= idx.count) return;

    char rewritePath[MAX_PATH];
    FILE *oldNb = NULL;
    FILE *newNb = NULL;
    long fileLen = 0;
    if (!OpenNotebookRewrite(notebookPath, rewritePath, sizeof(rewritePath),
                             &oldNb, &newNb, &fileLen)) return;

    bool ok = true;
    int currentIndex = 0;
    while (currentIndex < idx.count) {
        long pos = ftell(oldNb);
        if (pos < 0 || (fileLen - pos) < 8) break;

        char tag[5] = {0};
        uint32_t size = 0;
        if (fread(tag, 1, 4, oldNb) != 4 || !BinReadU32(oldNb, &size)) {
            ok = false;
            break;
        }
        long chunkStart = ftell(oldNb);
        if (chunkStart < 0 || (uint64_t)size > (uint64_t)(fileLen - chunkStart)) {
            ok = false;
            break;
        }

        if (currentIndex == targetIndex) {
            if (strcmp(tag, "FILE") == 0) currentIndex++;
        } else {
            if (!WriteChunkHeader(newNb, tag, size) ||
                !CopyBytes(oldNb, newNb, size)) {
                ok = false;
                break;
            }
            if (strcmp(tag, "FILE") == 0) currentIndex++;
        }

        if (fseek(oldNb, chunkStart + (long)size, SEEK_SET) != 0) {
            ok = false;
            break;
        }
    }

    FinishNotebookRewrite(oldNb, newNb, ok, rewritePath, notebookPath);
}

void RenameInNotebook(const char *notebookPath, int targetIndex, const char *newTitle) {
    if (!notebookPath || !newTitle) return;
    NotebookIndex idx = ScanNotebook(notebookPath);
    if (targetIndex < 0 || targetIndex >= idx.count) return;

    char rewritePath[MAX_PATH];
    FILE *oldNb = NULL;
    FILE *newNb = NULL;
    long fileLen = 0;
    if (!OpenNotebookRewrite(notebookPath, rewritePath, sizeof(rewritePath),
                             &oldNb, &newNb, &fileLen)) return;

    bool ok = true;
    int currentIndex = 0;
    while (currentIndex < idx.count) {
        long pos = ftell(oldNb);
        if (pos < 0 || (fileLen - pos) < 8) break;

        char tag[5] = {0};
        uint32_t size = 0;
        if (fread(tag, 1, 4, oldNb) != 4 || !BinReadU32(oldNb, &size)) {
            ok = false;
            break;
        }
        long chunkStart = ftell(oldNb);
        if (chunkStart < 0 || (uint64_t)size > (uint64_t)(fileLen - chunkStart)) {
            ok = false;
            break;
        }

        if (currentIndex == targetIndex && strcmp(tag, "TITL") == 0) {
            size_t titleLen = BoundedStrLen(newTitle, 63u);
            if (!WriteChunk(newNb, "TITL", (void*)newTitle, (uint32_t)titleLen)) {
                ok = false;
                break;
            }
        } else {
            if (!WriteChunkHeader(newNb, tag, size) ||
                !CopyBytes(oldNb, newNb, size)) {
                ok = false;
                break;
            }
            if (strcmp(tag, "FILE") == 0) currentIndex++;
        }

        if (fseek(oldNb, chunkStart + (long)size, SEEK_SET) != 0) {
            ok = false;
            break;
        }
    }

    FinishNotebookRewrite(oldNb, newNb, ok, rewritePath, notebookPath);
}
