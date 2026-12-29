#pragma once
#include <pebble.h>

typedef struct {
  void (*new_chat)(void);
  void (*ask)(const char *prompt);
} MenuWindowCallbacks;

// Prompts are separated by newlines. The text is copied.
void menu_window_push(const char *prompts, MenuWindowCallbacks callbacks);
