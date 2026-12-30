#ifndef RENDER_STATS_H
#define RENDER_STATS_H

#include <stdbool.h>

typedef struct {
    int drawTriangle;
    int drawRectangle;
    int drawRectRounded;
    int drawLine;
    int drawCircle;
    int drawTexturePro;
    int drawText;
    int strokeCount;
    int strokePointsTotal;
    int strokePointsMax;
} FrameDrawCounts;

#ifdef DEBUG_RENDER_STATS

#include <stdio.h>
#include "raylib.h"

extern FrameDrawCounts g_drawCounts;
extern bool g_traceDraws;

static inline void StatsReset(void) {
    g_drawCounts = (FrameDrawCounts){0};
}

static inline int StatsGetTexCount(void) {
    return g_drawCounts.drawTexturePro;
}

static inline int StatsGetTriCount(void) {
    return g_drawCounts.drawTriangle;
}

static inline void StatsRecordStroke(const char *typeName, int pointCount,
                                     int texCalls, int triCalls) {
    g_drawCounts.strokeCount++;
    g_drawCounts.strokePointsTotal += pointCount;
    if (pointCount > g_drawCounts.strokePointsMax) {
        g_drawCounts.strokePointsMax = pointCount;
    }
    if (g_traceDraws) {
        printf("  [STROKE #%d] type=%s pts=%d tex=%d tri=%d\n",
               g_drawCounts.strokeCount,
               typeName ? typeName : "?",
               pointCount, texCalls, triCalls);
    }
}

#define STATS_LOG(name) \
    do { if (g_traceDraws) printf("%s:%d -> %s\n", __FILE__, __LINE__, (name)); } while (0)

#define DrawTriangle(...)         do { g_drawCounts.drawTriangle++;    STATS_LOG("DrawTriangle");         (DrawTriangle)(__VA_ARGS__); } while (0)
#define DrawRectangle(...)        do { g_drawCounts.drawRectangle++;   STATS_LOG("DrawRectangle");        (DrawRectangle)(__VA_ARGS__); } while (0)
#define DrawRectangleRec(...)     do { g_drawCounts.drawRectangle++;   STATS_LOG("DrawRectangleRec");     (DrawRectangleRec)(__VA_ARGS__); } while (0)
#define DrawRectangleRounded(...) do { g_drawCounts.drawRectRounded++; STATS_LOG("DrawRectangleRounded"); (DrawRectangleRounded)(__VA_ARGS__); } while (0)
#define DrawLine(...)             do { g_drawCounts.drawLine++;        STATS_LOG("DrawLine");             (DrawLine)(__VA_ARGS__); } while (0)
#define DrawCircle(...)           do { g_drawCounts.drawCircle++;      STATS_LOG("DrawCircle");           (DrawCircle)(__VA_ARGS__); } while (0)
#define DrawTexturePro(...)       do { g_drawCounts.drawTexturePro++;  STATS_LOG("DrawTexturePro");       (DrawTexturePro)(__VA_ARGS__); } while (0)
#define DrawText(...)             do { g_drawCounts.drawText++;        STATS_LOG("DrawText");             (DrawText)(__VA_ARGS__); } while (0)

#else
static inline void StatsReset(void) {}
static inline int StatsGetTexCount(void) { return 0; }
static inline int StatsGetTriCount(void) { return 0; }
static inline void StatsRecordStroke(const char *typeName, int pointCount,
                                     int texCalls, int triCalls) {
    (void)typeName;
    (void)pointCount;
    (void)texCalls;
    (void)triCalls;
}
#endif

#endif
