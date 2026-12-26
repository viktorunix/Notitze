#include "include/doc_management.h"
#include "include/brush_engine.h"
#include "include/command_system.h"
#include "include/memory.h"
#include "include/paper.h"
#include "include/memory_arena.h"
#include "include/renderer.h"
#include <string.h>

void MoveActivePageUp(Document *doc){
    if(doc->activePage > 0){
        Page temp = doc->pages[doc->activePage];
        doc->pages[doc->activePage] = doc->pages[doc->activePage - 1];
        doc->pages[doc->activePage - 1] = temp;
        doc->activePage--;
        ClearCommandHistory();
    }
}

void MoveActivePageDown(Document *doc){
    if(doc->activePage < doc->pageCount - 1){
        Page temp = doc->pages[doc->activePage];
        doc->pages[doc->activePage] = doc->pages[doc->activePage + 1];
        doc->pages[doc->activePage + 1] = temp;
        doc->activePage++;
        ClearCommandHistory();
    }
}

void FinishStroke(Stroke *currentStroke, Document *doc){

    if(currentStroke->type == BRUSH_PEN || currentStroke->type == BRUSH_PENCIL || currentStroke->type == BRUSH_HIGHLIGHTER){
        float rdpTolerance = 0.25f;
        SimplifyStroke(currentStroke, rdpTolerance);
    }

    if(currentStroke->pointCount > 0 && currentStroke->points != NULL){
        StrokePoint *permanentPoints = (StrokePoint*)malloc(currentStroke->pointCount * sizeof(StrokePoint));
        if(!permanentPoints){
            ResetArena(&activeStrokeArena);
            *currentStroke = (Stroke){0};
            return;
        }
        memcpy(permanentPoints, currentStroke->points, currentStroke->pointCount * sizeof(StrokePoint));

        currentStroke->points = permanentPoints;
        currentStroke->capacity = currentStroke->pointCount;
    }
    ResetArena(&activeStrokeArena);
    bool validPage = (doc->activePage >= 0 && doc->activePage < doc->pageCount);
    if(validPage && ((currentStroke->type <= BRUSH_PENCIL && currentStroke->pointCount > 1) ||
       (currentStroke->type >= BRUSH_LINE && currentStroke->pointCount == 2) ||
        (currentStroke->type == BRUSH_TEXT && currentStroke->pointCount == 1))){

        Page* activePage = &doc->pages[doc->activePage];
        if(activePage->activeLayer >= 0 && activePage->activeLayer < activePage->layerCount){
            Layer *activeLayer = &activePage->layers[activePage->activeLayer];
            AddStrokeToLayer(activeLayer, *currentStroke);
            PushDrawCommand(doc->activePage, activePage->activeLayer, currentStroke, activeLayer->strokeCount - 1);

            StrokeAABB bounds = CalculateStrokeAABB(currentStroke);
            if(activeLayer->tiles != NULL && activeLayer->gridCols >0 && activeLayer->gridRows > 0){
                TileRange tr = GetTileRange(bounds, doc->renderScale, activeLayer->gridCols, activeLayer->gridRows);
                int newStrokeIndex = activeLayer->strokeCount - 1;
                for(int row = tr.startRow; row <= tr.endRow; row++){
                    for(int col = tr.startCol; col <= tr.endCol; col++){
                        int tileIndex = (row * activeLayer->gridCols) + col;
                        Tile *tile = &activeLayer->tiles[tileIndex];
                        AddStrokeToTile(tile, newStrokeIndex);
                        BakeStrokeToTile(doc, tile, currentStroke, col, row);
                    }
                }
            }
        } else if(currentStroke->points != NULL){
            free(currentStroke->points);
            currentStroke->points = NULL;
        }
    } else if(currentStroke->points != NULL){
        free(currentStroke->points);
        currentStroke->points = NULL;
    }
  *currentStroke = (Stroke){0};
}

void MovePageToIndex(Document *doc, int fromIndex, int toIndex){
    if(fromIndex < 0 || fromIndex >= doc->pageCount || fromIndex == toIndex) return;
    ClearCommandHistory();
    if(toIndex < 0) toIndex = 0;
    if(toIndex >= doc->pageCount) toIndex = doc->pageCount - 1;

    Page temp = doc->pages[fromIndex];
    if(fromIndex < toIndex){
        for(int i = fromIndex; i <toIndex;i++){
            doc->pages[i] = doc->pages[i + 1];
        }
    }else {
        for(int i = fromIndex; i > toIndex; i--){
            doc->pages[i] = doc->pages[i - 1];
        }
    }
    doc->pages[toIndex] = temp;
    doc->activePage = toIndex;
}

Document* CreateEmptyDocument(){
    Document *doc = (Document *)calloc(1, sizeof(Document));
    doc->ppi = 150;
    doc->pageFormat = FORMAT_A4;
    doc->pattern = BG_BLANK;
    doc->patternSpacing = 30.0f;
    doc->patternColor = (Color){200, 215,230, 255};
    doc->renderScale = 2.0f;


    doc->pressureEnabled = true;
    doc->enableLayers = false;
    doc->notebookIndex = -1;

    doc->tool.brushColor = BLACK;
    doc->tool.brushThickness = 3.0f;
    strcpy(doc->documentTitle, "Untitled Note");

    return doc;
}
