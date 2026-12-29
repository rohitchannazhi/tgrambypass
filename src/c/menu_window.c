#include "menu_window.h"

#define MAX_PROMPTS 4

static Window *s_window;
static MenuLayer *s_menu;
static MenuWindowCallbacks s_callbacks;
static char s_text[256];
static const char *s_prompts[MAX_PROMPTS];
static int s_num_prompts;

static void prv_split_prompts(void) {
  s_num_prompts = 0;
  char *start = s_text;
  while (*start && s_num_prompts < MAX_PROMPTS) {
    s_prompts[s_num_prompts++] = start;
    char *end = strchr(start, '\n');
    if (!end) {
      break;
    }
    *end = '\0';
    start = end + 1;
  }
}

static uint16_t prv_get_num_rows(MenuLayer *menu, uint16_t section, void *context) {
  return 1 + s_num_prompts;
}

static const char *prv_row_text(uint16_t row) {
  return row == 0 ? "New chat" : s_prompts[row - 1];
}

static GRect prv_text_frame(GRect bounds) {
  return grect_inset(bounds, GEdgeInsets(2, PBL_IF_ROUND_ELSE(24, 8), 6));
}

static GFont prv_font(void) {
  return fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
}

static GTextAlignment prv_alignment(void) {
  return PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft);
}

static int16_t prv_get_cell_height(MenuLayer *menu, MenuIndex *index, void *context) {
  GRect bounds = layer_get_bounds(menu_layer_get_layer(menu));
  GRect frame = prv_text_frame(GRect(0, 0, bounds.size.w, 200));
  GSize size = graphics_text_layout_get_content_size(prv_row_text(index->row), prv_font(), frame,
                                                     GTextOverflowModeWordWrap, prv_alignment());
  return size.h + 14;
}

static void prv_draw_row(GContext *ctx, const Layer *cell, MenuIndex *index, void *context) {
  graphics_draw_text(ctx, prv_row_text(index->row), prv_font(), prv_text_frame(layer_get_bounds(cell)),
                     GTextOverflowModeWordWrap, prv_alignment(), NULL);
}

static void prv_select(MenuLayer *menu, MenuIndex *index, void *context) {
  const uint16_t row = index->row;
  // Popping frees the menu but not the prompt text, which is static.
  window_stack_pop(true);
  if (row == 0) {
    s_callbacks.new_chat();
  } else {
    s_callbacks.ask(s_prompts[row - 1]);
  }
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_menu, NULL, (MenuLayerCallbacks) {
    .get_num_rows = prv_get_num_rows,
    .get_cell_height = prv_get_cell_height,
    .draw_row = prv_draw_row,
    .select_click = prv_select,
  });
  menu_layer_set_highlight_colors(s_menu, PBL_IF_COLOR_ELSE(GColorWindsorTan, GColorBlack), GColorWhite);
  menu_layer_set_click_config_onto_window(s_menu, window);
  layer_add_child(root, menu_layer_get_layer(s_menu));
}

static void prv_window_unload(Window *window) {
  menu_layer_destroy(s_menu);
  window_destroy(window);
  s_window = NULL;
}

void menu_window_push(const char *prompts, MenuWindowCallbacks callbacks) {
  if (s_window) {
    return;
  }
  s_callbacks = callbacks;
  strncpy(s_text, prompts, sizeof(s_text) - 1);
  prv_split_prompts();
  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);
}
