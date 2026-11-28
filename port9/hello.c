#include "mruby.h"

int main(void) {
  mrb_state *mrb = mrb_open();
//  mrb_value res = mrb_load_string(mrb, "puts 'Hello from mruby!'");
  mrb_value res = mrb_load_string(mrb, "[1, 2, 3].map { |x| x * 2 }");

// Check for Ruby exceptions before reading the result
if (mrb->exc) {
  mrb_value exc_str = mrb_funcall(mrb, mrb_obj_value(mrb->exc), "inspect", 0);
  printf("Ruby Error: %s\n", mrb_str_to_cstr(mrb, exc_str));
  mrb->exc = NULL;
} else {
  // Convert any object to a Ruby String via .inspect (or .to_s)
  mrb_value str = mrb_funcall(mrb, res, "inspect", 0);
  printf("Result: %s\n", mrb_str_to_cstr(mrb, str));
}

  mrb_close(mrb);
  return 0;
}
