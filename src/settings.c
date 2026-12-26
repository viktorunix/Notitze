#include "include/settings.h"
#include "include/command_system.h"
#include "include/config.h"
#include "include/file_saving.h"
#include "include/gui.h"
#include "include/raylib.h"
#include "include/renderer.h"
#include "include/async_worker.h"
#include "include/binary_io.h"

const char* KeyToString(int key){
    if (key == 0) return "NONE";
    switch (key){
        case KEY_ENTER: return "ENTR";
        case KEY_SPACE: return "SPCE";
        case KEY_ESCAPE: return "ESC";
        case KEY_DELETE: return "DEL";
        case KEY_BACKSPACE: return "BKSP";
        case KEY_UP: return "UP";
        case KEY_DOWN: return "DOWN";
        case KEY_LEFT: return "LEFT";
        case KEY_RIGHT:return "RIGHT";
        case KEY_LEFT_SHIFT: return "LSHF";
        case KEY_LEFT_CONTROL: return "LCTRL";
        case KEY_LEFT_ALT: return "LALT";
        default:
            if(key >=32 && key <= 126)
                return TextFormat("%c", key);
            return "?";
    }
}
static float ClampFinite(float v, float lo, float hi, float fallback){
    if(!isfinite(v)) return fallback;
    if(v < lo) return lo;
    if(v > hi) return hi;
    return v;
}

#define SETTINGS_MAGIC "STZ2"
#define SETTINGS_VERSION 2u
#define PALETTE_SIZE 5u


void SettingsBinds(BindState *listeningForBind, Settings *settings){
    if(*listeningForBind != BIND_NONE){
        int pressedKey = GetKeyPressed();
        if(pressedKey != 0){
            if(pressedKey == KEY_ESCAPE) pressedKey = 0;

            switch(*listeningForBind){
                case BIND_PEN: settings->binds.keyPen = pressedKey; break;
                case BIND_HIGH: settings->binds.keyHigh = pressedKey; break;
                case BIND_LINE: settings->binds.keyLine = pressedKey; break;
                case BIND_RECT: settings->binds.keyRect = pressedKey; break;
                case BIND_CIRCLE: settings->binds.keyCircle = pressedKey; break;
                case BIND_SAVE: settings->binds.keySave = pressedKey; break;
                case BIND_LOAD: settings->binds.keyLoad = pressedKey; break;
                case BIND_UNDO: settings->binds.keyUndo = pressedKey; break;
                case BIND_DEL: settings->binds.keyDel = pressedKey; break;
                default: break;
            }
            *listeningForBind = BIND_NONE;
        }
    }
}
void InputHandler(Document *doc, Settings *settings, BindState *listeningForBind){
    if(!settings->showSettings && *listeningForBind == BIND_NONE && !doc->isDrawing && !doc->isTyping){
        if(IsKeyPressed(settings->binds.keyPen) && settings->binds.keyPen != 0) doc->activeBrush = BRUSH_PEN;
        if(IsKeyPressed(settings->binds.keyHigh) && settings->binds.keyHigh != 0) doc->activeBrush = BRUSH_HIGHLIGHTER;
        if(IsKeyPressed(settings->binds.keyLine) && settings->binds.keyLine != 0) doc->activeBrush = BRUSH_LINE;
        if(IsKeyPressed(settings->binds.keyRect) && settings->binds.keyRect != 0) doc->activeBrush = BRUSH_RECTANGLE;
        if(IsKeyPressed(settings->binds.keyCircle) && settings->binds.keyCircle != 0) doc->activeBrush = BRUSH_CIRCLE;

        if(IsKeyPressed(settings->binds.keySave) && settings->binds.keySave != 0){
            const char *path = ShowSaveFileDialog();
            if(path) Async_SaveDocumentBinary(path, doc);
        }
        if(IsKeyPressed(settings->binds.keyLoad) && settings->binds.keyLoad != 0){
            const char *path = ShowOpenFileDialog();
            if(path) LoadDocumentBinary(path, doc);
        }
        if(IsKeyPressed(settings->binds.keyUndo) && settings->binds.keyUndo != 0) UndoCommand(doc);
        if(IsKeyPressed(settings->binds.keyDel) && settings->binds.keyDel != 0) DeleteActivePage(doc);
    }
}
void SettingsPage(Document *doc,Settings *settings, BindState *listeningForBind){
    DrawRectangle(0,0, VIRTUAL_WIDTH, VIRTUAL_HEIGHT, (Color){0,0,0,150});

    int boxW = 800;
    int boxH = 500;
    int boxX = (1400 - boxW)/2;
    int boxY =  (900 - boxH)/2;


    DrawRectangleRounded((Rectangle){boxX, boxY, boxW, boxH}, 0.05f, 10, (Color){40, 40, 40, 255});
    DrawRectangleRoundedLinesEx((Rectangle){boxX, boxY, boxW, boxH}, 0.05f, 10, 2.0f, DARKGRAY);

    if(GUIButton((Rectangle){boxX + 5, boxY + 5, 30,30}, "X", settings->showSettings)) settings->showSettings = !settings->showSettings;
    DrawText("Background", boxX + 50, boxY + 30, 20, WHITE);
    int col1X = boxX + 30;
    if(GUIButton((Rectangle){col1X, boxY+70, 85, 40}, "Blank", doc->pattern == BG_BLANK)) doc->pattern = BG_BLANK;
    if(GUIButton((Rectangle){col1X+95, boxY+70, 85, 40}, "Lined", doc->pattern == BG_LINED)) doc->pattern = BG_LINED;
    if(GUIButton((Rectangle){col1X, boxY+120, 85, 40}, "Grid", doc->pattern == BG_GRID)) doc->pattern = BG_GRID;
    if(GUIButton((Rectangle){col1X+95, boxY+120, 85, 40}, "Dots", doc->pattern == BG_DOTS)) doc->pattern =BG_DOTS;

    DrawText("Spacing", col1X, boxY+175, 20, LIGHTGRAY);
    GUISlider((Rectangle){col1X + 85, boxY+177,95,16}, &doc->patternSpacing, 10.0f, 100.0f);

    DrawText("Color", col1X, boxY+205, 20, LIGHTGRAY);
    Color bgColors[] = {(Color){200,215,230,255}, LIGHTGRAY, (Color){255,150,150,255}, (Color){155,255,150,255}};
    for(int i = 0 ;i <  4; i++){
        Rectangle cb = {col1X + 85 + (i * 25), boxY+205,20, 20};
        if(CheckCollisionPointRec(GetMousePosition(), cb) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) doc->patternColor = bgColors[i];
            DrawRectangleRec(cb, bgColors[i]);
            DrawRectangleLinesEx(cb, 1.0f, (doc->patternColor.r == bgColors[i].r && doc->patternColor.g == bgColors[i].g) ? WHITE : DARKGRAY);
    }
    DrawText("Engine", boxX + 50, boxY + 245, 25, WHITE);
    int engineY = boxY + 285;

    engineY +=50;
    if(GUIButton((Rectangle){col1X, engineY, 180, 40}, doc->pressureEnabled ? "Pressure: ON" : "Pressure: OFF", doc->pressureEnabled)){
        doc->pressureEnabled = !doc->pressureEnabled;
        RebakeAllLayers(doc);
    }
    engineY +=50;
    DrawText("Bake Scale", col1X, engineY + 10, 20, LIGHTGRAY);
    if(GUIButton((Rectangle) {col1X + 110, engineY, 30, 40}, "-", false)){
        if(doc->renderScale > 1.0f){
            doc->renderScale -=1.0f;
            RebakeAllLayers(doc);
        }
    }
    DrawText(TextFormat("%.1f", doc->renderScale), col1X + 145, engineY + 10, 20, WHITE );
    if(GUIButton((Rectangle){col1X + 185, engineY, 30, 40}, "+", false)){
        if(doc->renderScale < 4.0f){
            doc->renderScale +=1.0f;
            RebakeAllLayers(doc);
        }
    }
    DrawText("KEY", boxX + 320, boxY + 30, 20, WHITE);
    int col2X = boxX + 250;
    int currentY = boxY + 80;
    engineY +=50;
    DrawText("Stroke Smoothing", col1X, engineY - 10, 20, LIGHTGRAY);
    GUISlider((Rectangle){col1X, engineY + 20, 200, 20}, &settings->smoothingFactor, 0.05f, 1.0f);
    DrawText(TextFormat("%d%%", (int)(settings->smoothingFactor * 100)), col1X + 200, engineY - 10, 20, WHITE);

    #define DRAW_BIND_ROW(label, keyval, bindID, xPos, yPos) \
        DrawText(label, xPos, yPos + 10, 20, LIGHTGRAY); \
        const char * disp##bindID = (*listeningForBind == bindID) ? "PRESS KEY" : KeyToString(keyval); \
        if (GUIButton((Rectangle){xPos + 120, yPos, 110, 40}, disp##bindID, *listeningForBind == bindID)) *listeningForBind = bindID;


    DRAW_BIND_ROW("Pen Brush", settings->binds.keyPen, BIND_PEN,col2X, currentY);
    currentY+=50;
    DRAW_BIND_ROW("Highlighter", settings->binds.keyHigh, BIND_HIGH, col2X, currentY);
    currentY +=50;
    DRAW_BIND_ROW("Line Brush", settings->binds.keyLine,BIND_LINE, col2X, currentY);
    currentY +=50;
    DRAW_BIND_ROW("Rect Tool", settings->binds.keyRect, BIND_RECT, col2X, currentY);
    currentY +=50;
    DRAW_BIND_ROW("Circle Tool", settings->binds.keyCircle, BIND_CIRCLE, col2X, currentY);

    DrawText("System", boxX + 590, boxY + 30, 20, WHITE);
    int col3X = boxX + 520;
    currentY = boxY + 80;

    DRAW_BIND_ROW("Save File", settings->binds.keySave, BIND_SAVE, col3X, currentY);
    currentY +=50;
    DRAW_BIND_ROW("Load File", settings->binds.keyLoad, BIND_LOAD, col3X, currentY);
    currentY +=50;
    DRAW_BIND_ROW("Undo", settings->binds.keyUndo,BIND_UNDO, col3X, currentY);
    currentY +=50;
    DRAW_BIND_ROW("Delete Page", settings->binds.keyDel, BIND_DEL, col3X, currentY);
    currentY +=50;

    if(GUIButton((Rectangle){col3X, currentY, 180, 40}, doc->enableLayers ? "Layers: ON" : "Layers: OFF", doc->enableLayers))
        doc->enableLayers = !doc->enableLayers;
    #undef DRAW_BIND_ROW


}
void SaveSettings(Settings settings){
    FILE *file = fopen("settings.stz", "wb");
    if(!file) return;

    fwrite(SETTINGS_MAGIC, 1, 4, file);
    BinWriteU32(file, SETTINGS_VERSION);

    BinWriteI32(file, settings.binds.keyPen);
    BinWriteI32(file, settings.binds.keyHigh);
    BinWriteI32(file, settings.binds.keyLine);
    BinWriteI32(file, settings.binds.keyRect);
    BinWriteI32(file, settings.binds.keyCircle);
    BinWriteI32(file, settings.binds.keySave);
    BinWriteI32(file, settings.binds.keyLoad);
    BinWriteI32(file, settings.binds.keyUndo);
    BinWriteI32(file, settings.binds.keyDel);

    BinWriteI32(file, settings.selectedColorIndex);
    BinWriteF32(file, settings.currentBrushThickness);
    BinWriteF32(file, settings.smoothingFactor);

    BinWriteU32(file, PALETTE_SIZE);
    for(uint32_t i = 0; i < PALETTE_SIZE; i++){
        Color c = settings.pallete ? settings.pallete[i] : BLACK;
        BinWriteU8(file, c.r);
        BinWriteU8(file, c.g);
        BinWriteU8(file, c.b);
        BinWriteU8(file, c.a);
    }

    BinWriteU32(file, (uint32_t)BRUSH_NUMBER);
    for(int i = 0; i < BRUSH_NUMBER; i++){
        float thick = settings.currentBrushThicknesses ? settings.currentBrushThicknesses[i] : 5.0f;
        BinWriteF32(file, thick);
    }
    for(int i = 0; i < BRUSH_NUMBER; i++){
        int colIdx = settings.currentBrushColors ? settings.currentBrushColors[i] : 0;
        BinWriteI32(file, colIdx);
    }

    fclose(file);
}
bool LoadSettings(Settings *settings){
    if(!settings) return false;
    FILE *file = fopen("settings.stz", "rb");
    if(!file) return false;

    char magic[4];
    uint32_t version = 0;
    if(fread(magic, 1, 4, file) != 4 || memcmp(magic, SETTINGS_MAGIC, 4)!=0 ||
        !BinReadU32(file, &version) || version != SETTINGS_VERSION){
            fclose(file);
            return false;
    }

    Keybinds binds = settings->binds;
    int32_t selectedColor = settings->selectedColorIndex;
    float brushThick = settings->currentBrushThickness;
    float smoothing = settings->smoothingFactor;

    bool ok = BinReadI32(file, &binds.keyPen) &&
            BinReadI32(file, &binds.keyHigh) &&
            BinReadI32(file, &binds.keyLine) &&
            BinReadI32(file, &binds.keyRect) &&
            BinReadI32(file, &binds.keyCircle) &&
            BinReadI32(file, &binds.keySave) &&
            BinReadI32(file, &binds.keyLoad) &&
            BinReadI32(file, &binds.keyUndo)  &&
            BinReadI32(file, &binds.keyDel) &&
            BinReadI32(file, &selectedColor) &&
            BinReadF32(file, &brushThick) &&
            BinReadF32(file, &smoothing);
    if(!ok) {
        fclose(file);
        return false;
    }
    uint32_t palCount = 0;
    if(!BinReadU32(file, &palCount) || palCount > 64){
        fclose(file);
        return false;
    }
    if(!settings->pallete){
        settings->pallete = (Color *)malloc(PALETTE_SIZE * sizeof(Color));
        if(!settings->pallete){
            fclose(file);
            return false;
        }
    }
    for(uint32_t i = 0; i < palCount; i++){
        uint8_t r, g, b, a;
        if(!BinReadU8(file, &r) || !BinReadU8(file, &g) ||
            !BinReadU8(file, &b) || !BinReadU8(file, &a)){

                fclose(file);
                return false;
        }
        if(i < PALETTE_SIZE){
            settings->pallete[i] = (Color){r,g,b,a};
        }
    }

    uint32_t brushCount = 0;
    if(!BinReadU32(file, &brushCount) || brushCount > 64){
        fclose(file);
        return false;
    }



    if (!settings->currentBrushThicknesses) {
            settings->currentBrushThicknesses = (float *)malloc(BRUSH_NUMBER * sizeof(float));
        }
        if (!settings->currentBrushColors) {
            settings->currentBrushColors = (int *)malloc(BRUSH_NUMBER * sizeof(int));
        }
        if (!settings->currentBrushThicknesses || !settings->currentBrushColors) {
            fclose(file);
            return false;
        }
        for (uint32_t i = 0; i < brushCount; i++) {
            float t = 5.0f;
            if (!BinReadF32(file, &t)) {
                fclose(file);
                return false;
            }
            if (i < (uint32_t)BRUSH_NUMBER) {
                settings->currentBrushThicknesses[i] = ClampFinite(t, 1.0f, 99.0f, 5.0f);
            }
        }
        for (uint32_t i = 0; i < brushCount; i++) {
            int32_t c = 0;
            if (!BinReadI32(file, &c)) {
                fclose(file);
                return false;
            }
            if (i < (uint32_t)BRUSH_NUMBER) {
                if (c < 0 || c >= (int32_t)PALETTE_SIZE) c = 0;
                settings->currentBrushColors[i] = c;
            }
        }

        settings->binds = binds;
        settings->showSettings = false;
        settings->selectedColorIndex = (selectedColor >= 0 && selectedColor < (int32_t)PALETTE_SIZE) ? selectedColor : 0;
        settings->currentBrushThickness = ClampFinite(brushThick, 1.0f, 99.0f, 3.0f);
        settings->smoothingFactor = ClampFinite(smoothing, 0.05f, 1.0f, 0.25f);

        fclose(file);
        return true;

}
