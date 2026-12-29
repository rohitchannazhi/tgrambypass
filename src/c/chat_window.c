#include "chat_window.h"
#include "menu_window.h"

#define QUESTION_SIZE 512
#define ANSWER_SIZE 4096
#define PROMPTS_SIZE 256
#define INBOX_SIZE 1024
#define OUTBOX_SIZE 640

#define PHONE_READY_TIMEOUT_MS 15000
#define SEND_RETRY_MS 500
#define MAX_SEND_ATTEMPTS 4
// Longer than the phone's own 120 s limit, so the phone's more specific error normally wins.
#define ANSWER_TIMEOUT_MS 130000
#define SPINNER_MS 120

#define PERSIST_PROMPTS 1
#define PERSIST_CONFIRM_VOICE 2

typedef enum {
  StateHome,
  StateThinking,  // question asked, no answer text yet
  StateAnswering, // answer text arriving
  StateDone,
  StateError,
} State;

static Window *s_window;
static StatusBarLayer *s_status_bar;
static Layer *s_home_layer;
static Layer *s_spinner_layer;
static ScrollLayer *s_scroll;
static TextLayer *s_question_layer;
static TextLayer *s_answer_layer;
static DictationSession *s_dictation;

static State s_state = StateHome;
static char s_question[QUESTION_SIZE];
static char s_answer[ANSWER_SIZE];
static char s_prompts[PROMPTS_SIZE];
static bool s_confirm_voice = true;

// Identifies the current question. Messages about any other one are stale and ignored.
static int32_t s_request_id = 0;
static bool s_phone_ready;
static bool s_send_pending;
static bool s_new_chat_pending;
static int s_send_attempts;
static AppTimer *s_timeout_timer;
static AppTimer *s_send_timer;
static AppTimer *s_spinner_timer;
static int s_spinner_step;
static int16_t s_pan_start;

static void prv_send_pending(void *context);

// --- Drawing -----------------------------------------------------------------------------------

static void prv_draw_burst(GContext *ctx, GPoint center, int radius, int step) {
  graphics_context_set_stroke_color(ctx, PBL_IF_COLOR_ELSE(GColorOrange, GColorBlack));
  graphics_context_set_stroke_width(ctx, radius > 20 ? 7 : 5);
  for (int i = 0; i < 8; i++) {
    const int32_t angle = TRIG_MAX_ANGLE * (i * 4 + step) / 32;
    const int inner = radius / 4;
    graphics_draw_line(ctx,
        GPoint(center.x + sin_lookup(angle) * inner / TRIG_MAX_RATIO,
               center.y - cos_lookup(angle) * inner / TRIG_MAX_RATIO),
        GPoint(center.x + sin_lookup(angle) * radius / TRIG_MAX_RATIO,
               center.y - cos_lookup(angle) * radius / TRIG_MAX_RATIO));
  }
}

static void prv_home_update(Layer *layer, GContext *ctx) {
  const GRect bounds = layer_get_bounds(layer);
  const int middle = bounds.size.h / 2;
  graphics_context_set_text_color(ctx, GColorBlack);
  prv_draw_burst(ctx, GPoint(bounds.size.w / 2, middle - 32), bounds.size.h / 7, 0);
  graphics_draw_text(ctx, "Ask Claude", fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                     GRect(0, middle, bounds.size.w, 34), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, "Select to speak\nHold for menu", fonts_get_system_font(FONT_KEY_GOTHIC_18),
                     GRect(0, middle + 34, bounds.size.w, 44), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
}

static bool prv_is_large_screen(void) {
  return layer_get_bounds(window_get_root_layer(s_window)).size.w >= 200;
}

static void prv_layout(void) {
  const GRect bounds = layer_get_bounds(scroll_layer_get_layer(s_scroll));
  const int margin = PBL_IF_ROUND_ELSE(bounds.size.w / 8, 6);
  const int width = bounds.size.w - 2 * margin;
  int y = PBL_IF_ROUND_ELSE(12, 0);

  text_layer_set_size(s_question_layer, GSize(width, 2000));
  const int question_height = text_layer_get_content_size(s_question_layer).h + 6;
  layer_set_frame(text_layer_get_layer(s_question_layer), GRect(margin, y, width, question_height));
  y += question_height + 2;

  text_layer_set_size(s_answer_layer, GSize(width, 20000));
  const int answer_height = text_layer_get_content_size(s_answer_layer).h + 8;
  layer_set_frame(text_layer_get_layer(s_answer_layer), GRect(margin, y, width, answer_height));
  y += answer_height + PBL_IF_ROUND_ELSE(bounds.size.h / 4, 8);

  scroll_layer_set_content_size(s_scroll, GSize(bounds.size.w, y));
}

static void prv_refresh(void) {
  if (!s_scroll) {
    return;
  }
  layer_set_hidden(s_home_layer, s_state != StateHome);
  layer_set_hidden(scroll_layer_get_layer(s_scroll), s_state == StateHome);
  layer_set_hidden(s_spinner_layer, s_state != StateThinking);
  text_layer_set_text(s_question_layer, s_question);
  text_layer_set_text(s_answer_layer, s_answer);
  prv_layout();
}

static void prv_spinner_update(Layer *layer, GContext *ctx) {
  const GRect bounds = layer_get_bounds(layer);
  prv_draw_burst(ctx, grect_center_point(&bounds), 16, s_spinner_step);
}

static void prv_spinner_tick(void *context) {
  s_spinner_timer = NULL;
  if (s_state == StateThinking) {
    s_spinner_step = (s_spinner_step + 1) % 4;
    layer_mark_dirty(s_spinner_layer);
    s_spinner_timer = app_timer_register(SPINNER_MS, prv_spinner_tick, NULL);
  }
}

// --- State -------------------------------------------------------------------------------------

static void prv_cancel_timer(AppTimer **timer) {
  if (*timer) {
    app_timer_cancel(*timer);
    *timer = NULL;
  }
}

static void prv_copy(char *dest, const char *src, size_t size) {
  strncpy(dest, src, size - 1);
  dest[size - 1] = '\0';
}

static void prv_show_error(const char *message) {
  prv_cancel_timer(&s_timeout_timer);
  prv_cancel_timer(&s_send_timer);
  s_send_pending = false;
  s_state = StateError;
  prv_copy(s_answer, message, sizeof(s_answer));
  prv_refresh();
  vibes_double_pulse();
}

static void prv_timed_out(void *context) {
  s_timeout_timer = NULL;
  prv_show_error(s_phone_ready ? "No answer arrived. Try asking again."
                               : "Your phone didn't respond. Check that the Pebble app is running.");
}

static void prv_start_timeout(uint32_t ms) {
  prv_cancel_timer(&s_timeout_timer);
  s_timeout_timer = app_timer_register(ms, prv_timed_out, NULL);
}

static void prv_ask(const char *question) {
  prv_copy(s_question, question, sizeof(s_question));
  s_answer[0] = '\0';
  s_request_id++;
  s_state = StateThinking;
  scroll_layer_set_content_offset(s_scroll, GPointZero, false);
  prv_refresh();
  if (!s_spinner_timer) {
    prv_spinner_tick(NULL);
  }

  if (!connection_service_peek_pebblekit_connection()) {
    prv_show_error("Your phone isn't connected.");
    return;
  }
  s_send_pending = true;
  s_send_attempts = 0;
  prv_start_timeout(PHONE_READY_TIMEOUT_MS);
  prv_send_pending(NULL);
}

static void prv_new_chat(void) {
  prv_cancel_timer(&s_timeout_timer);
  s_request_id++;
  s_send_pending = false;
  s_new_chat_pending = true;
  s_send_attempts = 0;
  s_state = StateHome;
  s_question[0] = '\0';
  s_answer[0] = '\0';
  prv_refresh();
  prv_send_pending(NULL);
}

// --- Phone messages ----------------------------------------------------------------------------

static void prv_retry_send(void) {
  if (++s_send_attempts >= MAX_SEND_ATTEMPTS) {
    s_new_chat_pending = false;
    if (s_send_pending) {
      prv_show_error("Couldn't send that to your phone. Try again.");
    }
    return;
  }
  prv_cancel_timer(&s_send_timer);
  s_send_timer = app_timer_register(SEND_RETRY_MS, prv_send_pending, NULL);
}

// Sends whatever is waiting: first a new-chat request, then the question. Does nothing until the
// phone side has started, which then calls this again.
static void prv_send_pending(void *context) {
  if (context == NULL) {
    s_send_timer = NULL;
  }
  if (!s_phone_ready || (!s_new_chat_pending && !s_send_pending)) {
    return;
  }
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) {
    prv_retry_send();
    return;
  }
  if (s_new_chat_pending) {
    dict_write_uint8(iter, MESSAGE_KEY_NewChat, 1);
  } else {
    dict_write_int32(iter, MESSAGE_KEY_RequestId, s_request_id);
    dict_write_cstring(iter, MESSAGE_KEY_Prompt, s_question);
  }
  if (app_message_outbox_send() != APP_MSG_OK) {
    prv_retry_send();
  }
}

static void prv_outbox_sent(DictionaryIterator *iter, void *context) {
  s_send_attempts = 0;
  if (dict_find(iter, MESSAGE_KEY_NewChat)) {
    s_new_chat_pending = false;
  }
  const Tuple *id = dict_find(iter, MESSAGE_KEY_RequestId);
  if (id && id->value->int32 == s_request_id && s_send_pending) {
    s_send_pending = false;
    prv_start_timeout(ANSWER_TIMEOUT_MS);
  }
  prv_send_pending(NULL);
}

static void prv_outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  prv_retry_send();
}

static void prv_append_answer(const char *chunk) {
  const size_t used = strlen(s_answer);
  // The phone keeps answers within this buffer, so a chunk that doesn't fit is a bug there.
  if (used + strlen(chunk) < sizeof(s_answer)) {
    strcpy(s_answer + used, chunk);
  }
}

static void prv_inbox_received(DictionaryIterator *iter, void *context) {
  const Tuple *tuple;
  if ((tuple = dict_find(iter, MESSAGE_KEY_QuickPrompts))) {
    prv_copy(s_prompts, tuple->value->cstring, sizeof(s_prompts));
    persist_write_string(PERSIST_PROMPTS, s_prompts);
  }
  if ((tuple = dict_find(iter, MESSAGE_KEY_ConfirmVoice))) {
    s_confirm_voice = tuple->value->int32 != 0;
    persist_write_bool(PERSIST_CONFIRM_VOICE, s_confirm_voice);
    if (s_dictation) {
      dictation_session_enable_confirmation(s_dictation, s_confirm_voice);
    }
  }
  if (dict_find(iter, MESSAGE_KEY_Ready)) {
    s_phone_ready = true;
    prv_send_pending(NULL);
  }

  tuple = dict_find(iter, MESSAGE_KEY_RequestId);
  if (!tuple || tuple->value->int32 != s_request_id) {
    return;
  }
  // Request 0 is the previous exchange, sent at launch so it can be read again.
  const bool restoring = s_request_id == 0;
  if ((tuple = dict_find(iter, MESSAGE_KEY_Question))) {
    prv_copy(s_question, tuple->value->cstring, sizeof(s_question));
    s_answer[0] = '\0';
    s_state = StateAnswering;
    prv_refresh();
  }
  if ((tuple = dict_find(iter, MESSAGE_KEY_Chunk))) {
    if (s_state == StateThinking) {
      s_state = StateAnswering;
      vibes_short_pulse();
      light_enable_interaction();
    }
    prv_append_answer(tuple->value->cstring);
    prv_refresh();
    if (!restoring) {
      prv_start_timeout(ANSWER_TIMEOUT_MS);
    }
  }
  if ((tuple = dict_find(iter, MESSAGE_KEY_Error))) {
    prv_show_error(tuple->value->cstring);
  }
  if (dict_find(iter, MESSAGE_KEY_Done)) {
    prv_cancel_timer(&s_timeout_timer);
    s_state = StateDone;
  }
}

// --- Input -------------------------------------------------------------------------------------

static void prv_dictation_done(DictationSession *session, DictationSessionStatus status, char *transcription,
                               void *context) {
  // The system has already explained any failure to the user.
  if (status == DictationSessionStatusSuccess) {
    prv_ask(transcription);
  }
}

static void prv_start_dictation(void) {
  if (!s_dictation) {
    s_dictation = dictation_session_create(QUESTION_SIZE, prv_dictation_done, NULL);
    if (!s_dictation) {
      prv_show_error("Voice input isn't available. Hold Select for quick prompts.");
      return;
    }
    dictation_session_enable_confirmation(s_dictation, s_confirm_voice);
  }
  dictation_session_start(s_dictation);
}

static void prv_select_click(ClickRecognizerRef recognizer, void *context) {
  prv_start_dictation();
}

static void prv_select_long_click(ClickRecognizerRef recognizer, void *context) {
  menu_window_push(s_prompts, (MenuWindowCallbacks) { .new_chat = prv_new_chat, .ask = prv_ask });
}

// The scroll layer adds this to its own Up and Down handling.
static void prv_click_config(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, prv_select_long_click, NULL);
}

#if defined(_PBL_API_EXISTS_window_attach_recognizer)
static void prv_pan(const Recognizer *recognizer, RecognizerEvent event) {
  if (event == RecognizerEvent_Started) {
    s_pan_start = scroll_layer_get_content_offset(s_scroll).y;
  } else if (event == RecognizerEvent_Updated) {
    const int visible = layer_get_bounds(scroll_layer_get_layer(s_scroll)).size.h;
    const int lowest = visible - scroll_layer_get_content_size(s_scroll).h;
    int y = s_pan_start + pan_recognizer_get_delta_since_start(recognizer).y;
    y = y < lowest ? lowest : y;
    y = y > 0 ? 0 : y;
    scroll_layer_set_content_offset(s_scroll, GPoint(0, y), false);
  }
}
#endif

// --- Window ------------------------------------------------------------------------------------

static TextLayer *prv_create_text(const char *font_key, GColor color) {
  TextLayer *layer = text_layer_create(GRect(0, 0, 10, 10));
  text_layer_set_font(layer, fonts_get_system_font(font_key));
  text_layer_set_text_color(layer, color);
  text_layer_set_background_color(layer, GColorClear);
  text_layer_set_text_alignment(layer, PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft));
  scroll_layer_add_child(s_scroll, text_layer_get_layer(layer));
  return layer;
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect content = layer_get_bounds(root);
  content.origin.y += STATUS_BAR_LAYER_HEIGHT;
  content.size.h -= STATUS_BAR_LAYER_HEIGHT;

  s_home_layer = layer_create(content);
  layer_set_update_proc(s_home_layer, prv_home_update);
  layer_add_child(root, s_home_layer);

  s_scroll = scroll_layer_create(content);
  scroll_layer_set_shadow_hidden(s_scroll, true);
  scroll_layer_set_callbacks(s_scroll, (ScrollLayerCallbacks) { .click_config_provider = prv_click_config });
  scroll_layer_set_click_config_onto_window(s_scroll, window);
  layer_add_child(root, scroll_layer_get_layer(s_scroll));

  const bool large = prv_is_large_screen();
  s_question_layer = prv_create_text(large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD,
                                     PBL_IF_COLOR_ELSE(GColorWindsorTan, GColorBlack));
  s_answer_layer = prv_create_text(large ? FONT_KEY_GOTHIC_24 : FONT_KEY_GOTHIC_18, GColorBlack);

  s_status_bar = status_bar_layer_create();
  status_bar_layer_set_colors(s_status_bar, GColorWhite, GColorBlack);
  layer_add_child(root, status_bar_layer_get_layer(s_status_bar));

  // Shown at the bottom of the screen until answer text arrives.
  const int spinner_size = 40;
  s_spinner_layer = layer_create(GRect((content.size.w - spinner_size) / 2,
      content.origin.y + content.size.h - spinner_size - PBL_IF_ROUND_ELSE(18, 6), spinner_size, spinner_size));
  layer_set_update_proc(s_spinner_layer, prv_spinner_update);
  layer_add_child(root, s_spinner_layer);

#if defined(_PBL_API_EXISTS_window_attach_recognizer)
  window_set_touch_bridge_disabled(window, true);
  window_attach_recognizer(window, pan_recognizer_create(prv_pan, NULL, PanAxis_Vertical));
#endif

  prv_refresh();
}

static void prv_window_appear(Window *window) {
  // Opened from a Quick Launch button: go straight to listening, once.
  static bool s_launched;
  if (!s_launched && launch_reason() == APP_LAUNCH_QUICK_LAUNCH) {
    prv_start_dictation();
  }
  s_launched = true;
}

static void prv_window_unload(Window *window) {
  text_layer_destroy(s_question_layer);
  text_layer_destroy(s_answer_layer);
  scroll_layer_destroy(s_scroll);
  s_scroll = NULL;
  layer_destroy(s_home_layer);
  layer_destroy(s_spinner_layer);
  status_bar_layer_destroy(s_status_bar);
}

void chat_window_push(void) {
  if (persist_exists(PERSIST_PROMPTS)) {
    persist_read_string(PERSIST_PROMPTS, s_prompts, sizeof(s_prompts));
  }
  if (persist_exists(PERSIST_CONFIRM_VOICE)) {
    s_confirm_voice = persist_read_bool(PERSIST_CONFIRM_VOICE);
  }

  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = prv_window_load,
    .appear = prv_window_appear,
    .unload = prv_window_unload,
  });
  window_stack_push(s_window, true);

  app_message_register_inbox_received(prv_inbox_received);
  app_message_register_outbox_sent(prv_outbox_sent);
  app_message_register_outbox_failed(prv_outbox_failed);
  app_message_open(INBOX_SIZE, OUTBOX_SIZE);
}

void chat_window_destroy(void) {
  if (s_dictation) {
    dictation_session_destroy(s_dictation);
  }
  window_destroy(s_window);
}
