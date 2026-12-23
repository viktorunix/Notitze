#include "include/renderer.h"
#include "include/async_worker.h"
#include "include/document.h"
#include "include/file_saving.h"
#include "include/memory.h"
#include "include/raylib.h"
#include "include/raymath.h"
#include "include/gui.h"
#include "include/brush_system.h"
#include <sys/stat.h>
#define PAGE_GAP 60


void ManageTileMemory(Document *doc, Camera2D camera){
    //calculating the visibility
    Vector2 topLeft = GetScreenToWorld2D((Vector2){0, 0}, camera);
    Vector2 bottomRight = GetScreenToWorld2D((Vector2){(float)GetScreenWidth(), (float)GetScreenHeight()}, camera);

    float viewTop = topLeft.y - doc->pageHeight;
    float viewBottom = bottomRight.y + doc->pageHeight;

    int bakedThisFrame = 0;
    const int MAX_BAKES_PER_FRAME = 2; //2 tiles per frame
    for (int p = 0; p < doc->pageCount; p++){
        float pageTop = p * (doc->pageHeight + PAGE_GAP);
                float pageBottom = pageTop + doc->pageHeight;
                bool isPageVisible = (pageBottom >= viewTop && pageTop <= viewBottom);
        Page *page = &doc->pages[p];

        for (int l = 0; l < page->layerCount; l++){
            Layer *layer = &page->layers[l];
            if (!layer->tiles) continue;

            int totalTiles = layer->gridCols * layer->gridRows;
            for(int t = 0; t < totalTiles; t++){
                Tile *tile = &layer->tiles[t];

                if (isPageVisible) {
                    if (!tile->isAllocated && tile->strokeCount > 0 && bakedThisFrame < MAX_BAKES_PER_FRAME) {
                        BakeTile(doc, layer, t % layer->gridCols, t / layer->gridCols);
                        tile->isDirty = false;
                        bakedThisFrame++;
                    }
                    else if (tile->isDirty && bakedThisFrame < MAX_BAKES_PER_FRAME) {
                        if (tile->strokeCount > 0) {
                            BakeTile(doc, layer, t % layer->gridCols, t / layer->gridCols);
                        } else if (tile->isAllocated) {
                            UnloadRenderTexture(tile->texture);
                            tile->isAllocated = false;
                        }
                        tile->isDirty = false;
                        bakedThisFrame++;
                    }
                } else {
                    if (tile->isAllocated) {
                        UnloadRenderTexture(tile->texture);
                        tile->isAllocated = false;
                        tile->isDirty = false;
                    }
                }
            }
        }
    }
}
Texture2D GenerateSmoothBrush(void){
    int size = 128;
    Image img = GenImageColor(size, size, BLANK);
    float center = size/ 2.0f;
    float radius = center - 2.0f;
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
    CacheTexture("penBrush", softBrushTex);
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
    float srcW = exactW * renderScale * 2.0f;
    float srcH = exactH * renderScale * 2.0f;
    float srcY = (float)tile->texture.texture.height - srcH;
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
void DrawPageBackground(Document *doc, BgPattern pattern, float pageYOffset){
    Color lineColor = doc->patternColor.a == 0 ? (Color){200,215,230,255} : doc->patternColor;
    Color marginColor = (Color){255, 150, 150, 180};
    float spacing = doc->patternSpacing <= 5.0f ? 30.0f : doc->patternSpacing;

    if (pattern == BG_LINED){
        DrawLine(80, pageYOffset, 80, pageYOffset + doc->pageHeight, marginColor);
        for(int y = 80; y < doc->pageHeight; y+=spacing){
            DrawLine(0, pageYOffset + y, doc->pageWidth, pageYOffset + y, lineColor);
        }
    }
    else if(pattern == BG_GRID){
        for(int x = 30; x < doc->pageWidth; x+=spacing)
            DrawLine(x, pageYOffset, x, pageYOffset + doc->pageHeight, lineColor);
        for(int y = 30; y < doc->pageHeight; y+=spacing)
            DrawLine(0, pageYOffset + y, doc->pageWidth, pageYOffset + y, lineColor);
    }
    else if (pattern == BG_DOTS){
        for(int x = 30; x < doc->pageWidth; x+=spacing){
            for(int y = 30; y < doc->pageHeight; y+=spacing)
                DrawCircle(x, pageYOffset + y, 2.0f, lineColor);
        }
    }
}
void GUILayerPanel(Document *doc, Stroke currentStroke){
    int barY = 20;
    int barHeight = 140;
    Page *aPage = &doc->pages[doc->activePage];
    int pW = 300;
    int pH = 60 + (aPage->layerCount * 125) + (aPage->layerCount > 1 ? 50 : 0);
    int pX = 1400 - pW - 20;
    int pY = barY + barHeight + 20;

    DrawRectangleRounded((Rectangle){pX + 5, pY + 5, pW, pH}, 0.1f, 10, (Color){0,0,0,100});
    DrawRectangleRounded((Rectangle){pX, pY, pW, pH}, 0.1f, 10, (Color){35,35,40, 245});
    DrawRectangleRoundedLinesEx((Rectangle){pX, pY, pW, pH}, 0.1f, 10, 2.0f, (Color){60,60,65,255});

    DrawText("Layers", pX + 20, pY + 18, 20, WHITE);
    if(GUIButton((Rectangle){pX + pW -50, pY + 10, 35, 35}, "+", false)) AddLayerToPage(aPage, doc->pageWidth, doc->pageHeight, doc->renderScale);

    int lY = pY + 60;
    for(int l = aPage->layerCount - 1; l >=0; l--){
        Layer *layer = &aPage->layers[l];
        if(GUIButton((Rectangle){pX+10, lY + 45,35, 35}, layer->isVisible ? "O" : "-", layer->isVisible))
            layer->isVisible= !layer->isVisible;

        Rectangle thumbRec = {pX + 60, lY + 6, 80, 113};
        DrawRectangleRec(thumbRec, RAYWHITE);

        if(layer->tiles != NULL) {
            BeginScissorMode(thumbRec.x, thumbRec.y, thumbRec.width, thumbRec.height);
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);

            float logicalTileSize = TILE_SIZE / doc->renderScale;
            float scaleX = thumbRec.width / doc->pageWidth;
            float scaleY = thumbRec.height / doc->pageHeight;

            for (int row = 0; row < layer->gridRows; row++) {
                for (int col = 0; col < layer->gridCols; col++) {
                    int tileIdx = (row * layer->gridCols) + col;
                    Tile *tile = &layer->tiles[tileIdx];

                    if (tile->isAllocated && tile->texture.id != 0) {
                        float destX = thumbRec.x + (col * logicalTileSize * scaleX);
                        float destY = thumbRec.y + (row * logicalTileSize * scaleY);
                        float destW = logicalTileSize * scaleX;
                        float destH = logicalTileSize * scaleY;

                        Rectangle dest = {destX, destY, destW, destH};
                        Rectangle src = {0, 0, (float)tile->texture.texture.width, -(float)tile->texture.texture.height};

                        DrawTexturePro(tile->texture.texture, src, dest, (Vector2){0,0}, 0.0f, WHITE);
                    }
                }
            }
            EndBlendMode();
            EndScissorMode();
        }

        if(doc->isDrawing && doc->activePage >= 0 && l == aPage->activeLayer){
            BeginScissorMode(thumbRec.x, thumbRec.y, thumbRec.width, thumbRec.height);
            Camera2D thumbCam = {0};
            //thumbCam.target = (Vector2){0,0};
            thumbCam.offset = (Vector2){thumbRec.x, thumbRec.y};
            thumbCam.zoom = thumbRec.width / doc->pageWidth;
            BeginMode2D(thumbCam);
            RenderStroke(*doc, &currentStroke, 0);
            EndMode2D();
            EndScissorMode();
        }

        DrawRectangleLinesEx(thumbRec, 1.0f, LIGHTGRAY);

        if(GUIButton((Rectangle){pX+155,lY+ 42, pW - 170,40}, TextFormat("Layer %d", l+1), aPage->activeLayer == l))
            aPage->activeLayer = l;
        lY+=125;
    }
    if(aPage->layerCount > 1){
        if(GUIButton((Rectangle){pX + 10, lY + 5, pW - 20, 35}, "Delete Layer", false))
            DeleteActiveLayer(aPage);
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
                    if(layer->tiles[i].isAllocated) UnloadRenderTexture(layer->tiles[i].texture);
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
void GUIPage(Document *doc, Stroke *currentStroke, int p, int pageYOffset, Camera2D camera, Vector2 mouseWorldPos){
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
            RenderStroke(*doc, currentStroke, pageYOffset);
            EndBlendMode();
        }
    }

    DrawRectangle(0, pageYOffset, doc->pageWidth, 40, (Color){200,200,200,255});
    DrawText("|||", doc->pageWidth/2 - MeasureText("|||", 20)/ 2, pageYOffset + 10, 20, DARKGRAY);

    EndScissorMode();

    Color borderColor = (p == doc->activePage) ? SKYBLUE : LIGHTGRAY;
    int borderThickness = (p == doc->activePage) ? 4 : 1;
    DrawRectangleLinesEx((Rectangle){0, pageYOffset, doc->pageWidth, doc->pageHeight}, borderThickness, borderColor);

    float btnX = doc->pageWidth + 20;
    float btnY = pageYOffset + 20;

    Rectangle btnBefore = {btnX, btnY, 110, 35};
    Rectangle btnDelete = {btnX, btnY + 45, 110, 35};
    Rectangle btnAfter = {btnX, btnY + 90, 110, 35};

    bool hoverBefore = CheckCollisionPointRec(mouseWorldPos, btnBefore);
    bool hoverDelete = CheckCollisionPointRec(mouseWorldPos, btnDelete);
    bool hoverAfter = CheckCollisionPointRec(mouseWorldPos, btnAfter);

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

    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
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
        GUIPage(doc, &doc->tool.currentStroke, p, pageYOffset, camera, mouseWorldPos);
    }
    if(endPage == doc->pageCount - 1){
        float btnY = doc->pageCount * pageStride - PAGE_GAP + 20;
        Rectangle btnAddPage = {0.0f, btnY, doc->pageWidth, 50.0f};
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
        DrawRectangle(0, floatY, doc->pageWidth, 40, SKYBLUE);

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
void RenderUI(Document *doc, Settings* settings, Vector2 mousePos,
            BindState* listeningForBind, AppState *appState){

    GUISetEnabled(!settings->showSettings);
    if(GUIHeaderDock(doc, settings, mousePos)){
        *appState = STATE_MENU;
    }
    if(doc->enableLayers && !settings->showSettings){
        GUILayerPanel(doc, doc->tool.currentStroke);
    }
    if(settings->showSettings){
        GUISetEnabled(true);
        SettingsPage(doc, settings, listeningForBind);
    }
    GUISetEnabled(true);
}
void ExportPageToPNG(Document *doc, int pageIndex, const char *filepath){
    if(pageIndex < 0 || pageIndex >= doc->pageCount) return;

    RenderTexture2D exportTex = LoadRenderTexture2DOnly(doc->pageWidth, doc->pageHeight);
    BeginTextureMode(exportTex);
    ClearBackground(RAYWHITE);

    DrawPageBackground(doc, doc->pattern, 0);

    Page *page = &doc->pages[pageIndex];
    for(int l = 0; l < page->layerCount; l++){
        Layer *layer = &page->layers[l];
        if(!layer->isVisible) continue;

        if(layer->tiles != NULL){
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
            float logicalTileSize = TILE_SIZE / doc->renderScale;

            for (int row = 0; row < layer->gridRows; row++) {
                for (int col = 0; col < layer->gridCols; col++) {
                    int tileIdx = (row * layer->gridCols) + col;
                    Tile *tile = &layer->tiles[tileIdx];

                   if (tile->isAllocated && tile->texture.id != 0) {
                        DrawTile(tile, col, row, logicalTileSize, 0.0f, doc->pageWidth, doc->pageHeight, doc->renderScale, NULL);
                    }
                }
            }
            EndBlendMode();
        }
    }
    EndTextureMode();

    Image img = LoadImageFromTexture(exportTex.texture);
    Async_ExportPNG(img, filepath);
    UnloadRenderTexture(exportTex);
}

static void EnsureTileAllocated(Tile *tile){
    if(!tile->isAllocated){
        tile->texture = LoadRenderTexture2DOnly(TILE_SIZE * 2, TILE_SIZE * 2);
        SetTextureFilter(tile->texture.texture, TEXTURE_FILTER_BILINEAR);
        tile->isAllocated = true;

        BeginTextureMode(tile->texture);
        ClearBackground(BLANK);
        EndTextureMode();
    }
}

void BakeTile(Document *doc, Layer *layer, int col, int row){
    Tile *tile = &layer->tiles[(row * layer->gridCols) + col];
    EnsureTileAllocated(tile);

    BeginTextureMode(tile->texture);
    ClearBackground(BLANK);

    Camera2D tileCam = {0};
    tileCam.offset = (Vector2){-(float)(col * TILE_SIZE * 2.0f), -(float)(row * TILE_SIZE * 2.0f)};
    tileCam.zoom = doc->renderScale * 2.0f;

    BeginMode2D(tileCam);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    for(int idx = 0; idx < tile->strokeCount; idx++){
        RenderStroke(*doc, &layer->strokes[tile->strokeIndices[idx]], 0);
    }
    EndBlendMode();
    EndMode2D();
    EndTextureMode();
}

void BakeStrokeToTile(Document *doc, Tile *tile, Stroke *stroke, int col, int row){
    EnsureTileAllocated(tile);
    BeginTextureMode(tile->texture);
    Camera2D tileCam = {0};
    tileCam.offset = (Vector2){-(float)(col * TILE_SIZE * 2.0f), -(float)(row * TILE_SIZE * 2.0f )};
    tileCam.zoom = doc->renderScale * 2.0f;

    BeginMode2D(tileCam);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    RenderStroke(*doc, stroke, 0);
    EndBlendMode();
    EndMode2D();
    EndTextureMode();
}
