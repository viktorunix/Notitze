#ifndef BRUSH_ENGINE
#define BRUSH_ENGINE
#include "raylib.h"
#include "document.h"
#include "raymath.h"


StrokeAABB CalculateStrokeAABB(Stroke *stroke);
Color Premultiply(Color c);

void RenderStroke(const Document *doc,const Stroke *stroke, float pageYOffset);
#endif
