#include "../include/brush_system.h"
#include "../include/memory.h"
#include "../include/doc_management.h"

static void Shape_OnPress(Document *doc, Vector2 pos, float pressure){
    Layer *activeLayer = &doc->pages[doc->activePage].layers[doc->pages[doc->activePage].activeLayer];

    if(activeLayer->isVisible){
        doc->isDrawing = true;
        Stroke *s = &doc->tool.currentStroke;
        *s = (Stroke){0};
        s->type = GetActiveBrush()->id;
        s->color = doc->tool.brushColor;
        s->color.a = 255;
        s->thickness = doc->tool.brushThickness;

        AddPointToStroke(s, pos, 1.0f);
    }
}

static void Shape_OnDrag(Document *doc, Vector2 pos, float pressure){
    Stroke *s = &doc->tool.currentStroke;
    if(s->pointCount == 1)
        AddPointToStroke(s, pos, 1.0f);
    else if(s->pointCount == 2)
        s->points[1].pos = pos;
}

static void Shape_OnRelease(Document *doc, Vector2 pos){
    doc->isDrawing = false;
    FinishStroke(&doc->tool.currentStroke, doc);
}

Brush CreateLineBrush(void){
    Brush line = {0};
    line.id = BRUSH_LINE;
    line.name = "Line";
    line.OnPress = Shape_OnPress;
    line.OnDrag = Shape_OnDrag;
    line.OnRelease = Shape_OnRelease;
    return line;
}

Brush CreateRectangleBrush(void){
    Brush rectangle = {0};
    rectangle.id = BRUSH_RECTANGLE;
    rectangle.name = "Rectangle";
    rectangle.OnPress = Shape_OnPress;
    rectangle.OnDrag = Shape_OnDrag;
    rectangle.OnRelease = Shape_OnRelease;
    return rectangle;
}

Brush CreateCircleBrush(void) {
    Brush circle = {0};
    circle.id = BRUSH_CIRCLE;
    circle.name = "Circle";
    circle.OnPress = Shape_OnPress;
    circle.OnDrag = Shape_OnDrag;
    circle.OnRelease = Shape_OnRelease;
    return circle;
}
