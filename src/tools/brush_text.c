#include "../include/brush_system.h"
#include "../include/memory.h"
#include "../include/doc_management.h"
#include "../include/config.h"
#include <string.h>


static char textBuffer[128] = "";
static Vector2 textLocation = {0};

static void Text_OnPress(Document *doc, Vector2 pos, float pressure){
    if(doc->isTyping){
        // if clicked elswere commit the current text
        if(strlen(textBuffer) > 0){
            Stroke *s = &doc->tool.currentStroke;
            *s = (Stroke){0};
            s->type = BRUSH_TEXT;
            s->color = doc->tool.brushColor;
            s->thickness = doc->tool.brushThickness;
            strncpy(s->text, textBuffer, sizeof(s->text) - 1);
            s->text[sizeof(s->text) - 1] = '\0';

            //single point for storing the position of the text
            AddPointToStroke(s, textLocation, 1.0f);
            FinishStroke(s, doc);
        }
        doc->isTyping = false;
        doc->isDrawing = false;
        textBuffer[0] = '\0';
        return;
    }
    //start typing at new location
    doc->isTyping = true;
    doc->isDrawing = true;
    textLocation = pos;
    textBuffer[0] = '\0';
}

static void Text_RenderPreview(Document *doc, Vector2 pos, float thickness){
    //textLocation = pos;
    int fontSize = (int)(thickness * 8.0f);
    if(fontSize < 10) fontSize = 10;

    float pageYOffset = doc->activePage * (doc->pageHeight + PAGE_GAP);
    if(doc->isTyping){
        // capture key input
        int key = GetCharPressed();
        while(key > 0){
            if((key >= 32) && (key <=125) && (strlen(textBuffer) < 127)){
                int len = strlen(textBuffer);
                textBuffer[len] = (char)key;
                textBuffer[len+1] = '\0';
            }
            key = GetCharPressed();
        }
        if(IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)){
            int len = strlen(textBuffer);
            if(len > 0) textBuffer[len - 1] = '\0';
        }
        if(IsKeyPressed(KEY_ESCAPE)) {
            doc->isTyping = false;
            doc->isDrawing = false;
            textBuffer[0] = '\0';
        }
        else if(IsKeyPressed(KEY_ENTER)){
            if(strlen(textBuffer) > 0){
                Stroke *s = &doc->tool.currentStroke;
                *s = (Stroke){0};
                s->type = BRUSH_TEXT;
                s->color = doc->tool.brushColor;
                s->thickness = doc->tool.brushThickness;
                strcpy(s->text, textBuffer);

                AddPointToStroke(s, textLocation, 1.0f);
                FinishStroke(s, doc);
            }
            doc->isTyping = false;
            doc->isDrawing = false;
            textBuffer[0] = '\0';
        }

        DrawText(textBuffer, textLocation.x, textLocation.y + pageYOffset, fontSize, doc->tool.brushColor);

        //blinking cursor
        if(((int)(GetTime() * 2) %2 == 0)){
            int w = MeasureText(textBuffer, fontSize);
            DrawText("_", textLocation.x + w + 2, textLocation.y + pageYOffset, fontSize, LIGHTGRAY);
        }
    } else{
        //draw previw cursor to know how big is the font
        DrawText("A", pos.x, pos.y  - fontSize, fontSize, LIGHTGRAY);
    }
}

Brush CreateTextBrush(void){
    Brush textBrush = {0};
    textBrush.id = BRUSH_TEXT;
    textBrush.name = "Text";
    textBrush.OnPress = Text_OnPress;
    textBrush.RenderPreview = Text_RenderPreview;
    return textBrush;
}
