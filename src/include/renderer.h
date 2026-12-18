#ifndef RENDERER_H
#define RENDERER_H

#include "raylib.h"
#include "document.h"
#include "settings.h"
#include <math.h>
typedef struct {
    int startCol, endCol;
    int startRow, endRow;
} TileRange;
static inline TileRange GetTileRange(StrokeAABB b, float renderScale, int gridCols, int gridRows){
    TileRange r;
    r.startCol = (int)floor((b.minX * renderScale) / TILE_SIZE);
    r.endCol = (int)floor((b.maxX * renderScale) / TILE_SIZE);
    r.startRow = (int)floor((b.minY * renderScale) / TILE_SIZE);
    r.endRow = (int)floor((b.maxY * renderScale) / TILE_SIZE);

    if(r.startCol < 0) r.startCol = 0;
    if(r.startRow < 0) r.startRow = 0;
    if(r.endCol >= gridCols) r.endCol = gridCols - 1;
    if(r.endRow >= gridRows) r.endRow = gridRows - 1;
    return r;
}
void InitRenderer(Document* doc);
void BeginPageClipping(float pageWidth, float pageHeight, float pageYOffset, Camera2D camera);
void DrawPageBackground(Document *doc, BgPattern pattern, float pageYOffset);
void GUILayerPanel(Document *doc, Stroke currentStroke);
void RebakeAllLayers(Document *doc);
void GUIPage(Document *doc, Stroke *currentStroke, int p, int pageYOffset, Camera2D camera, Vector2 mouseWorldPos);

void RenderWorkspace(Document* doc, Settings* settings, Camera2D camera,
                     int draggedPage, float dragOffsetY, Vector2 mouseWorldPos,
                     bool guiClicked, bool isMouseInsideCanvas);

void RenderUI(Document* doc, Settings* settings, Vector2 mousePos,
              BindState* listeningForBind, AppState *appState);
void ExportPageToPNG(Document *doc, int pageIndex, const char *filepath);
void ManageTileMemory(Document *doc, Camera2D camera);

void BakeTile(Document *doc, Layer *layer, int col, int row);
void BakeStrokeToTile(Document *doc, Tile *tile, Stroke *stroke, int col, int row);
#endif
