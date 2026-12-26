#include "include/command_system.h"
#include "include/brush_engine.h"
#include "include/document.h"
#include "include/memory.h"
#include "include/renderer.h"
#include <stdlib.h>
#define MAX_UNDO 50

static Command undoStack[MAX_UNDO];
static int undoTop = 0;

static Command redoStack[MAX_UNDO];
static int redoTop = 0;
static void FreeUndoCommandData(Command *cmd){
    if(cmd->type == CMD_ERASE_STROKE && cmd->strokeData.points){
        free(cmd->strokeData.points);
        cmd->strokeData.points = NULL;
    }
}
static void FreeRedoCommandData(Command *cmd){
    if(cmd->type == CMD_DRAW_STROKE && cmd->strokeData.points){
        free(cmd->strokeData.points);
        cmd->strokeData.points = NULL;
    }
}
static void ClearRedoStack(void){
    for(int i = 0; i < redoTop; i++){
        FreeRedoCommandData(&redoStack[i]);
    }
    redoTop = 0;
}
void ClearCommandHistory(void){
    for(int i = 0; i < undoTop; i++){
        FreeUndoCommandData(&undoStack[i]);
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
        FreeUndoCommandData(&undoStack[0]);
        for(int i = 0; i < MAX_UNDO - 1; i++){
            undoStack[i] = undoStack[i + 1];
        }
        undoTop--;
    }
    undoStack[undoTop++] = cmd;
}
static void PushRedoInternal(Command cmd) {
    if (redoTop >= MAX_UNDO) {
        FreeRedoCommandData(&redoStack[0]);
        for (int i = 0; i < MAX_UNDO - 1; i++) redoStack[i] = redoStack[i + 1];
        redoTop--;
    }
    redoStack[redoTop++] = cmd;
}
void PushDrawCommand(int page, int layer,const Stroke *stroke, int index){
    ClearRedoStack();

    Command cmd = {0};
    cmd.type = CMD_DRAW_STROKE;
    cmd.pageIndex = page;
    cmd.layerIndex = layer;
    cmd.strokeIndex = index;
    cmd.strokeData = *stroke;

    PushUndoInternal(cmd);
}

void PushEraseCommand(int page, int layer, const Stroke *stroke, int index){
    ClearRedoStack();
    Command cmd = {0};
    cmd.type = CMD_ERASE_STROKE;
    cmd.pageIndex = page;
    cmd.layerIndex = layer;
    cmd.strokeIndex = index;

    cmd.strokeData = *stroke;

    PushUndoInternal(cmd);
}
static Layer* ResolveLayer(Document *doc, int pageIdx, int layerIdx){
    if(!doc || pageIdx < 0 || pageIdx >= doc->pageCount) return NULL;
    Page *page = &doc->pages[pageIdx];
    if(layerIdx < 0 || layerIdx >= page->layerCount) return NULL;
    return &page->layers[layerIdx];
}
static void MarkRangeDirty(const Document *doc, Layer *layer, StrokeAABB bounds){
    if(!layer->tiles || layer->gridCols <= 0 || layer->gridRows <=0) return;
    TileRange tr = GetTileRange(bounds, doc->renderScale, layer->gridCols, layer->gridRows);
    for(int row = tr.startRow; row <= tr.endRow; row++){
        for(int col = tr.startCol; col <= tr.endCol; col++){
            Tile *tile = &layer->tiles[(row * layer->gridCols) + col];
            if(tile->isAllocated){
                tile->isDirty = true;
            }
        }
    }
}

static bool InsertStrokeIntoLayer(Document *doc, Layer *layer, int index, Stroke stroke){
    if(index < 0) index = 0;
    if(index > layer->strokeCount) index = layer->strokeCount;

    if(layer->strokeCount >= layer->capacity){
        int newCap = layer->capacity == 0 ? 32 : layer->capacity * 2;
        Stroke *grown = (Stroke *)realloc(layer->strokes, (size_t)newCap * sizeof(Stroke));
        if(!grown) return false;

        layer->strokes = grown;
        layer->capacity = newCap;
    }

    for(int i = layer->strokeCount; i > index; i--){
        layer->strokes[i] = layer->strokes[i - 1];
    }
    layer->strokes[index] = stroke;
    layer->strokeCount++;

    if(layer->tiles && layer->gridCols > 0 && layer->gridCols > 0){
        int totalTiles = layer->gridCols * layer->gridRows;
        for(int t = 0; t < totalTiles; t++){
            Tile * tile = &layer->tiles[t];
            for(int i = 0; i < tile->strokeCount; i++){
                if(tile->strokeIndices[i] >= index){
                    tile->strokeIndices[i]++;
                }
            }
        }

        StrokeAABB bounds = CalculateStrokeAABB(&layer->strokes[index]);
        TileRange tr = GetTileRange(bounds, doc->renderScale, layer->gridCols, layer->gridRows);
        for(int row = tr.startRow; row <= tr.endRow; row++){
            for(int col = tr.startCol; col <= tr.endCol; col++){
                Tile *tile = &layer->tiles[(row * layer->gridCols) + col];
                AddStrokeToTile(tile, index);
                if(tile->isAllocated){
                    tile->isDirty = true;
                }
            }
        }
    }
    return true;
}


void UndoCommand(Document *doc) {
    if (undoTop <= 0) return;

    Command cmd = undoStack[--undoTop];
    Layer *layer = ResolveLayer(doc, cmd.pageIndex, cmd.layerIndex);
    if(!layer){
        FreeUndoCommandData(&cmd);
        return;
    }
    if (cmd.type == CMD_DRAW_STROKE) {
        if (layer->strokeCount <= 0 || cmd.strokeIndex >= layer->strokeCount) return;
        cmd.strokeData = layer->strokes[cmd.strokeIndex];
        StrokeAABB bounds = CalculateStrokeAABB(&cmd.strokeData);
        RemoveStrokeFromLayer(layer, cmd.strokeIndex);
        MarkRangeDirty(doc, layer, bounds);
        PushRedoInternal(cmd);
    }
    else if (cmd.type == CMD_ERASE_STROKE) {
        if(cmd.strokeIndex < 0 || cmd.strokeIndex >= layer->strokeCount){
            FreeUndoCommandData(&cmd);
            return;
        }

        PushRedoInternal(cmd);
    }
}

void RedoCommand(Document *doc) {
    if (redoTop <= 0) return;

    Command cmd = redoStack[--redoTop];

    Layer *layer = ResolveLayer(doc, cmd.pageIndex, cmd.layerIndex);
    if(!layer){
        FreeRedoCommandData(&cmd);
        return;
    }

    if (cmd.type == CMD_DRAW_STROKE) {
        if(!InsertStrokeIntoLayer(doc, layer, cmd.strokeIndex, cmd.strokeData)){
            FreeRedoCommandData(&cmd);
            return;
        }
        PushUndoInternal(cmd);
    }
    else if (cmd.type == CMD_ERASE_STROKE) {
        if (cmd.strokeIndex < 0 || cmd.strokeIndex >= layer->strokeCount) return;
        cmd.strokeData = layer->strokes[cmd.strokeIndex];
        StrokeAABB bounds = CalculateStrokeAABB(&cmd.strokeData);
        RemoveStrokeFromLayer(layer, cmd.strokeIndex);
        MarkRangeDirty(doc, layer, bounds);
        PushUndoInternal(cmd);
    }
}
