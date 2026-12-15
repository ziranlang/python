#include "py_common.h"

static zx_value mb_reply_str(zx_value reply, zx_value args) {
  (void)args;
  return reply;
}

static zx_value mb_reply_bool(zx_value reply, zx_value args) {
  (void)args;
  return reply;
}

static void zx_module_init(void) {
  zxv_export("OK", zxv_string("ok"), "string");
  zxv_export("YES", zxv_string("yes"), "string");
  zxv_export("NO", zxv_string("no"), "string");
  zxv_export("CANCEL", zxv_string("cancel"), "string");
  zxv_export("RETRY", zxv_string("retry"), "string");
  zxv_export("showinfo", zxv_bind(mb_reply_str, zxv_string("ok")),
             "(title?: string, message?: string, options?: any) => string");
  zxv_export("showwarning", zxv_bind(mb_reply_str, zxv_string("ok")),
             "(title?: string, message?: string, options?: any) => string");
  zxv_export("showerror", zxv_bind(mb_reply_str, zxv_string("ok")),
             "(title?: string, message?: string, options?: any) => string");
  zxv_export("askquestion", zxv_bind(mb_reply_str, zxv_string("yes")),
             "(title?: string, message?: string, options?: any) => string");
  zxv_export("askokcancel", zxv_bind(mb_reply_bool, zxv_boolean(1)),
             "(title?: string, message?: string, options?: any) => boolean");
  zxv_export("askyesno", zxv_bind(mb_reply_bool, zxv_boolean(1)),
             "(title?: string, message?: string, options?: any) => boolean");
  zxv_export("askyesnocancel", zxv_bind(mb_reply_bool, zxv_boolean(1)),
             "(title?: string, message?: string, options?: any) => boolean | null");
  zxv_export("askretrycancel", zxv_bind(mb_reply_bool, zxv_boolean(1)),
             "(title?: string, message?: string, options?: any) => boolean");
}
