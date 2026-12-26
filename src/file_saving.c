#include "include/file_saving.h"
#include "include/command_system.h"
#include "include/memory.h"
#include "include/raylib.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <winbase.h>
#ifndef MAX_PATH
#define MAX_PATH 1024
#endif

static void WriteU8(FILE *f, uint8_t v){
    fwrite(&v,1, 1, f);
}
static void WriteU32(FILE*f, uint32_t v){
    uint8_t b[4] = {
        v & 0xFF,
        (v >> 8) & 0xFF,
        (v >> 16) & 0xFF,
        (v >> 24) & 0xFF
    };
    fwrite(b, 1, 4, f);
}
static void WriteI32(FILE *f, int32_t v){
    WriteU32(f, (uint32_t)v);
}
static void WriteF32(FILE *f, float v){
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    WriteU32(f, bits);
}

static uint8_t ReadU8(FILE *f){
    uint8_t v = 0;
    fread(&v, 1, 1, f);
    return v;
}
static uint32_t ReadU32(FILE *f){
    uint8_t b[4] = {0};
    fread(b, 1, 4, f);
    return (uint32_t)b[0] |
        ((uint32_t)b[1] << 8) |
        ((uint32_t)b[2] << 16) |
        ((uint32_t)b[3] << 24);
}
static bool ReadU32Safe(FILE *f, uint32_t *out){
    uint8_t b[4];
    if(fread(b,1,4,f) != 4) return false;
    *out = (uint32_t)b[0] |
        ((uint32_t)b[1] << 8) |
        ((uint32_t)b[2] << 16) |
        ((uint32_t)b[3] << 24);
    return true;
}
static int32_t ReadI32(FILE *f){
    return (int32_t)ReadU32(f);
}
static float ReadF32(FILE *f){
    uint32_t bits = ReadU32(f);
    float v = 0.0f;
    memcpy(&v, &bits, sizeof(v));
    return v;
}
static void CopyBytes(FILE *src, FILE *dst, uint32_t size){
    char buffer[4096];
    uint32_t remaining = size;
    while(remaining > 0){
        uint32_t toRead = remaining > sizeof(buffer) ? sizeof(buffer) : remaining;
        size_t n = fread(buffer, 1, toRead, src);
        if  (n==0) break;
        fwrite(buffer, 1, n, dst);
        remaining -=(uint32_t)n;
    }
}
static void WriteChunk(FILE *file, const char tag[4], void *data, uint32_t size) {
    fwrite(tag, 1, 4, file);
    WriteU32(file, size);
    if (size > 0 && data != NULL)
        fwrite(data, 1, size, file);
}

static bool ReplaceFileAtomic(const char *srcPath, const char *dstPath){
    #ifdef _WIN32
        return MoveFileExA(srcPath, dstPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    #else
        return rename(srcPath, dstPath) == 0;
    #endif
}
void SaveDocumentBinary(const char *filename, Document *doc){
    FILE *file = fopen(filename, "wb");
    if(!file) return;

    fwrite("NTZ4", 1, 4, file);

    // DOC chunk 26 bytes
    fwrite("DOC ", 1, 4, file);
    WriteU32(file, 26);
    WriteF32(file, doc->pageWidth);
    WriteF32(file, doc->pageHeight);
    WriteI32(file, doc->ppi);
    WriteI32(file, doc->pageCount);
    WriteI32(file, (int32_t)doc->pattern);
    WriteU8(file, doc->enableLayers ? 1 : 0);
    WriteU8(file, doc->pressureEnabled ? 1 : 0);
    WriteF32(file, doc->renderScale);

    // BKGD chunk 8 bytes
    fwrite("BKGD", 1, 4, file);
    WriteU32(file, 8);
    WriteU8(file, doc->patternColor.r);
    WriteU8(file, doc->patternColor.g);
    WriteU8(file, doc->patternColor.b);
    WriteU8(file, doc->patternColor.a);
    WriteF32(file, doc->patternSpacing);

    for(int p = 0; p < doc->pageCount; p++){
        Page *page = &doc->pages[p];

        //PAGE chunk 8 bytes
        fwrite("PAGE", 1, 4, file);
        WriteU32(file, 8);
        WriteI32(file, page->layerCount);
        WriteI32(file, page->activeLayer);

        for(int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];

            //LAYR chunk 5 bytes
            fwrite("LAYR", 1, 4, file);
            WriteU32(file, 5);
            WriteU8(file, layer->isVisible ? 1 : 0);
            WriteI32(file, layer->strokeCount);

            for(int s = 0; s < layer->strokeCount; s++){
                Stroke *stroke = &layer->strokes[s];

                //STRM chunk 144 bytes
                fwrite("STRM", 1, 4, file);
                WriteU32(file, 144);
                WriteI32(file, (int32_t)stroke->type);
                WriteU8(file, stroke->color.r);
                WriteU8(file, stroke->color.g);
                WriteU8(file, stroke->color.b);
                WriteU8(file, stroke->color.a);
                WriteF32(file, stroke->thickness);
                WriteI32(file, stroke->pointCount);

                char textBuf[128] = {0};
                strncpy(textBuf, stroke->text, 127);
                fwrite(textBuf, 1, 128, file);

                //STRP chunk pointCount * 12 bytes
                fwrite("STRP",1,4, file);
                WriteU32(file, (uint32_t)(stroke->pointCount * 12));
                for(int i = 0; i < stroke->pointCount; i++){
                    WriteF32(file, stroke->points[i].pos.x);
                    WriteF32(file, stroke->points[i].pos.y);
                    WriteF32(file, stroke->points[i].pressure);
                }
            }
        }
    }
    fclose(file);
}
bool LoadDocumentBinary(const char *filename, Document *doc){
    FILE *file = fopen(filename, "rb");
    if(!file) return false;

    char magic[5] = {0};
    if(fread(magic, 1, 4, file) != 4 || strncmp(magic, "NTZ", 3) != 0){
        fclose(file);
        return false;
    }

    Texture2D tempBrush = doc->brushTex;
    Texture2D tempPencil = doc->pencilTex;

    ClearCommandHistory();
    FreeDocument(doc);
    doc->brushTex = tempBrush;
    doc->pencilTex = tempPencil;

    if(magic[3] == '2'){
        bool success = LoadLegacyNTZ2(file, doc);
        fclose(file);
        return success;
    }

    Page *currentPage = NULL;
    Layer *currentLayer = NULL;
    Stroke *currentStroke = NULL;

    while (!feof(file)){
        char tag[5] = {0};
        if(fread(tag, 1, 4, file) != 4) break;

        uint32_t chunkSize = ReadU32(file);
        long chunkEnd = ftell(file) + chunkSize;

        if(strcmp(tag, "DOC ") == 0){
            doc->pageWidth = ReadF32(file);
            doc->pageHeight = ReadF32(file);
            doc->ppi = ReadI32(file);
            (void)ReadI32(file); //pagecount (pages are added as PAGE chunks)
            doc->pattern = (BgPattern)ReadI32(file);
            doc->enableLayers = ReadU8(file) != 0;
            doc->pressureEnabled = ReadU8(file) != 0;
            float scale = ReadF32(file);
            doc->renderScale = (scale >0.0f) ? scale : 2.0f;
        }
        else if (strcmp(tag, "BKGD") == 0){
            doc->patternColor.r = ReadU8(file);
            doc->patternColor.g = ReadU8(file);
            doc->patternColor.b = ReadU8(file);
            doc->patternColor.a = ReadU8(file);
            doc->patternSpacing = ReadF32(file);
        }
        else if(strcmp(tag, "PAGE") == 0){
            AddPageToDocument(doc);
            currentPage = &doc->pages[doc->pageCount - 1];
            FreePage(currentPage);
            currentPage->layerCount = 0;
            currentPage->layerCapacity = 0;
            currentPage->layers = NULL;

            (void)ReadI32(file); // layerCount (layers are added as LAYR chunks)
            currentPage->activeLayer = ReadI32(file);
        }
        else if(strcmp(tag, "LAYR") == 0){
            if(!currentPage){
                fseek(file, chunkEnd, SEEK_SET);
                continue;
            }
            if(currentPage->layerCount >= currentPage->layerCapacity){
                currentPage->layerCapacity = currentPage->layerCapacity == 0 ? 4 : currentPage->layerCapacity * 2;
                currentPage->layers = (Layer *)realloc(currentPage->layers, currentPage->layerCapacity * sizeof(Layer));
            }

            currentLayer = &currentPage->layers[currentPage->layerCount];
            *currentLayer = (Layer){0};
            currentLayer->isVisible = ReadU8(file) !=0;
            (void)ReadI32(file); //strokeCount
            currentPage->layerCount++;
        }
        else if(strcmp(tag, "STRM") == 0){
            if(!currentLayer){
                fseek(file, chunkEnd, SEEK_SET);
                continue;
            }
            if(currentLayer->strokeCount >= currentLayer->capacity){
                currentLayer->capacity = currentLayer->capacity == 0 ? 32 : currentLayer->capacity * 2;
                currentLayer->strokes = (Stroke *)realloc(currentLayer->strokes, currentLayer->capacity * sizeof(Stroke));

            }

            currentStroke = &currentLayer->strokes[currentLayer->strokeCount];
            *currentStroke = (Stroke){0};

            currentStroke->type = (BrushType)ReadI32(file);
            currentStroke->color.r = ReadU8(file);
            currentStroke->color.g = ReadU8(file);
            currentStroke->color.b = ReadU8(file);
            currentStroke->color.a = ReadU8(file);
            currentStroke->thickness = ReadF32(file);
            currentStroke->pointCount = ReadI32(file);

            fread(currentStroke->text, 1,128, file);
            currentStroke->text[127] = '\0';

            currentStroke->capacity = currentStroke->pointCount;
            currentStroke->points = NULL;
            currentStroke->hasBounds = false;

            currentLayer->strokeCount++;
        }
        else if(strcmp(tag, "STRP") == 0){
            if(currentStroke && currentStroke->pointCount > 0){
                currentStroke->points = (StrokePoint*)malloc(currentStroke->pointCount * sizeof(StrokePoint));
                for(int i = 0; i < currentStroke->pointCount; i++){
                    currentStroke->points[i].pos.x = ReadF32(file);
                    currentStroke->points[i].pos.y = ReadF32(file);
                    currentStroke->points[i].pressure = ReadF32(file);
                }
            }
        }
        fseek(file, chunkEnd, SEEK_SET);
    }
    RebakeAllLayers(doc);
    doc->activePage = 0;
    fclose(file);
    return true;
}
NotebookIndex ScanNotebook(const char *filename){
    NotebookIndex idx = {0};
    FILE *file = fopen(filename, "rb");
    if(!file) return idx;

    char magic[5] = {0};
    if(fread(magic, 1, 4, file) != 4 || strcmp(magic, "NTZB") != 0){
        fclose(file);
        return idx;
    }

    char tempTitle[64] = "Untitled Note";

    while(!feof(file)){
        char tag[5] = {0};
        if(fread(tag, 1,4,file) != 4) break;
        uint32_t size = ReadU32(file);

        long chunkStart = ftell(file);

        if(strcmp(tag, "TITL") == 0){
            uint32_t readSize = size < 63 ? size : 63;
            fread(tempTitle, 1, readSize, file);
            tempTitle[readSize] = '\0';

        }
        else if(strcmp(tag, "FILE") == 0){
            strcpy(idx.entries[idx.count].title, tempTitle);
            idx.entries[idx.count].fileOffset = chunkStart;
            idx.entries[idx.count].fileSize = size;

            char ntzMagic[4] = {0};
            if(fread(ntzMagic, 1, 4, file) == 4 && strncmp(ntzMagic, "NTZ4", 4) == 0){
                char docTag[4] = {0};
                if(fread(docTag, 1, 4, file) == 4 && strncmp(docTag, "DOC ", 4) == 0){
                    (void)ReadU32(file); //docsize
                    idx.entries[idx.count].w = ReadF32(file);
                    idx.entries[idx.count].h = ReadF32(file);
                    (void)ReadI32(file); //ppi
                    idx.entries[idx.count].pageCount = ReadI32(file);
                }
            }
            idx.count++;
            strcpy(tempTitle, "Untitled Note");
            if(idx.count >= 256) break;
        }
        fseek(file, chunkStart + size, SEEK_SET);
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

    if(GetSaveFileName(&ofn)){
        return filename;
    }
#elif defined(__linux__)
    static char filename[1024] = "";
    filename[0] = '\0';
    int status = system("zenity --file-selection --save --confirm-overwrite --title=\"Save Document\" --file-filter=\"*.ntz\" > /tmp/ntz_save_path.tmp 2>/dev/null");

    if (status != 0) {
        remove("/tmp/ntz_save_path.tmp");
        return NULL;
    }

    FILE *f = fopen("/tmp/ntz_save_path.tmp", "r");
    if (f) {
        if (fgets(filename, sizeof(filename), f) != NULL) {
            filename[strcspn(filename, "\n")] = '\0';
        }
        fclose(f);
        remove("/tmp/ntz_save_path.tmp");
    }

    if (strlen(filename) > 0) {
        size_t len = strlen(filename);
        if (len > 0 && (len < 4 || strcmp(filename + len - 4, ".ntz") != 0)) {
            if (len + 5 < sizeof(filename)) {
                strcat(filename, ".ntz");
            }
        }
        return filename;
    }
    return NULL;
#endif
    return NULL;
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

    if (GetOpenFileNameA(&ofn)) return filename;
#elif defined(__linux__)
    static char filename[1024] = "";
    filename[0] = '\0';
    int status = system("zenity --file-selection --title=\"Open Document\" --file-filter=\"*.ntz\" > /tmp/ntz_open_path.tmp 2>/dev/null");

    if (status != 0) {
        remove("/tmp/ntz_open_path.tmp");
        return NULL;
    }

    FILE *f = fopen("/tmp/ntz_open_path.tmp", "r");
    if (f) {
        if (fgets(filename, sizeof(filename), f) != NULL) {
            filename[strcspn(filename, "\n")] = '\0';
        }
        fclose(f);
        remove("/tmp/ntz_open_path.tmp");
    }

    if (strlen(filename) > 0) {
        return filename;
    }
    return NULL;

#endif
    return NULL;
}


void LoadFromNotebook(const char *notebookPath, int index, Document *doc) {
    NotebookIndex idx = ScanNotebook(notebookPath);
    if (index < 0 || index >= idx.count) return;

    FILE *nb = fopen(notebookPath, "rb");
    if (!nb) return;
    fseek(nb, idx.entries[index].fileOffset, SEEK_SET);

    const char *tempPath = "temp_load.ntz";
    FILE *temp = fopen(tempPath, "wb");
    if (temp) {
        CopyBytes(nb, temp, idx.entries[index].fileSize);
        fclose(temp);

        LoadDocumentBinary(tempPath, doc);

        doc->notebookIndex = index;
        strcpy(doc->documentTitle, idx.entries[index].title);
        remove(tempPath);
    }
    fclose(nb);
}


void SaveToNotebook(const char *notebookPath, Document *doc) {
    const char *tempPath = "temp_save.ntz";
    SaveDocumentBinary(tempPath, doc);

    FILE *temp = fopen(tempPath, "rb");
    if (!temp) return;
    fseek(temp, 0, SEEK_END);
    uint32_t newFileSize = (uint32_t)ftell(temp);
    fseek(temp, 0, SEEK_SET);

    NotebookIndex idx = ScanNotebook(notebookPath);

    if (doc->notebookIndex >= 0 && doc->notebookIndex < idx.count) {
        const char *rewritePath = "temp_rewrite.ntzbook";
        FILE *oldNb = fopen(notebookPath, "rb");
        FILE *newNb = fopen(rewritePath, "wb");
        if(!oldNb || !newNb){
            if(oldNb) fclose(oldNb);
            if(newNb) fclose(newNb);
            fclose(temp);
            remove(tempPath);
            return;
        }
        fwrite("NTZB", 1, 4, newNb);
        fseek(oldNb, 4, SEEK_SET);

        int currentIndex = 0;
        while (!feof(oldNb) && currentIndex < idx.count) {
            char tag[5] = {0};
            uint32_t size = 0;
            if (fread(tag, 1, 4, oldNb) != 4) break;
            if (!ReadU32Safe(oldNb, &size)) break;
            long chunkStart = ftell(oldNb);

            if (currentIndex == doc->notebookIndex) {
                if (strcmp(tag, "TITL") == 0) {
                    WriteChunk(newNb, "TITL", doc->documentTitle, (uint32_t)strlen(doc->documentTitle));
                } else if (strcmp(tag, "FILE") == 0) {
                    fwrite("FILE", 1, 4, newNb);
                    WriteU32(newNb, newFileSize);
                    CopyBytes(temp, newNb, newFileSize);
                    currentIndex++;
                }
            } else {
                fwrite(tag, 1, 4, newNb);
                WriteU32(newNb, size);
                CopyBytes(oldNb, newNb, size);
                if (strcmp(tag, "FILE") == 0) currentIndex++;
            }
            fseek(oldNb, chunkStart + size, SEEK_SET);
        }
        fclose(oldNb);
        fclose(newNb);
        fclose(temp);
        remove(tempPath);
        if(!ReplaceFileAtomic(rewritePath, notebookPath)){
            remove(rewritePath);
        }
    } else {
        FILE *check = fopen(notebookPath, "rb");
        bool exists = (check != NULL);
        if (check) fclose(check);

        FILE *nb = fopen(notebookPath, "ab");
        if (!nb) {
            fclose(temp);
            remove(tempPath);
            return;
        }

        if (!exists) {
            fwrite("NTZB", 1, 4, nb);
        }

        uint32_t titleLen = (uint32_t)strlen(doc->documentTitle);
        if (titleLen == 0) {
            strcpy(doc->documentTitle, "Untitled");
            titleLen = 8;
        }
        WriteChunk(nb, "TITL", doc->documentTitle, titleLen);

        fwrite("FILE", 1, 4, nb);
        WriteU32(nb, newFileSize);
        CopyBytes(temp, nb, newFileSize);

        fclose(nb);
        fclose(temp);
        remove(tempPath);

        doc->notebookIndex = idx.count;
    }
}

void CacheTexture(const char* filename, Texture2D texture){
    FILE *f = fopen(filename, "wb");
    fwrite(&texture, sizeof(Texture2D),1,f);
    fclose(f);
}

const char *ShowExportPNGDialog(){
#ifdef _WIN32
    static char filename[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = NULL;
    ofn.lpstrFilter = "PNG Image (*.png)\0*.png\0*All Files (*.*)\0*.*\0";
    ofn.lpstrFile = filename;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
    ofn.lpstrDefExt = "png";
    if(GetSaveFileNameA(&ofn)) return filename;
#elif defined(__linux__)
    static char filename[1024] = "";
    filename[0] = '\0';
    int status = system("zenity --file-selection --save --confirm-overwrite --title=\"Export PNG\" --file-filter=\"*.png\" > /tmp/png_save_path.tmp 2>/dev/null");

    if (status != 0) {
        remove("/tmp/png_save_path.tmp");
        return NULL;
    }

    FILE *f = fopen("/tmp/png_save_path.tmp", "r");
    if (f) {
        if (fgets(filename, sizeof(filename), f) != NULL) {
            filename[strcspn(filename, "\n")] = '\0';
        }
        fclose(f);
        remove("/tmp/png_save_path.tmp");
    }

    if (strlen(filename) > 0) {
        size_t len = strlen(filename);
        if (len > 0 && (len < 4 || strcmp(filename + len - 4, ".png") != 0)) {
            if (len + 5 < sizeof(filename)) {
                strcat(filename, ".png");
            }
        }
        return filename;
    }
    return NULL;
#endif
    return NULL;
}

void DeleteFromNotebook(const char *notebookPath, int targetIndex){
    NotebookIndex idx = ScanNotebook(notebookPath);
    if (targetIndex < 0 || targetIndex >= idx.count) return;

    const char *rewritePath = "temp_rewrite.ntzbook";
    FILE *oldNb = fopen(notebookPath, "rb");
    if(!oldNb) return;

    FILE *newNb = fopen(rewritePath, "wb");
    if(!newNb){
        fclose(oldNb);
        return;
    }

    char magic[4] = "NTZB";
    fwrite(magic, 1, 4, newNb);
    fseek(oldNb, 4, SEEK_SET);

    int currentIndex = 0;
    while(!feof(oldNb) && currentIndex < idx.count) {
        char tag[5] = {0};
        uint32_t size = 0;
        if (fread(tag, 1, 4, oldNb) != 4 ) break;
        if(!ReadU32Safe(oldNb, &size)) break;
        long chunkStart = ftell(oldNb);

        //if found note we skip it
        if(currentIndex == targetIndex){
            if(strcmp(tag, "FILE") == 0){
                currentIndex ++;
            }
        } else {
            fwrite(tag, 1, 4, newNb);
            WriteU32(newNb, size);
            CopyBytes(oldNb, newNb, size);
            if(strcmp(tag, "FILE") == 0){
                currentIndex++;
            }
        }
        fseek(oldNb, chunkStart + size, SEEK_SET);

    }

    fclose(oldNb);
    fclose(newNb);

    remove(notebookPath);
    rename(rewritePath, notebookPath);
}
void RenameInNotebook(const char *notebookPath, int targetIndex, const char *newTitle) {
    NotebookIndex idx = ScanNotebook(notebookPath);
    if (targetIndex < 0 || targetIndex >= idx.count) return;

    const char *rewritePath = "temp_rewrite.ntzbook";
    FILE *oldNb = fopen(notebookPath, "rb");
    if (!oldNb) return;

    FILE *newNb = fopen(rewritePath, "wb");
    if (!newNb) {
        fclose(oldNb);
        return;
    }

    char magic[4] = "NTZB";
    fwrite(magic, 1, 4, newNb);
    fseek(oldNb, 4, SEEK_SET);

    int currentIndex = 0;
    while (!feof(oldNb) && currentIndex < idx.count) {
        char tag[5] = {0};
        uint32_t size = 0;
        if (fread(tag, 1, 4, oldNb) != 4) break;
        if(!ReadU32Safe(oldNb, &size)) break;

        long chunkStart = ftell(oldNb);

        if (currentIndex == targetIndex && strcmp(tag, "TITL") == 0) {
            uint32_t titleLen = strlen(newTitle);
            WriteChunk(newNb, "TITL", (void*)newTitle, titleLen);
        }
        else {
            fwrite(tag, 1, 4, newNb);
            WriteU32(newNb, size);
            CopyBytes(oldNb, newNb, size);
            if (strcmp(tag, "FILE") == 0) {
                currentIndex++;
            }
        }
        fseek(oldNb, chunkStart + size, SEEK_SET);
    }

    fclose(oldNb);
    fclose(newNb);

    remove(notebookPath);
    rename(rewritePath, notebookPath);
}
