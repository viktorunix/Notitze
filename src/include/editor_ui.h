#ifndef EDITOR_UI_H
#define EDITOR_UI_H

#include <stdbool.h>
#include "raylib.h"
#include "document.h"
#include "settings.h"

Rectangle UI_GetHeaderDockBounds(void);
Rectangle UI_GetLayerPanelBounds(const Document *doc);
bool UI_IsPointOverEditorUI(const Document *doc, const Settings *settings, Vector2 virtualMousePos);

bool GUIHeaderDock(Document *doc, Settings *settings, Vector2 mousePos);
void GUILayerPanel(Document *doc, Stroke *currentStroke);
void RenderUI(Document *doc, Settings *settings, Vector2 mousePos,
    BindState *listeningForBind, AppState *appState);

#endif
