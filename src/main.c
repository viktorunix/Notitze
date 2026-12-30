#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "include/async_worker.h"
#include "include/file_saving.h"
#include "include/raylib.h"
#include "include/document.h"
#include "include/memory.h"
#include "include/gui.h"
#include "include/settings.h"
#include "include/editor_ui.h"
#include "include/brush_system.h"
#include "include/command_system.h"
#include "include/renderer.h"
#include "include/viewport.h"
#include "include/input_manager.h"
#include "include/tablet_support.h"
#include "include/doc_management.h"
#include "include/menu.h"
#include "include/config.h"
#include "include/memory_arena.h"

#include "include/render_stats.h"

#ifdef DEBUG_RENDER_STATS
FrameDrawCounts g_drawCounts = {0};
bool g_traceDraws = false;
#endif

static void GetUITransform(float *outScale, float *outOffsetX, float *outOffsetY) {
    float scale = fminf((float)GetScreenWidth() / (float)VIRTUAL_WIDTH,
                        (float)GetScreenHeight() / (float)VIRTUAL_HEIGHT);
    *outScale = scale;
    *outOffsetX = (GetScreenWidth() - (VIRTUAL_WIDTH * scale)) / 2.0f;
    *outOffsetY = (GetScreenHeight() - (VIRTUAL_HEIGHT * scale)) / 2.0f;
}
static bool UpdateEditorState(Document *doc, Settings *settings, Viewport *vp,
                              int *draggedPage, float *dragOffsetY,
                              BindState *listeningForBind) {
    float uiScale, uiOffsetX, uiOffsetY;
    GetUITransform(&uiScale, &uiOffsetX, &uiOffsetY);

    SetMouseOffset(-(int)uiOffsetX, -(int)uiOffsetY);
    SetMouseScale(1.0f / uiScale, 1.0f / uiScale);
    Vector2 virtualMousePos = GetMousePosition();

    bool guiClicked = UI_IsPointOverEditorUI(doc, settings, virtualMousePos);

    SettingsBinds(listeningForBind, settings);
    InputHandler(doc, settings, listeningForBind);

    if (doc->isTyping && doc->activeBrush != BRUSH_TEXT) {
        doc->isTyping = false;
        doc->isDrawing = false;
    }

    SetActiveBrush(doc->activeBrush);
    settings->currentBrushThicknessIndex = doc->activeBrush;
    settings->currentBrushColorsIndex = doc->activeBrush;
    doc->tool.brushThickness = settings->currentBrushThicknesses[settings->currentBrushThicknessIndex];
    doc->tool.brushColor = settings->pallete[settings->currentBrushColors[settings->currentBrushColorsIndex]];

    SetMouseOffset(0, 0);
    SetMouseScale(1.0f, 1.0f);
    Vector2 rawMousePos = GetMousePosition();

    UpdateViewportMath(vp, doc, rawMousePos, guiClicked);
    InputState state = {0};
    PollInputState(&state, settings, vp->camera, guiClicked);
    ProcessInputs(doc, vp, &state, draggedPage, dragOffsetY);
    return guiClicked;
}
int main(void) {
    InitArena(&activeStrokeArena, 2 * 1024 * 1024);
    InitCommandSystem();
    InitBrushSystem();
    RegisterBrushes();

    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(VIRTUAL_WIDTH, VIRTUAL_HEIGHT, "Notitze");
    InitTabletSupport();
    SetExitKey(KEY_NULL);
    SetWindowMinSize(WINDOW_MIN_W, WINDOW_MIN_H);

    Document *doc = CreateEmptyDocument();
    int draggedPage = -1;
    float dragOffsetY = 0.0f;
    Viewport vp = {0};
    InitViewport(&vp, doc->pageWidth);

    Settings settings = {0};
    settings.showSettings = false;
    settings.currentBrushThickness = 3.0f;
    settings.selectedColorIndex = 0;
    settings.smoothingFactor = 0.25f;
    settings.pallete = (Color *)malloc(5 * sizeof(Color));
    Color defaultPalette[5] = {BLACK, RED, DARKBLUE, DARKGREEN, PURPLE};
    memcpy(settings.pallete, defaultPalette, sizeof(defaultPalette));

    settings.currentBrushThicknesses = (float *)malloc(BRUSH_NUMBER * sizeof(float));
    settings.currentBrushColors = (int *)malloc(BRUSH_NUMBER * sizeof(int));
    for (int i = 0; i < BRUSH_NUMBER; i++) {
        settings.currentBrushThicknesses[i] = 5.0f;
        settings.currentBrushColors[i] = 0;
    }
    settings.currentBrushThicknessIndex = 0;
    settings.currentBrushColorsIndex = 0;
    settings.binds = (Keybinds){KEY_ONE, KEY_TWO, KEY_THREE, KEY_FOUR, KEY_FIVE, KEY_S, KEY_L, KEY_U, KEY_DELETE};
    BindState listeningForBind = BIND_NONE;

    LoadSettings(&settings);

    int frameSinceLastActivity = 0;
    const int idleFPS = 15;
    const int activeFPS = 120;
    bool isStartup = true;

    InitRenderer(doc);

    AppState appState = STATE_MENU;
    InitMainMenu();
    bool waitingForMenuRefresh = false;

    while (!WindowShouldClose()) {
        bool hardwareActivity = (
            GetMouseDelta().x != 0.0f || GetMouseDelta().y != 0.0f ||
            GetMouseWheelMove() != 0.0f ||
            IsMouseButtonPressed(MOUSE_BUTTON_LEFT) ||
            IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) ||
            IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) ||
            doc->isDrawing || doc->isTyping || draggedPage != -1 || settings.showSettings
        );
        bool cursorBlinking = (doc->activeBrush == BRUSH_TEXT && doc->isTyping);

        if (hardwareActivity || cursorBlinking || isStartup || Async_IsBusy() || waitingForMenuRefresh) {
            isStartup = false;
            frameSinceLastActivity = 0;
            SetTargetFPS(activeFPS);
        } else {
            frameSinceLastActivity++;
            if (frameSinceLastActivity > activeFPS) {
                SetTargetFPS(idleFPS);
            }
        }

        float uiScale, uiOffsetX, uiOffsetY;
        GetUITransform(&uiScale, &uiOffsetX, &uiOffsetY);

        Camera2D uiCamera = {0};
        uiCamera.offset = (Vector2){uiOffsetX, uiOffsetY};
        uiCamera.zoom = uiScale;
        #ifdef DEBUG_RENDER_STATS
        g_traceDraws = IsKeyPressed(KEY_F10);
        StatsReset();
        if(g_traceDraws)printf("----DRAW TRACE FRAM----\n");
        #endif
        bool guiClicked = false;
        if (appState == STATE_EDITOR) {
            guiClicked = UpdateEditorState(doc, &settings, &vp, &draggedPage, &dragOffsetY, &listeningForBind);
            ManageTileMemory(doc, vp.camera);
        }

        BeginDrawing();
        ClearBackground((Color){25, 25, 30, 255});

        if (appState == STATE_MENU) {
            SetMouseOffset(-(int)uiOffsetX, -(int)uiOffsetY);
            SetMouseScale(1.0f / uiScale, 1.0f / uiScale);

            BeginMode2D(uiCamera);
            if (waitingForMenuRefresh) {
                if (!Async_IsBusy()) {
                    InitMainMenu();
                    waitingForMenuRefresh = false;
                } else {
                    DrawText("Saving...", 20, VIRTUAL_HEIGHT - 30, 22, LIGHTGRAY);
                }
            }
            if (!waitingForMenuRefresh) {
                if (UpdateDrawMainMenu(doc)) {
                    appState = STATE_EDITOR;
                    InitViewport(&vp, doc->pageWidth);
                }
            }
            EndMode2D();

            SetMouseOffset(0, 0);
            SetMouseScale(1.0f, 1.0f);
        } else {
            RenderWorkspace(doc, &settings, vp.camera, draggedPage, dragOffsetY,
                            vp.mouseWorldPos, guiClicked, vp.isMouseInsideCanvas);

            SetMouseOffset(-(int)uiOffsetX, -(int)uiOffsetY);
            SetMouseScale(1.0f / uiScale, 1.0f / uiScale);

            BeginMode2D(uiCamera);
            RenderUI(doc, &settings, GetMousePosition(), &listeningForBind, &appState);
            if (Async_IsBusy()) {
                DrawText("Saving...", 20, VIRTUAL_HEIGHT - 30, 18, LIGHTGRAY);
            }
            EndMode2D();

            SetMouseOffset(0, 0);
            SetMouseScale(1.0f, 1.0f);

            if (appState == STATE_MENU) {
                if (Async_IsBusy()) {
                    waitingForMenuRefresh = true;
                } else {
                    InitMainMenu();
                }
            }
        }
        #ifdef DEBUG_RENDER_STATS
        FrameDrawCounts snap = g_drawCounts;
                if (g_traceDraws) {
                    printf("TOTAL: Tri=%d Rect=%d RRect=%d Line=%d Circ=%d Tex=%d Text=%d | Strokes=%d Pts=%d (max=%d)\n",
                           snap.drawTriangle, snap.drawRectangle, snap.drawRectRounded,
                           snap.drawLine, snap.drawCircle, snap.drawTexturePro, snap.drawText,
                           snap.strokeCount, snap.strokePointsTotal, snap.strokePointsMax);
                    g_traceDraws = false;
                }
                int oy = GetScreenHeight() - 76;
                (DrawRectangle)(8, oy, 580, 68, (Color){0, 0, 0, 180});
                (DrawText)(TextFormat("Tri:%d  Rect:%d  RRect:%d  Line:%d  Circ:%d",
                                      snap.drawTriangle, snap.drawRectangle, snap.drawRectRounded,
                                      snap.drawLine, snap.drawCircle),
                           16, oy + 6, 16, LIME);
                (DrawText)(TextFormat("Tex:%d  Text:%d  |  Strokes:%d  Pts:%d (max:%d)",
                                      snap.drawTexturePro, snap.drawText,
                                      snap.strokeCount, snap.strokePointsTotal, snap.strokePointsMax),
                           16, oy + 26, 16, SKYBLUE);
                (DrawText)(TextFormat("FPS:%d (%.2f ms)  [F10 trace]",
                                      GetFPS(), GetFrameTime() * 1000.0f),
                           16, oy + 46, 16, YELLOW);
        #endif
        EndDrawing();

        if (doc->pendingAction.type != ACT_NONE) {
            switch (doc->pendingAction.type) {
                case ACT_INSERT_PAGE:
                    InsertPageAtIndex(doc, doc->pendingAction.targetIndex);
                    break;
                case ACT_DELETE_PAGE:
                    DeletePageAtIndex(doc, doc->pendingAction.targetIndex);
                    break;
                case ACT_EXPORT_PNG: {
                    const char *filepath = ShowExportPNGDialog();
                    if (filepath != NULL) {
                        ExportPageToPNG(doc, doc->pendingAction.targetIndex, filepath);
                    }
                    break;
                }
                default:
                    break;
            }
            doc->pendingAction = (PendingAction){0};
        }
    }

    Async_WaitAll();
    SaveSettings(settings);
    ClearCommandHistory();
    UnloadTexture(doc->brushTex);
    UnloadTexture(doc->pencilTex);
    FreeDocument(doc);
    free(doc);
    ShutdownTilePool();
    ShutdownBackgroundCache();
    free(settings.pallete);
    free(settings.currentBrushThicknesses);
    free(settings.currentBrushColors);
    FreeArena(&activeStrokeArena);
    CloseWindow();
    return 0;
}
