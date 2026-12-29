#ifndef CONFIG_H
#define CONFIG_H

#define VIRTUAL_WIDTH 1400
#define VIRTUAL_HEIGHT 900
#define WINDOW_MIN_W 800
#define WINDOW_MIN_H 600


#define PAGE_GAP 60
#define PAGE_HEADER_H 40


#define DOCK_WIDTH 1100
#define DOCK_HEIGHT 140
#define DOCK_Y 20

#define LAYER_PANEL_WIDTH 300
#define LAYER_PANEL_MARGIN 20
#define LAYER_PANEL_HEADER_H 60
#define LAYER_ROW_HEIGHT 125
#define LAYER_DELETE_ROW_H 50

#define PAGE_ACTION_BTN_W 110
#define PAGE_ACTION_BTN_H 35
#define PAGE_ACTION_BTN_GAP 20
#define PAGE_ADD_BTN_H 50

#define NOTEBOOK_FILE "Library.ntzbook"

#define TILE_SIZE 512
#define TILE_SUPERSAMPLE 1
#define TILE_POOL_MAX_FREE 48
#define TILE_MAX_ALLOCATED 192
#define TILE_BAKE_BUDGET_SEC 0.003 // 3ms on CPI for baking per frame
#define TILE_MAX_BAKES_FRAME 16 // upper limit even if tiles are empty
#endif
