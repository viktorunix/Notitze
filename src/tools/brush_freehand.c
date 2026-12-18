#include "../include/brush_system.h"
#include "../include/memory.h"
#include "../include/doc_management.h"


static void FreeHand_OnPress(Document *doc, Vector2 pos, float pressure){
    Layer *activeLayer = &doc->pages[doc->activePage]. layers[doc->pages[doc->activePage].activeLayer];
    if(activeLayer->isVisible){
        doc->isDrawing = true;
        Stroke *s = &doc->tool.currentStroke;
        *s = (Stroke){0};

        int brushId = GetActiveBrush()->id;

        s->type = brushId;
        s->color = doc->tool.brushColor;
        s->thickness = doc->tool.brushThickness;
        s->color.a = brushId == BRUSH_HIGHLIGHTER ? 150 : 255;
        AddPointToStroke(s, pos, pressure);
    }

}

static void FreeHand_OnDrag(Document *doc, Vector2 pos, float pressure){
    #ifdef _WIN32
    if(doc->tool.currentStroke.pointCount > 0){
        Vector2 lastPoint = doc->tool.currentStroke.points[doc->tool.currentStroke.pointCount - 1].pos;
        float dist = Vector2Distance(pos, lastPoint);

        if((dist * dist) > 4.0f){
            Vector2 smoothPoint = {
                lastPoint.x + (pos.x - lastPoint.x) * 0.75f,
                lastPoint.y + (pos.y - lastPoint.y) * 0.75f
            };
            AddPointToStroke(&doc->tool.currentStroke, smoothPoint, pressure);
        }
    }
    #elif defined(__linux__)

    const float MIN_DISTANCE = 2.0f;

    if(currentStroke.pointCount > 0){
        Vector2 lastPoint = currentStroke.points[currentStroke.pointCount - 1].pos;
        float dist = Vector2Distance(pos,lastPoint);
        if(dist < MIN_DISTANCE) return;
        float stepSize = 2.0f;
        if(dist >= stepSize){
            int steps = (int)(dist/stepSize);

            float lastPressure = currentStroke.points[currentStroke.pointCount - 1].pressure;
            for(int i = 1; i <= steps; i++){
                float t = (float)i / (float)steps;

                Vector2 lerpPos = {
                    lastPoint.x + (pos.x - lastPoint.x) * t,
                    lastPoint.y + (pos.y - lastPoint.y) * t
                };

                float lerpPressure = lastPressure + (pressure - lastPressure) * t;
                AddPointToStroke(&currentStroke, lerpPos, lerpPressure);
            }
        }
    }

    #endif
}

static void FreeHand_OnRelease(Document *doc, Vector2 pos){
    doc->isDrawing = false;
    FinishStroke(&doc->tool.currentStroke, doc);
}

Brush CreatePenBrush(void){
    Brush pen = {0};
    pen.id = BRUSH_PEN;
    pen.name = "Pen";
    pen.OnPress = FreeHand_OnPress;
    pen.OnDrag = FreeHand_OnDrag;
    pen.OnRelease = FreeHand_OnRelease;
    return pen;
}

Brush CreatePencilBrush(void){
    Brush pencil = {0};
    pencil.id = BRUSH_PENCIL;
    pencil.name = "Pencil";
    pencil.OnPress = FreeHand_OnPress;
    pencil.OnDrag = FreeHand_OnDrag;
    pencil.OnRelease = FreeHand_OnRelease;
    return pencil;
}

Brush CreateHighlighterBrush(void){
    Brush highlighter = {0};
    highlighter.id = BRUSH_HIGHLIGHTER;
    highlighter.name = "Highlighter";
    highlighter.OnPress = FreeHand_OnPress;
    highlighter.OnDrag = FreeHand_OnDrag;
    highlighter.OnRelease = FreeHand_OnRelease;
    return highlighter;
}
