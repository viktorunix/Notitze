#ifndef COMMAND_SYSTEM_H
#define COMMAND_SYSTEM_H

#include "document.h"
#include "renderer.h"

typedef enum{
    CMD_DRAW_STROKE = 0,
    CMD_ERASE_STROKE
} CommandType;

typedef struct{
    CommandType type;
    int pageIndex;
    int layerIndex;

    Stroke strokeData;
    int strokeIndex;
} Command;

void InitCommandSystem(void);
void ClearCommandHistory(void);
void PushDrawCommand(int page, int layer,const Stroke *stroke, int index);
void PushEraseCommand(int page, int layer,const Stroke *stroke, int index);
void UndoCommand(Document *doc);
void RedoCommand(Document *doc);
#endif
