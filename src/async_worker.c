#include "include/async_worker.h"
#include "include/file_saving.h"
#include <stdlib.h>
#include <string.h>


#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
    static volatile LONG activeJobs = 0;
    static void JobInc(void) {InterlockedIncrement(&activeJobs);}
    static void JobDec(void) {InterlockedDecrement(&activeJobs);}
    static int JobCount(void) {return(int)InterlockedCompareExchange(&activeJobs, 0, 0);}
    static void SleepMs(int ms){Sleep(ms);}

#else
    #include <pthread.h>
    #include <unistd.h>
    static int activeJobs = 0;
    static void JobInc(void){__atomic_add_fetch(&activeJobs, 1, __ATOMIC_SEQ_CST);}
    static void JobDec(void){__atomic_add_fetch(&activeJobs, 1, __ATOMIC_SEQ_CST);}
    static int JobCount(void){return __atomic_load_n(&activeJobs, __ATOMIC_SEQ_CST);}
    static void SleepMs(int ms){usleep(ms * 1000);}
#endif

bool Async_IsBusy(){
    return JobCount() > 0;
}

void Async_WaitAll(void){
    while (JobCount() > 0){
        SleepMs(5);
    }
}

// cloning without tiles nor textures
static Document *CloneDocument(const Document *src){
    Document *dst = (Document*)calloc(1, sizeof(Document));
    if(!dst) return NULL;

    dst->pageWidth = src->pageWidth;
    dst->pageHeight = src->pageHeight;
    dst->ppi = src->ppi;
    dst->pageCount = src->pageCount;
    dst->pattern = src->pattern;
    dst->enableLayers = src->enableLayers;
    dst->pressureEnabled = src->pressureEnabled;
    dst->renderScale = src->renderScale;
    dst->patternColor = src->patternColor;
    dst->patternSpacing = src->patternSpacing;
    dst->notebookIndex = src->notebookIndex;
    strncpy(dst->documentTitle, src->documentTitle, sizeof(dst->documentTitle) - 1);

    if(src->pageCount > 0){
        dst->pages = (Page*)calloc(src->pageCount, sizeof(Page));
        for(int p = 0; p < src->pageCount; p++){
            const Page *sp= &src->pages[p];
            Page *dp = &dst->pages[p];
            dp->layerCount = sp->layerCount;
            dp->activeLayer = sp->activeLayer;
            //dp->layerCapacity = sp->layerCapacity;
            if(sp->layerCount > 0){
                dp->layers = (Layer*)calloc(sp->layerCount,sizeof(Layer));
                for(int l = 0; l < sp->layerCount; l++){
                    const Layer *sl = &sp->layers[l];
                    Layer *dl = &dp->layers[l];
                    dl->isVisible = sl->isVisible;
                    dl->strokeCount = sl->strokeCount;

                    //dl->capacity = sl->capacity;
                    //dl->gridCols = sl->gridCols;
                    //dl->gridRows = sl->gridRows;


                    if(sl->strokeCount > 0){
                        dl->strokes = (Stroke*)calloc(sl->strokeCount, sizeof(Stroke));
                        for(int s = 0; s < sl->strokeCount; s++){
                            dl->strokes[s] = sl->strokes[s];
                            dl->strokes[s].points = NULL;
                            if(sl->strokes[s].pointCount > 0 && sl->strokes[s].points){
                                size_t bytes = sl->strokes[s].pointCount * sizeof(StrokePoint);
                                dl->strokes[s].points = (StrokePoint*)malloc(bytes);
                                memcpy(dl->strokes[s].points, sl->strokes[s].points, bytes);
                            }
                        }
                    }
                }
            }
        }
    }
    return dst;
}

static void FreeDocumentSnapshot(Document *doc){
    if(!doc) return;
    for(int p = 0; p < doc->pageCount; p++){
        for(int l = 0; l < doc->pages[p].layerCount; l++){
            Layer *layer = &doc->pages[p].layers[l];
            for(int s = 0; s < layer->strokeCount; s++){
                free(layer->strokes[s].points);
            }
            free(layer->strokes);
        }
        free(doc->pages[p].layers);
    }
    free(doc->pages);
    free(doc);
}

#ifdef _WIN32
    typedef DWORD(WINAPI *WorkerFn)(LPVOID);
    static bool SpawnWorker(WorkerFn fn, void *arg){
        HANDLE h = CreateThread(NULL, 0, fn, arg,0, NULL);
        if (!h) return false;
        CloseHandle(h);
        return true;
    }
    #define WORKER_RET DWORD WINAPI
    #define WORKER_RETURN return 0

#else
    typedef void *(*WorkerFn)(void *);
    static bool SpawnWorker(WorkerFn fn, void *arg){
        pthread_t t;
        if(pthread_create(&t, NULL, fn, arg)!= 0 ) return false;
        pthread_detach(t);
        return true;
    }
    #define WORKER_RET void *
    #define WORKER_RETURN return NULL
#endif

// saving .ntz/.ntzbook
typedef struct {
    Document *snapshot;
    char path[1024];
    bool isNotebook;
    int *outNotebookIndex;
} SaveJob;

static WORKER_RET SaveWorkerThread(void *arg){
    SaveJob *job = (SaveJob *)arg;
    if(job->isNotebook) {
        SaveToNotebook(job->path, job->snapshot);
        if(job->outNotebookIndex){
            *job->outNotebookIndex = job->snapshot->notebookIndex;
        }
    } else {
        SaveDocumentBinary(job->path, job->snapshot);
    }
    FreeDocumentSnapshot(job->snapshot);
    free(job);
    JobDec();
    WORKER_RETURN;
}

bool Async_SaveDocumentBinary(const char *filename, const Document *doc){
    if(!filename || !doc || Async_IsBusy()) return false;

    SaveJob *job = (SaveJob *)calloc(1, sizeof(SaveJob));
    job->snapshot = CloneDocument(doc);
    job->isNotebook = false;
    strncpy(job->path, filename, sizeof(job->path) - 1);

    JobInc();
    if(!SpawnWorker(SaveWorkerThread, job)){
        JobDec();
        FreeDocumentSnapshot(job->snapshot);
        free(job);
        return false;
    }
    return true;
}

bool Async_SaveToNotebook(const char *notebookPath, Document *doc){
    if(!notebookPath || !doc || Async_IsBusy()) return false;
    SaveJob *job = (SaveJob*)calloc(1, sizeof(SaveJob));
    job->snapshot = CloneDocument(doc);
    job->isNotebook = true;
    job->outNotebookIndex = &doc->notebookIndex;
    strncpy(job->path, notebookPath, sizeof(job->path) - 1);

    JobInc();
    if(!SpawnWorker(SaveWorkerThread, job)){
        JobDec();
        FreeDocumentSnapshot(job->snapshot);
        free(job);
        return false;
    }
    return true;
}

// exporting png
typedef struct {
    Image img;
    char path[1024];
} ExportPNGJob;

static WORKER_RET ExportPNGWorkerThread(void *arg){
    ExportPNGJob *job = (ExportPNGJob *)arg;
    ImageFlipVertical(&job->img);
    ExportImage(job->img, job->path);
    UnloadImage(job->img);
    free(job);
    JobDec();
    WORKER_RETURN;
}

bool Async_ExportPNG(Image img, const char *filepath){
    if(!filepath || !img.data) return false;

    ExportPNGJob *job = (ExportPNGJob *)calloc(1, sizeof(ExportPNGJob));
    job->img = img;
    strncpy(job->path, filepath, sizeof(job->path) - 1);

    JobInc();
    if(!SpawnWorker(ExportPNGWorkerThread, job)){
        JobDec();
        UnloadImage(img);
        free(job);
        return false;
    }
    return true;
}
