#include "include/renderer.h"
#include "include/async_worker.h"
#include "include/config.h"
#include "include/document.h"
#include "include/memory.h"
#include "include/raylib.h"
#include "include/raymath.h"
#include "include/brush_engine.h"
#include "include/brush_system.h"
#include <stdint.h>
#include "include/render_stats.h"

#define TILE_TEX_SIZE (TILE_SIZE * TILE_SUPERSAMPLE)

#define BG_TEX_SCALE 4.0f
#define BG_TEX_MIN 16
#define BG_TEX_MAX 512

typedef struct {
    Texture2D tex;
    BgPattern pattern;
    float spacing;
} BackgroundCache;

static RenderTexture2D g_freeTilePool[TILE_POOL_MAX_FREE];
static int g_freeTileCount = 0;
static int g_activeTileCount = 0;
static uint64_t g_renderFrame = 0;

static BackgroundCache g_bgCache = {0};
void ReleaseTileTexture(Tile *tile){
    if(!tile || !tile->isAllocated) return;

    if(tile->texture.id != 0){
        if(g_freeTileCount < TILE_POOL_MAX_FREE){
            g_freeTilePool[g_freeTileCount++] =  tile->texture;
        } else {
            UnloadRenderTexture(tile->texture);
        }
    }
    tile->texture = (RenderTexture2D){0};
    tile->isAllocated = false;
    tile->isDirty = false;
    tile->lastUsedFrame = 0;

    if(g_activeTileCount >0){
        g_activeTileCount --;
    }
}
static bool EvictOldestOffscreenTile(Document *doc, uint64_t currentFrame){
    if(!doc) return false;

    Tile *victim = NULL;
    uint64_t oldestFrame = currentFrame;

    for(int p = 0; p < doc->pageCount; p++){
        Page *page = &doc->pages[p];
        for(int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];
            if(!layer->tiles) continue;
            int totalTiles = layer->gridCols * layer->gridRows;
            for(int t = 0; t < totalTiles; t++){
                Tile* tile = &layer->tiles[t];
                if(tile->isAllocated && tile->lastUsedFrame < oldestFrame){
                    oldestFrame = tile->lastUsedFrame;
                    victim = tile;
                }
            }
        }
    }
    if(!victim) return false;
    ReleaseTileTexture(victim);
    return true;
}
static bool CanBakeMoreThisFrame(int bakedCount, double startTime){
    if(bakedCount == 0) return true;
    if(bakedCount >= TILE_MAX_BAKES_FRAME) return false;
    return (GetTime() - startTime) < TILE_BAKE_BUDGET_SEC;
}
static void BakePass(Document *doc, Vector2 topLeft, Vector2 bottomRight, bool strictOnly, int *bakedThisFrame, double startTime){
    float pageStride = doc->pageHeight + (float)PAGE_GAP;
    if(pageStride <= 0.0f) return;

    float logicalTileSize = (float)TILE_SIZE / doc->renderScale;
    float margin = strictOnly ? 0.0f :  logicalTileSize;

    float minX = topLeft.x - margin;
    float maxX = bottomRight.x + margin;
    float minY = topLeft.y - margin;
    float maxY = bottomRight.y + margin;

    int startPage = (int)floorf(minY / pageStride);
    int endPage = (int)floorf(maxY / pageStride);
    if(startPage < 0) startPage = 0;
    if(endPage >= doc->pageCount) endPage = doc->pageCount - 1;

    for(int p = startPage; p <= endPage; p++){
        float pageTop = p * pageStride;
        Page *page = &doc->pages[p];

        for(int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];
            if(!layer->tiles || !layer->isVisible) continue;

            for(int row = 0; row < layer->gridRows; row++){
                float tileY = pageTop + row * logicalTileSize;
                if(tileY + logicalTileSize < minY || tileY > maxY) continue;

                for(int col = 0; col < layer->gridCols; col++){
                    float tileX = col * logicalTileSize;
                    if(tileX + logicalTileSize < minX || tileX > maxX) continue;

                    Tile *tile = &layer->tiles[(row * layer->gridCols) + col];
                    tile->lastUsedFrame = g_renderFrame;

                    if(tile->isDirty && tile->strokeCount == 0){
                        ReleaseTileTexture(tile);
                        continue;
                    }
                    bool needsBake = (!tile->isAllocated && tile->strokeCount) > 0 || (tile->isDirty && tile->strokeCount > 0);
                    if(!needsBake) continue;
                    if(!CanBakeMoreThisFrame(*bakedThisFrame, startTime)) return;
                    if(!strictOnly && !tile->isAllocated && g_freeTileCount == 0 && g_activeTileCount >= TILE_MAX_ALLOCATED){
                        if(!EvictOldestOffscreenTile(doc, g_renderFrame)) continue;
                    }

                    BakeTile(doc, layer, col, row);
                    tile->isDirty = false;
                    (*bakedThisFrame)++;
                }
            }
        }
    }
}
void ManageTileMemory(Document *doc, Camera2D camera){
    if(!doc || doc->pageCount <= 0 || doc->renderScale <= 0.0f) return;

    g_renderFrame++;
    //calculating the visibility
    Vector2 topLeft = GetScreenToWorld2D((Vector2){0, 0}, camera);
    Vector2 bottomRight = GetScreenToWorld2D((Vector2){(float)GetScreenWidth(), (float)GetScreenHeight()}, camera);

    int bakedThisFrame = 0;
    double startTime = GetTime();
    //priority for tiles visible
    BakePass(doc,topLeft, bottomRight, true, &bakedThisFrame, startTime );

    //prefetch 1 tile around the screen if there is computational budget
    if(CanBakeMoreThisFrame(bakedThisFrame, startTime)){
        BakePass(doc, topLeft, bottomRight, false, &bakedThisFrame, startTime);
    }
}

void ShutdownBackgroundCache(){
    if(g_bgCache.tex.id != 0){
        UnloadTexture(g_bgCache.tex);
        g_bgCache.tex = (Texture2D){0};
    }
    g_bgCache.pattern = BG_BLANK;
    g_bgCache.spacing = 0.0f;
}

static float SmoothLineAlpha(float dist, float halfWidth, float feather){
    float alpha = 1.0f - (dist -(halfWidth - feather * 0.5f)) / feather;
    if(alpha < 0.0f) return 0.0f;
    if(alpha > 1.0f) return 1.0f;
    return alpha;
}

static void EnsureBackgroundTexture(BgPattern pattern, float spacing){
    if(g_bgCache.tex.id != 0 && g_bgCache.pattern == pattern && fabsf(spacing - g_bgCache.spacing) < 0.5f){
        return;
    }
    ShutdownBackgroundCache();

    int cellPx = (int)roundf(spacing * BG_TEX_SCALE);
    if(cellPx < BG_TEX_MIN) cellPx = BG_TEX_MIN;
    if(cellPx > BG_TEX_MAX) cellPx = BG_TEX_MAX;

    int texW = (pattern == BG_LINED) ? 4 : cellPx;
    int texH = cellPx;

    float pxPerUnit = (float)texH / spacing;
    float cx = (float)texW * 0.5f - 0.5f;
    float cy = (float)texH * 0.5f - 0.5f;

    float lineHalfPx = 0.5f * pxPerUnit;
    float dotRadiusPx = 2.0f * pxPerUnit;
    float feather = 1.2f;

    Image img = GenImageColor(texW, texH, (Color){255,255,255,0});
    if(!img.data) return;
    if(img.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8){
        UnloadImage(img);
        return;
    }
    Color *pixels = (Color*)img.data;
    for(int y = 0; y < texH; y++){
        float dy = fabs((float)y - cy);
        for(int x = 0; x < texW; x++){
            float alpha = 0.0f;
            if(pattern == BG_LINED){
                alpha = SmoothLineAlpha(dy, lineHalfPx, feather);
            } else if(pattern == BG_GRID){
                float dx = fabsf((float)x - cx);
                float distance = (dx < dy) ? dx : dy;
                alpha = SmoothLineAlpha(distance, lineHalfPx, feather);
            } else if(pattern == BG_DOTS){
                float dx = fabs((float)x - cx);
                float distance = sqrtf(dx * dx + dy * dy);
                alpha = SmoothLineAlpha(distance, dotRadiusPx, feather);

            }
            if(alpha > 0.0f){
                pixels[y * texW + x].a = (unsigned char)roundf(alpha * 255.0f);
            }
        }
    }

    Texture2D tex = LoadTextureFromImage(img);
    UnloadImage(img);
    if(tex.id == 0) return;

    GenTextureMipmaps(&tex);
    SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(tex, TEXTURE_WRAP_REPEAT);

    g_bgCache.tex = tex;
    g_bgCache.pattern = pattern;
    g_bgCache.spacing = spacing;
}

void ShutdownTilePool(){
    for(int i = 0; i < g_freeTileCount; i++){
        if(g_freeTilePool[i].id != 0){
            UnloadRenderTexture(g_freeTilePool[i]);
        }
        g_freeTilePool[i] = (RenderTexture){0};
    }
    g_freeTileCount = 0;
}

Texture2D GenerateSmoothBrush(void){
    int size = 128;
    Image img = GenImageColor(size, size, BLANK);
    float center = size/ 2.0f;
    float feather = 20.0f;
    float solidRadius = center - feather;
    for(int y = 0; y < size; y++){
        for(int x = 0; x < size; x++){
            float dx = (float)x - center;
            float dy = (float)y - center;
            float dist = sqrtf(dx * dx + dy * dy);
            float alpha = 1.0f;
            if(dist > solidRadius){
                alpha = 1.0f - ((dist - solidRadius) / feather);
            }
            if(alpha > 1.0f) alpha = 1.0f;
            if(alpha < 0.005f) alpha = 0.0f;
            alpha = alpha * alpha * (3.0f - 2.0f * alpha);

            unsigned char a = (unsigned char)(alpha *255);
            Color c = {a,a,a,a};
            ImageDrawPixel(&img, x, y, c);
        }
    }
    Texture2D tex = LoadTextureFromImage(img);
    GenTextureMipmaps(&tex);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    return tex;
}
void InitRenderer(Document* doc) {
    Texture2D softBrushTex = GenerateSmoothBrush();
    doc->brushTex = softBrushTex;
    Image pencilImage = GenImageColor(256, 256, BLANK);
    for(int y = 0; y < 256; y += 2){
        for(int x = 0; x < 256; x += 2){
            float dist = Vector2Distance((Vector2){x + 0.5f, y + 0.5f}, (Vector2){128.0f, 128.0f});
            if(dist <= 128.0f){
                float randVal = (float)GetRandomValue(0,100) / 100.0f;
                float falloff = 1.0f - (dist / 128.0f);
                float density = falloff * falloff;
                if(randVal < density){
                    ImageDrawPixel(&pencilImage, x, y, WHITE);
                }
            }
        }
    }
    Texture2D pencilTexture = LoadTextureFromImage(pencilImage);
    UnloadImage(pencilImage);
    SetTextureFilter(pencilTexture, TEXTURE_FILTER_POINT);
    doc->pencilTex = pencilTexture;
}

static void DrawTile(Tile *tile, int col, int row, float logicalTileSize, float pageYOffset, float pageWidth, float pageHeight, float renderScale, Camera2D *camera){
    float exactX = col * logicalTileSize;
    float exactY = pageYOffset + (row * logicalTileSize);
    float exactW = logicalTileSize;
    float exactH = logicalTileSize;

    //frustum culling
    if(camera){
        Vector2 tileScreenPos = GetWorldToScreen2D((Vector2){exactX, exactY}, *camera);
        float tileScreenScaledSize = exactW * camera->zoom;
        if (tileScreenPos.y > GetScreenHeight() ||
            tileScreenPos.y + tileScreenScaledSize < 0 ||
            tileScreenPos.x > GetScreenWidth() ||
            tileScreenPos.x  + tileScreenScaledSize < 0){
                return;
        }
    }
    //edge clipping
    if (exactX + exactW > pageWidth) exactW = pageWidth - exactX;
    if ((exactY - pageYOffset) + exactH > pageHeight) exactH = pageHeight - (exactY - pageYOffset);

    //calculating destination rectangle

    Rectangle destination;
    if (camera){
        Vector2 tlWorld = {exactX, exactY};
        Vector2 brWorld = {exactX + exactW, exactY + exactH};

        Vector2 tlScreen = GetWorldToScreen2D(tlWorld, *camera);
        Vector2 brScreen = GetWorldToScreen2D(brWorld, *camera);

        tlScreen.x = roundf(tlScreen.x);
        tlScreen.y = roundf(tlScreen.y);
        brScreen.x = roundf(brScreen.x);
        brScreen.y = roundf(brScreen.y);

        Vector2 snappedTl = GetScreenToWorld2D(tlScreen, *camera);
        Vector2 snappedBr = GetScreenToWorld2D(brScreen, *camera);

        destination = (Rectangle) {snappedTl.x, snappedTl.y, snappedBr.x - snappedTl.x, snappedBr.y - snappedTl.y};
    } else {
        int snapX = (int)roundf(exactX);
        int snapY = (int)roundf(exactY);
        int snapW = (int)roundf(exactX + exactW) - snapX;
        int snapH = (int)roundf(exactY + exactH) - snapY;

        destination = (Rectangle){ (float)snapX, (float)snapY, (float)snapW, (float)snapH};

    }
    float texW = (float)tile->texture.texture.width;
    float texH = (float)tile->texture.texture.height;
    float srcW = fminf(exactW * renderScale * (float)TILE_SUPERSAMPLE, texW);
    float srcH = fminf(exactH * renderScale * (float)TILE_SUPERSAMPLE, texH);
    float srcY = texH - srcH;
    Rectangle source = {0, srcY, srcW, -srcH};

    DrawTexturePro(tile->texture.texture, source, destination, (Vector2){0,0}, 0.0f, WHITE);

}
void BeginPageClipping(float pageWidth, float pageHeight, float pageYOffset, Camera2D camera){
    Vector2 tl = GetWorldToScreen2D((Vector2){0.0f, pageYOffset}, camera);
    Vector2 br = GetWorldToScreen2D((Vector2){pageWidth, pageYOffset + pageHeight}, camera);

    int scrW = GetScreenWidth();
    int scrH = GetScreenHeight();

    int sX = (int)tl.x < 0 ? 0 : (int) tl.x;
    int sY = (int)tl.y < 0 ? 0 : (int) tl.y;
    int eX = (int)br.x > scrW ? scrW : (int)br.x;
    int eY = (int)br.y > scrH ? scrH : (int)br.y;

    int finalW = eX - sX;
    int finalH = eY - sY;

    if(finalW > 0 && finalH > 0){
        BeginScissorMode(sX, sY, finalW, finalH);
    } else {
        BeginScissorMode(0,0,0,0);
    }
}
static float WrapUnit(float v){
    v = fmodf(v, 1.0f);
    if(v < 0.0f) v += 1.0f;
    return v;
}
void DrawPageBackground(Document *doc, BgPattern pattern, float pageYOffset){
    if(!doc || pattern == BG_BLANK || doc->pageWidth <= 0.0f || doc->pageHeight <= 0.0f)
        return;


    Color lineColor = doc->patternColor.a == 0 ? (Color){200,215,230,255} : doc->patternColor;
    Color marginColor = (Color){255, 150, 150, 180};
    float spacing = doc->patternSpacing <= 5.0f ? 30.0f : doc->patternSpacing;

    EnsureBackgroundTexture(pattern, spacing);
    if(g_bgCache.tex.id == 0) return;

    float texW = (float)g_bgCache.tex.width;
    float texH = (float)g_bgCache.tex.height;
    float pad = fminf(3.0f, spacing * 0.45f);


    if (pattern == BG_LINED){
        DrawLine(80, (int)pageYOffset, 80, (int)(pageYOffset + doc->pageHeight), marginColor);
        float startY = 80.0f - pad;
        float destH = doc->pageHeight - startY;
        if(destH > 0.0f){
            Rectangle src = {0.0f, (0.5f - pad / spacing) * texH, texW, (destH / spacing) * texH};
            Rectangle dst = {0.0f, pageYOffset + startY, doc->pageWidth, destH};
            DrawTexturePro(g_bgCache.tex, src, dst, (Vector2){0.0f, 0.0f}, 0.0f, lineColor);
        }

    } else if (pattern == BG_GRID){
        float u0 = WrapUnit(0.5f - 30.0f / spacing);
        float v0 = WrapUnit(0.5f - 30.0f / spacing);
        Rectangle src = {
            u0 * texW,
            v0 * texH,
            (doc->pageWidth / spacing) * texW,
            (doc->pageHeight / spacing) * texH
        };
        Rectangle dst = {0.0f, pageYOffset, doc->pageWidth, doc->pageHeight};
        DrawTexturePro(g_bgCache.tex, src, dst, (Vector2){0.0f, 0.0f}, 0.0f, lineColor);
    }
    else{
        float startX = 30.0f - pad;
        float startY = 30.0f - pad;
        float destW = doc->pageWidth - startX;
        float destH = doc->pageHeight - startY;
        if(destW > 0.0f && destH > 0.0f){
            Rectangle src = {
                (0.5f - pad / spacing) * texW,
                (0.5 - pad / spacing) * texH,
                (destW / spacing) * texW,
                (destH / spacing) * texH
            };
            Rectangle dst = {startX, pageYOffset + startY ,destW, destH};
            DrawTexturePro(g_bgCache.tex,src, dst, (Vector2){0.0f, 0.0f}, 0.0f, lineColor);
        }
    }

}

void RebakeAllLayers(Document *doc) {
    for(int p = 0; p < doc->pageCount; p++){
        Page *page = &doc->pages[p];
        for(int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];

            if(layer->tiles){
                int oldTotal = layer->gridCols * layer->gridRows;
                for(int i = 0; i < oldTotal; i++){
                    ReleaseTileTexture(&layer->tiles[i]);
                    if(layer->tiles[i].strokeIndices) free(layer->tiles[i].strokeIndices);
                }
                free(layer->tiles);
            }

            layer->gridCols = (int)ceil((doc->pageWidth * doc->renderScale) / TILE_SIZE);
            layer->gridRows = (int)ceil((doc->pageHeight * doc->renderScale) / TILE_SIZE);
            int totalTiles = layer->gridCols * layer->gridRows;
            layer->tiles = (Tile *)calloc(totalTiles, sizeof(Tile));

            for(int s = 0; s < layer->strokeCount; s++){
                Stroke *currentStroke = &layer->strokes[s];
                StrokeAABB bounds = CalculateStrokeAABB(currentStroke);

                TileRange tr = GetTileRange(bounds, doc->renderScale, layer->gridCols, layer->gridRows);
                for (int row = tr.startRow; row <= tr.endRow; row++) {
                    for (int col = tr.startCol; col <= tr.endCol; col++) {
                        int tileIndex = (row * layer->gridCols) + col;
                        Tile *tile = &layer->tiles[tileIndex];
                        AddStrokeToTile(tile, s);
                    }
                }
            }
        }
    }
}
void GUIPage(Document *doc, Stroke *currentStroke, int p, int pageYOffset, Camera2D camera, Vector2 mouseWorldPos, bool allowInteraction){
    DrawRectangle(8, pageYOffset + 8, doc->pageWidth, doc->pageHeight, BLACK);
    DrawRectangle(0, pageYOffset, doc->pageWidth, doc->pageHeight, RAYWHITE);
    DrawPageBackground(doc, doc->pattern, pageYOffset);

    BeginPageClipping(doc->pageWidth, doc->pageHeight, pageYOffset, camera);

    Page *page = &doc->pages[p];

    for(int l = 0; l < page->layerCount; l++) {
        Layer *layer = &page->layers[l];
        if(!layer->isVisible) continue;

        if(layer->tiles != NULL) {
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);

            float logicalTileSize = TILE_SIZE / doc->renderScale;

            for (int row = 0; row < layer->gridRows; row++) {
                for (int col = 0; col < layer->gridCols; col++) {
                    int tileIdx = (row * layer->gridCols) + col;
                    Tile *tile = &layer->tiles[tileIdx];

                    if (tile->isAllocated && tile->texture.id != 0) {
                        DrawTile(tile, col, row, logicalTileSize, pageYOffset, doc->pageWidth, doc->pageHeight, doc->renderScale, &camera);
                    }
                }
            }
            EndBlendMode();
        }

        if(doc->isDrawing && p == doc->activePage && l == page->activeLayer){
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
            RenderStroke(doc, currentStroke, pageYOffset);
            EndBlendMode();
        }
    }

    DrawRectangle(0, pageYOffset, doc->pageWidth, PAGE_HEADER_H, (Color){200,200,200,255});
    DrawText("|||", doc->pageWidth/2 - MeasureText("|||", 20)/ 2, pageYOffset + 10, 20, DARKGRAY);

    EndScissorMode();

    Color borderColor = (p == doc->activePage) ? SKYBLUE : LIGHTGRAY;
    int borderThickness = (p == doc->activePage) ? 4 : 1;
    DrawRectangleLinesEx((Rectangle){0, pageYOffset, doc->pageWidth, doc->pageHeight}, borderThickness, borderColor);

    float btnX = doc->pageWidth + PAGE_ACTION_BTN_GAP;
    float btnY = pageYOffset + PAGE_ACTION_BTN_GAP;

    Rectangle btnBefore = {btnX, btnY, PAGE_ACTION_BTN_W, PAGE_ACTION_BTN_H};
    Rectangle btnDelete = {btnX, btnY + PAGE_ACTION_BTN_H + 10,PAGE_ACTION_BTN_W , PAGE_ACTION_BTN_H};
    Rectangle btnAfter = {btnX, btnY + 2 * (PAGE_ACTION_BTN_H + 10), PAGE_ACTION_BTN_W, PAGE_ACTION_BTN_H};

    bool hoverBefore = allowInteraction && CheckCollisionPointRec(mouseWorldPos, btnBefore);
    bool hoverDelete = allowInteraction && CheckCollisionPointRec(mouseWorldPos, btnDelete);
    bool hoverAfter = allowInteraction && CheckCollisionPointRec(mouseWorldPos, btnAfter);

    DrawRectangleRounded(btnBefore, 0.4f, 10, hoverBefore ? (Color){70, 70, 70, 255} : (Color){45, 45, 45, 255});
    DrawRectangleRoundedLinesEx(btnBefore, 0.4f, 10, 1.5f, (Color){80,80,80, 255});
    DrawText("+ Before", btnBefore.x + 15, btnBefore.y + 10, 15, hoverBefore? WHITE: LIGHTGRAY);

    bool canDelete = (doc->pageCount > 1); // Cenușiu dacă e ultima pagină rămasă
    DrawRectangleRounded(btnDelete, 0.4f, 10, (hoverDelete && canDelete) ? (Color){150, 50, 50, 255} : (Color){45, 45, 45, 255});
    DrawRectangleRoundedLinesEx(btnDelete, 0.4f, 10, 1.5f, (Color){80, 80, 80, 255});
    DrawText("Delete", btnDelete.x + 30, btnDelete.y + 10, 15, (hoverDelete && canDelete) ? WHITE : (canDelete ? LIGHTGRAY : DARKGRAY));

    DrawRectangleRounded(btnAfter, 0.4f, 10, hoverAfter ? (Color){70, 70, 70, 255} : (Color){45, 45, 45, 255});
    DrawRectangleRoundedLinesEx(btnAfter, 0.4f, 10, 1.5f, (Color){80, 80, 80, 255});
    DrawText("+ After", btnAfter.x + 25, btnAfter.y + 10, 15, hoverAfter ? WHITE : LIGHTGRAY);

    if (allowInteraction && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        if (hoverBefore) {
            doc->pendingAction = (PendingAction){ACT_INSERT_PAGE, p};
        } else if (hoverDelete && canDelete) {
            doc->pendingAction = (PendingAction){ACT_DELETE_PAGE, p};
        } else if (hoverAfter) {
            doc->pendingAction = (PendingAction){ACT_INSERT_PAGE, p + 1};
        }
    }
}

void RenderWorkspace(Document *doc, Settings* settings, Camera2D camera,
                int draggedPage, float dragOffsetY, Vector2 mouseWorldPos,
                bool guiClicked, bool isMouseInsieCanvas){

    BeginMode2D(camera);
    float screenTopWorldY = GetScreenToWorld2D((Vector2){0,0}, camera).y;
    float screenBottomWorldY = GetScreenToWorld2D((Vector2){0, GetScreenHeight()}, camera).y;

    float pageStride = doc->pageHeight + PAGE_GAP;
    int startPage = (int)floor(screenTopWorldY/pageStride);
    int endPage = (int)floor(screenBottomWorldY/pageStride);

    startPage -=2;
    endPage +=2;

    if (startPage < 0) startPage = 0;
    if (endPage >= doc->pageCount) endPage = doc->pageCount - 1;

    for(int p = startPage; p <= endPage; p++){
        if(p == draggedPage) continue;
        float pageYOffset = p * pageStride;
        bool allowPageActions = !guiClicked && draggedPage== -1 && !doc->isDrawing && !doc->isTyping;
        GUIPage(doc, &doc->tool.currentStroke, p, pageYOffset, camera, mouseWorldPos, allowPageActions);
    }
    if(endPage == doc->pageCount - 1){
        float btnY = doc->pageCount * pageStride - PAGE_GAP + 20;
        Rectangle btnAddPage = {0.0f, btnY, doc->pageWidth, (float)PAGE_ADD_BTN_H};
        bool hoverAddPage = !guiClicked && draggedPage == -1 && CheckCollisionPointRec(mouseWorldPos, btnAddPage);

        DrawRectangleRounded(
            btnAddPage,
            0.25f,
            12,
            hoverAddPage ? (Color){70,70,70,255} : (Color){45,45,45,255}
        );
        DrawRectangleRoundedLinesEx(
            btnAddPage,
            0.25f,
            12,
            2.0f,
            hoverAddPage ? SKYBLUE : (Color){80, 80, 80, 255}
        );

        const char *label = "+ Add Page";
        int fontSize = 24;
        int textWidth = MeasureText(label, fontSize);
        DrawText(
            label,
            (int)(btnAddPage.x + (btnAddPage.width - textWidth) / 2.0f),
            (int)(btnAddPage.y + (btnAddPage.height - fontSize) / 2.0f),
            fontSize,
            hoverAddPage ? WHITE : LIGHTGRAY
        );

        if(hoverAddPage && !doc->isDrawing && !doc->isTyping &&
            IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                doc->pendingAction = (PendingAction){ACT_INSERT_PAGE, doc->pageCount};
            }
    }
    if(draggedPage != -1){
        float floatY = mouseWorldPos.y - dragOffsetY;
        DrawRectangle(15, floatY + 15, doc->pageWidth, doc->pageHeight, (Color){0,0,0,100});
        DrawRectangle(0, floatY, doc->pageWidth, doc->pageHeight, RAYWHITE);
        DrawPageBackground(doc, doc->pattern, floatY);
        DrawRectangle(0, floatY, doc->pageWidth, PAGE_HEADER_H, SKYBLUE);

        BeginPageClipping(doc->pageWidth, doc->pageHeight, floatY, camera);

        Page *page = &doc->pages[draggedPage];
        for(int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];

            if(!layer->isVisible || layer->tiles == NULL) continue;

            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
            float logicalTileSize = TILE_SIZE / doc->renderScale;

            for(int row = 0; row < layer->gridRows; row++){
                for(int col = 0; col < layer->gridCols; col++){
                    int tileIdx = (row * layer->gridCols) + col;
                    Tile *tile = &layer->tiles[tileIdx];

                    if(tile->isAllocated && tile->texture.id != 0){
                        DrawTile(tile, col, row, logicalTileSize, floatY, doc->pageWidth, doc->pageHeight, doc->renderScale, &camera);
                    }
                }
            }
            EndBlendMode();
        }
        EndScissorMode();
    }
    if(!guiClicked && isMouseInsieCanvas){
        GetActiveBrush()->RenderPreview(doc, mouseWorldPos, settings->currentBrushThickness);
    }
    EndMode2D();
}

void ExportPageToPNG(Document *doc, int pageIndex, const char *filepath){
    if (!doc || !filepath || pageIndex < 0 || pageIndex >= doc->pageCount) return;

    int exportW = (int)doc->pageWidth;
    int exportH = (int)doc->pageHeight;
    if (exportW <= 0 || exportH <= 0) return;

    RenderTexture2D exportTex = LoadRenderTexture2DOnly(exportW, exportH);
    if (exportTex.id == 0) return;

    BeginTextureMode(exportTex);
    ClearBackground(RAYWHITE);
    DrawPageBackground(doc, doc->pattern, 0.0f);

    Page *page = &doc->pages[pageIndex];
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for (int l = 0; l < page->layerCount; l++) {
        Layer *layer = &page->layers[l];
        if (!layer->isVisible) continue;

        for (int s = 0; s < layer->strokeCount; s++) {
            RenderStroke(doc, &layer->strokes[s], 0.0f);
        }
    }
    EndBlendMode();
    EndTextureMode();

    Image img = LoadImageFromTexture(exportTex.texture);
    Async_ExportPNG(img, filepath);
    UnloadRenderTexture(exportTex);
}

static bool EnsureTileAllocated(Document *doc,Tile *tile){
    if(!tile) return false;
    if(tile->isAllocated && tile->texture.id != 0){
        tile->lastUsedFrame = g_renderFrame;
        return true;
    }
    RenderTexture2D tex = {0};
    if(g_freeTileCount > 0){
        tex = g_freeTilePool[--g_freeTileCount];
    } else{
        if(g_activeTileCount >= TILE_MAX_ALLOCATED){
            if(EvictOldestOffscreenTile(doc, g_renderFrame) && g_freeTileCount > 0){
                tex = g_freeTilePool[--g_freeTileCount];
            }
        }
        if(tex.id == 0){
            tex = LoadRenderTexture2DOnly(TILE_TEX_SIZE, TILE_TEX_SIZE);
            if(tex.id == 0) return false;
            SetTextureFilter(tex.texture, TEXTURE_FILTER_BILINEAR);
        }
    }
    if(!tile->isAllocated){
        g_activeTileCount++;
    }
    tile->texture = tex;
    tile->isAllocated = true;
    tile->lastUsedFrame = g_renderFrame;

    BeginTextureMode(tile->texture);
    ClearBackground(BLANK);
    EndTextureMode();
    return true;
}

void BakeTile(Document *doc, Layer *layer, int col, int row){
    Tile *tile = &layer->tiles[(row * layer->gridCols) + col];
    if(!EnsureTileAllocated(doc, tile)) return;

    BeginTextureMode(tile->texture);
    ClearBackground(BLANK);

    Camera2D tileCam = {0};
    tileCam.offset = (Vector2){-(float)(col *TILE_TEX_SIZE), -(float)(row * TILE_TEX_SIZE)};
    tileCam.zoom = doc->renderScale * (float)TILE_SUPERSAMPLE;

    BeginMode2D(tileCam);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for(int idx = 0; idx < tile->strokeCount; idx++){
        RenderStroke(doc, &layer->strokes[tile->strokeIndices[idx]], 0);
    }
    EndBlendMode();
    EndMode2D();
    EndTextureMode();
}

void BakeStrokeToTile(Document *doc, Tile *tile, Stroke *stroke, int col, int row){
    if(!EnsureTileAllocated(doc, tile)) return;
    BeginTextureMode(tile->texture);
    Camera2D tileCam = {0};
    tileCam.offset = (Vector2){-(float)(col *TILE_TEX_SIZE), -(float)(row * TILE_TEX_SIZE )};
    tileCam.zoom = doc->renderScale * (float)TILE_SUPERSAMPLE;

    BeginMode2D(tileCam);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    RenderStroke(doc, stroke, 0);
    EndBlendMode();
    EndMode2D();
    EndTextureMode();
}
