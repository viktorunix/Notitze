#include "include/editor_ui.h"
#include "include/async_worker.h"
#include "include/brush_engine.h"
#include "include/command_system.h"
#include "include/config.h"
#include "include/file_saving.h"
#include "include/gui.h"
#include "include/memory.h"
#include "include/raylib.h"

Rectangle UI_GetHeaderDockBounds(void){
    float barX = (float)(VIRTUAL_WIDTH - DOCK_WIDTH) / 2.0f;
    return (Rectangle){barX, (float)DOCK_Y, (float)DOCK_WIDTH, (float)DOCK_HEIGHT};
}

Rectangle UI_GetLayerPanelBounds(const Document *doc){
    if(!doc || doc->pageCount <= 0 || doc->activePage < 0 || doc->activePage >= doc->pageCount){
        return (Rectangle){0};
    }

    int layerCount = doc->pages[doc->activePage].layerCount;
    float pW = (float)LAYER_PANEL_WIDTH;
    float pH = (float)(LAYER_PANEL_HEADER_H + (layerCount * LAYER_ROW_HEIGHT) +
        (layerCount > 1 ? LAYER_DELETE_ROW_H : 0));

    float pX = (float)(VIRTUAL_WIDTH - LAYER_PANEL_WIDTH - LAYER_PANEL_MARGIN);
    float pY = (float)(DOCK_Y + DOCK_HEIGHT + LAYER_PANEL_MARGIN);
    return (Rectangle){pX, pY, pW, pH};
}

bool UI_IsPointOverEditorUI(const Document *doc, const Settings *settings, Vector2 virtualMousePos){
    if(settings->showSettings) return true;

    Rectangle dockBounds = UI_GetHeaderDockBounds();
    if(CheckCollisionPointRec(virtualMousePos, dockBounds)) return true;

    // prevents accidental drawing around the dock
    if(virtualMousePos.y < (float)(DOCK_Y + DOCK_HEIGHT)) return true;

    if(doc->enableLayers){
        Rectangle layerBounds = UI_GetLayerPanelBounds(doc);
        if(layerBounds.width > 0.0f && CheckCollisionPointRec(virtualMousePos, layerBounds)){
            return true;
        }
    }
    return false;
}

bool GUIHeaderDock(Document *doc, Settings *settings, Vector2 mousePos){
    Rectangle uiBounds = UI_GetHeaderDockBounds();
    int barX = (int)uiBounds.x;
    int barY = (int)uiBounds.y;
    int barWidth = (int)uiBounds.width;
    int barHeight = (int)uiBounds.height;

    DrawRectangleRounded((Rectangle){(float)(barX + 5), (float)(barY + 5), (float)barWidth, (float)barHeight},
        0.2f, 16, (Color){0,0,0,100});
    DrawRectangleRounded(uiBounds, 0.2f, 16, (Color){35,35,40, 245});
    DrawRectangleRoundedLinesEx(uiBounds, 0.2f,16,2.0f, (Color){60, 60, 65, 255});

    int btnH = 46;
    int gap = 15;

    //row 1

    int r1Width = 1000;
    int curX = barX + (barWidth - r1Width)/2;
    int curY = barY + 15;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 70, (float)btnH}, "Pen", doc->activeBrush == BRUSH_PEN)) doc->activeBrush = BRUSH_PEN;
        curX += 70 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 90, (float)btnH}, "Pencil", doc->activeBrush == BRUSH_PENCIL)) doc->activeBrush = BRUSH_PENCIL;
        curX += 90 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 70, (float)btnH}, "High", doc->activeBrush == BRUSH_HIGHLIGHTER)) doc->activeBrush = BRUSH_HIGHLIGHTER;
        curX += 70 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 70, (float)btnH}, "Line", doc->activeBrush == BRUSH_LINE)) doc->activeBrush = BRUSH_LINE;
        curX += 70 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 70, (float)btnH}, "Rect", doc->activeBrush == BRUSH_RECTANGLE)) doc->activeBrush = BRUSH_RECTANGLE;
        curX += 70 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 80, (float)btnH}, "Circle", doc->activeBrush == BRUSH_CIRCLE)) doc->activeBrush = BRUSH_CIRCLE;
        curX += 80 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 80, (float)btnH}, "Eraser", doc->activeBrush == BRUSH_ERASER)) doc->activeBrush = BRUSH_ERASER;
        curX += 80 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 100, (float)btnH}, "TextBox", doc->activeBrush == BRUSH_TEXT)) doc->activeBrush = BRUSH_TEXT;
        curX += 100 + 30;

    for(int i = 0; i < 5; i++){
        Vector2 center = {(float)(curX + 20), curY + btnH / 2.0f};
        if(!settings->showSettings && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)){
            if(CheckCollisionPointCircle(mousePos, center, 20.0f)){
                settings->currentBrushColors[settings->currentBrushColorsIndex] = i;
            }
        }
        if(i == settings->currentBrushColors[settings->currentBrushColorsIndex]){
            DrawCircleV(center, 24, WHITE);
        }
        DrawCircleV(center, 20, settings->pallete[i]);
        DrawCircleLines((int)center.x, (int)center.y, 20, (Color){0,0,0,100});
        curX +=45;
    }

    //row 2
    curX = barX + 20;
    curY = barY + 15 + btnH + 15;
    DrawText("Brush Size", curX, curY, 20, LIGHTGRAY);
    GUISlider((Rectangle){(float)curX, (float)(curY + 30), 100, 16},
        &settings->currentBrushThicknesses[settings->currentBrushThicknessIndex], 1.0f, 99.0f);

    curX += 120 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 80, (float)btnH}, "Home", false)) {
        Async_SaveToNotebook(NOTEBOOK_FILE, doc);
        return true;
    }
    curX += 80 + gap;

    if (GUIButton((Rectangle){(float)curX, (float)curY, 100, (float)btnH}, "Exp NTZ", false)) {
        const char *path = ShowSaveFileDialog();
        if (path) Async_SaveDocumentBinary(path, doc);
    }
    curX += 100 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 100, (float)btnH}, "Exp PNG", false)) {
        doc->pendingAction = (PendingAction){ACT_EXPORT_PNG, doc->activePage};
    }
    curX += 100 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 80, (float)btnH}, "Import", false) && !Async_IsBusy()) {
        const char *path = ShowOpenFileDialog();
        if (path) {
            LoadDocumentBinary(path, doc);
            doc->notebookIndex = -1;
        }
    }
    curX += 80 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 80, (float)btnH}, "Undo", false)) UndoCommand(doc);
    curX += 80 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 80, (float)btnH}, "Redo", false)) RedoCommand(doc);
    curX += 80 + gap;
    if (GUIButton((Rectangle){(float)curX, (float)curY, 100, (float)btnH}, "Settings", settings->showSettings)) {
        settings->showSettings = !settings->showSettings;
    }

    return false;
}

void GUILayerPanel(Document *doc, Stroke *currentStroke){
    Rectangle panel = UI_GetLayerPanelBounds(doc);
    if (panel.width <= 0.0f) return;

    Page *activePage = &doc->pages[doc->activePage];
    int pX = (int)panel.x;
    int pY = (int)panel.y;
    int pW = (int)panel.width;
    int pH = (int)panel.height;

    DrawRectangleRounded((Rectangle){(float)(pX + 5), (float)(pY + 5), (float)pW, (float)pH},
        0.1f, 10, (Color){0,0,0,100});
    DrawRectangleRounded(panel, 0.1f, 10, (Color){35,35,40,245});
    DrawRectangleRoundedLinesEx(panel, 0.1f, 10, 2.0f, (Color){60, 60, 65, 255});

    DrawText("Layers", pX + 20, pY + 18, 20, WHITE);
    if (GUIButton((Rectangle){(float)(pX + pW - 50), (float)(pY + 10), 35, 35}, "+", false)) {
        AddLayerToPage(activePage, doc->pageWidth, doc->pageHeight, doc->renderScale);
    }

    int lY = pY + LAYER_PANEL_HEADER_H;
    for(int l = activePage->layerCount - 1; l >= 0; l--){
        Layer *layer = &activePage->layers[l];
        if(GUIButton((Rectangle){(float)(pX + 10), (float)(lY + 45),35,35},
            layer->isVisible ? "O" : "-", layer->isVisible)){
                layer->isVisible = !layer->isVisible;
        }

        Rectangle thumbRec = {(float)(pX + 60), (float)(lY + 6), 80, 113};
        DrawRectangleRec(thumbRec, RAYWHITE);

        if(layer->tiles != NULL){
            BeginScissorMode((int)thumbRec.x, (int)thumbRec.y, (int)thumbRec.width, (int)thumbRec.height);
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);

            float logicalTileSize = (float)TILE_SIZE / doc->renderScale;
            float scaleX = thumbRec.width / doc->pageWidth;
            float scaleY = thumbRec.height / doc->pageHeight;

            for(int row = 0; row < layer->gridRows; row++){
                for(int col = 0; col < layer->gridCols; col++){
                    int tileIdx = (row * layer->gridCols) + col;
                    Tile *tile = &layer->tiles[tileIdx];

                    if(tile->isAllocated && tile->texture.id != 0){
                        Rectangle dest = {
                            thumbRec.x + (col * logicalTileSize * scaleX),
                            thumbRec.y + (row * logicalTileSize * scaleY),
                            logicalTileSize * scaleX,
                            logicalTileSize * scaleY
                        };
                        Rectangle src = {0,0, (float)tile->texture.texture.width, -(float)tile->texture.texture.height};
                        DrawTexturePro(tile->texture.texture, src, dest, (Vector2){0,0}, 0.0f, WHITE);

                    }
                }
            }
            EndBlendMode();
            EndScissorMode();
        }
        if(doc->isDrawing && currentStroke != NULL && doc->activePage >= 0 && activePage->activeLayer){
            BeginScissorMode((int)thumbRec.x,(int)thumbRec.y,(int)thumbRec.width, (int)thumbRec.height);
            Camera2D thumbCam = {0};
            thumbCam.offset = (Vector2){thumbRec.x, thumbRec.y};
            thumbCam.zoom = thumbRec.width / doc->pageWidth;
            BeginMode2D(thumbCam);
            BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
            RenderStroke(doc, currentStroke, 0);
            EndBlendMode();
            EndMode2D();
            EndScissorMode();
        }
        DrawRectangleLinesEx(thumbRec, 1.0f, LIGHTGRAY);
        if (GUIButton((Rectangle){(float)(pX + 155), (float)(lY + 42), (float)(pW - 170), 40},
            TextFormat("Layer %d", l + 1), activePage->activeLayer == l)) {

            activePage->activeLayer = l;
        }
        lY += LAYER_ROW_HEIGHT;
    }
    if (activePage->layerCount > 1) {
        if (GUIButton((Rectangle){(float)(pX + 10), (float)(lY + 5), (float)(pW - 20), 35},
            "Delete Layer", false)) {

            DeleteActiveLayer(activePage);
        }
    }
}

void RenderUI(Document *doc, Settings *settings, Vector2 mousePos,
    BindState *listeningForBind, AppState *appState) {


    GUISetEnabled(!settings->showSettings);
    if (GUIHeaderDock(doc, settings, mousePos)) {
        *appState = STATE_MENU;
    }
    if (doc->enableLayers && !settings->showSettings) {
        GUILayerPanel(doc, &doc->tool.currentStroke);
    }
    if (settings->showSettings) {
        GUISetEnabled(true);
        SettingsPage(doc, settings, listeningForBind);
    }
    GUISetEnabled(true);
}
