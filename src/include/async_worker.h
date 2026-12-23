#ifndef ASYNC_WORKER_H
#define ASYNC_WORKER_H

#include "document.h"
#include <stdbool.h>

//returns true if a thread runs a save or export action
bool Async_IsBusy(void);

//blocking until every action is finished
void Async_WaitAll(void);

//background saving
bool Async_SaveDocumentBinary(const char *filename, const Document *doc);
bool Async_SaveToNotebook(const char *notebookPath, Document *doc);

//background png exporting
bool Async_ExportPNG(Image img, const char *filepath);

#endif
