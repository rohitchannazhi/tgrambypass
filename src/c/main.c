#include "chat_window.h"

int main(void) {
  chat_window_push();
  app_event_loop();
  chat_window_destroy();
}
