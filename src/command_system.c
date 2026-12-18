#include "include/command_system.h"
#include "include/document.h"
#include "include/memory.h"
#include "include/doc_management.h"
#include "include/brush_engine.h"
#include "include/renderer.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_UNDO 50

static Command undoStack[MAX_UNDO];
static int undoTop = 0;

static Command redoStack[MAX_UNDO];
static int redoTop = 0;

static void ClearRedoStack(void){
    for(int i = 0; i < redoTop; i++){
        if(redoStack[i].type == CMD_DRAW_STROKE && redoStack[i].strokeData.points){
            free(redoStack[i].strokeData.points);
        }
    }
    redoTop = 0;
}
void ClearCommandHistory(void){
    for(int i = 0; i < undoTop; i++){
        if(undoStack[i].type == CMD_ERASE_STROKE && undoStack[i].strokeData.points){
            free(undoStack[i].strokeData.points);
        }
    }
    undoTop = 0;
    ClearRedoStack();
}
void InitCommandSystem(void){
    undoTop= 0;
    redoTop = 0;
}
static void PushUndoInternal(Command cmd){
    if(undoTop >= MAX_UNDO){
        if(undoStack[0].type == CMD_ERASE_STROKE && undoStack[0].strokeData.points){
            free(undoStack[0].strokeData.points);
        }
        for(int i = 0; i < MAX_UNDO - 1; i++){
            undoStack[i] = undoStack[i + 1];
        }
        undoTop--;
    }
    undoStack[undoTop++] = cmd;
}
static void PushRedoInternal(Command cmd) {
    if (redoTop >= MAX_UNDO) {
        if (redoStack[0].type == CMD_DRAW_STROKE && redoStack[0].strokeData.points) {
            free(redoStack[0].strokeData.points);
        }
        for (int i = 0; i < MAX_UNDO - 1; i++) redoStack[i] = redoStack[i + 1];
        redoTop--;
    }
    redoStack[redoTop++] = cmd;
}
void PushDrawCommand(int page, int layer, Stroke *stroke){
    ClearRedoStack();

    Command cmd = {0};
    cmd.type = CMD_DRAW_STROKE;
    cmd.pageIndex = page;
    cmd.layerIndex = layer;

    cmd.strokeData = *stroke;

    PushUndoInternal(cmd);
}

void PushEraseCommand(int page, int layer, Stroke *stroke, int index){
    ClearRedoStack();
    Command cmd = {0};
    cmd.type = CMD_ERASE_STROKE;
    cmd.pageIndex = page;
    cmd.layerIndex = layer;
    cmd.strokeIndex = index;

    cmd.strokeData = *stroke;

    PushUndoInternal(cmd);
}
static void RebakeStrokeTiles(Document *doc, Layer *layer, Stroke *stroke){
    if(!layer->tiles ) return;
    StrokeAABB bounds = CalculateStrokeAABB(stroke);
    TileRange tr = GetTileRange(bounds, doc->renderScale, layer->gridCols, layer->gridRows);
    for(int row = tr.startRow; row <= tr.endRow; row++){
        for(int col = tr.startCol; col <= tr.endCol; col++){
            BakeTile(doc,layer,col,row);
        }
    }
}
static void RegisterStrokeInTiles(Document *doc, Layer *layer, int strokeIdx){
    if(!layer->tiles) return;
    StrokeAABB bounds = CalculateStrokeAABB(&layer->strokes[strokeIdx]);
    TileRange tr = GetTileRange(bounds, doc->renderScale, layer->gridCols, layer->gridRows);
    for(int row = tr.startRow; row <= tr.endRow; row++){
        for(int col = tr.startCol; col <=tr.endCol; col++){
            AddStrokeToTile(&layer->tiles[(row * layer->gridCols) + col], strokeIdx);
            BakeTile(doc, layer, col, row);
        }
    }
}
void UndoCommand(Document *doc) {
    if (undoTop <= 0) return;

    Command cmd = undoStack[--undoTop];
    if (cmd.pageIndex >= doc->pageCount) return;
    Page *page = &doc->pages[cmd.pageIndex];
    if (cmd.layerIndex >= page->layerCount) return;
    Layer *layer = &page->layers[cmd.layerIndex];

    if (cmd.type == CMD_DRAW_STROKE) {
        if (layer->strokeCount <= 0) return;
        int removedIdx = layer->strokeCount - 1;
        cmd.strokeData = layer->strokes[removedIdx];

        RemoveStrokeFromLayer(layer, removedIdx);
        RebakeStrokeTiles(doc, layer, &cmd.strokeData);
        PushRedoInternal(cmd);
    }
    else if (cmd.type == CMD_ERASE_STROKE) {
        if (layer->strokeCount >= layer->capacity) {
            layer->capacity = layer->capacity == 0 ? 32 : layer->capacity * 2;
            layer->strokes = (Stroke *)realloc(layer->strokes, layer->capacity * sizeof(Stroke));
        }
        for (int i = layer->strokeCount; i > cmd.strokeIndex; i--) {
            layer->strokes[i] = layer->strokes[i - 1];
        }
        layer->strokes[cmd.strokeIndex] = cmd.strokeData;
        layer->strokeCount++;

        if (layer->tiles) {
            int totalTiles = layer->gridCols * layer->gridRows;
            for (int t = 0; t < totalTiles; t++) {
                Tile *tile = &layer->tiles[t];
                for (int i = 0; i < tile->strokeCount; i++) {
                    if (tile->strokeIndices[i] >= cmd.strokeIndex) tile->strokeIndices[i]++;
                }
            }
        }

        RegisterStrokeInTiles(doc, layer, cmd.strokeIndex);
        PushRedoInternal(cmd);
    }
}

void RedoCommand(Document *doc) {
    if (redoTop <= 0) return;

    Command cmd = redoStack[--redoTop];
    if (cmd.pageIndex >= doc->pageCount) return;
    Page *page = &doc->pages[cmd.pageIndex];
    if (cmd.layerIndex >= page->layerCount) return;
    Layer *layer = &page->layers[cmd.layerIndex];

    if (cmd.type == CMD_DRAW_STROKE) {
        AddStrokeToLayer(layer, cmd.strokeData);
        RegisterStrokeInTiles(doc, layer, layer->strokeCount - 1);
        PushUndoInternal(cmd);
    }
    else if (cmd.type == CMD_ERASE_STROKE) {
        if (cmd.strokeIndex < 0 || cmd.strokeIndex >= layer->strokeCount) return;
        cmd.strokeData = layer->strokes[cmd.strokeIndex];

        RemoveStrokeFromLayer(layer, cmd.strokeIndex);
        RebakeStrokeTiles(doc, layer, &cmd.strokeData);
        PushUndoInternal(cmd);
    }
}
