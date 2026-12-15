#include "py_tkinter.h"

/* Pure C99 tkinter implementation for Python, TypeScript, JavaScript, Lua & C. */

/* ---- Tk & Toplevel ---- */

static zx_value tk_wm_title(zx_value self, zx_value args) {
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    zx_value t = zxv_to_string(zxv_get(args, zxv_number(0)));
    zxv_set(self, zxv_string("_title"), t);
    return zxv_undefined();
  }
  return zxv_get(self, zxv_string("_title"));
}

static zx_value tk_wm_geometry(zx_value self, zx_value args) {
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    char *s = py_cstr(zxv_get(args, zxv_number(0)), NULL);
    int w = 0, h = 0, x = 0, y = 0;
    const char *p = s;
    w = (int)strtol(p, (char **)&p, 10);
    if (*p == 'x' || *p == 'X') {
      h = (int)strtol(p + 1, (char **)&p, 10);
    }
    if (*p == '+' || *p == '-') {
      x = (int)strtol(p, (char **)&p, 10);
    }
    if (*p == '+' || *p == '-') {
      y = (int)strtol(p, (char **)&p, 10);
    }
    free(s);
    if (w > 0) {
      zxv_set(self, zxv_string("_geo_w"), zxv_number(w));
    }
    if (h > 0) {
      zxv_set(self, zxv_string("_geo_h"), zxv_number(h));
    }
    zxv_set(self, zxv_string("_geo_x"), zxv_number(x));
    zxv_set(self, zxv_string("_geo_y"), zxv_number(y));
    return zxv_undefined();
  }
  char buf[64];
  snprintf(buf, sizeof(buf), "%dx%d+%d+%d",
           (int)zxv_as_number(zxv_get(self, zxv_string("_geo_w"))),
           (int)zxv_as_number(zxv_get(self, zxv_string("_geo_h"))),
           (int)zxv_as_number(zxv_get(self, zxv_string("_geo_x"))),
           (int)zxv_as_number(zxv_get(self, zxv_string("_geo_y"))));
  return zxv_string(buf);
}

static zx_value tk_wm_resizable(zx_value self, zx_value args) {
  if (zxv_length(args) >= 2) {
    zxv_set(self, zxv_string("_res_w"),
            zxv_boolean(zxv_truth(zxv_get(args, zxv_number(0)))));
    zxv_set(self, zxv_string("_res_h"),
            zxv_boolean(zxv_truth(zxv_get(args, zxv_number(1)))));
    return zxv_undefined();
  }
  return py_tuple_from_array(zxv_list(zxv_get(self, zxv_string("_res_w")),
                                      zxv_get(self, zxv_string("_res_h"))));
}

static zx_value tk_wm_minsize(zx_value self, zx_value args) {
  if (zxv_length(args) >= 2) {
    zxv_set(self, zxv_string("_min_w"), zxv_get(args, zxv_number(0)));
    zxv_set(self, zxv_string("_min_h"), zxv_get(args, zxv_number(1)));
    return zxv_undefined();
  }
  return py_tuple_from_array(zxv_list(zxv_get(self, zxv_string("_min_w")),
                                      zxv_get(self, zxv_string("_min_h"))));
}

static zx_value tk_wm_state(zx_value self, zx_value args) {
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    zxv_set(self, zxv_string("_wm_state"), zxv_to_string(zxv_get(args, zxv_number(0))));
    return zxv_undefined();
  }
  return zxv_get(self, zxv_string("_wm_state"));
}

static zx_value tk_wm_withdraw(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_wm_state"), zxv_string("withdrawn"));
  return zxv_undefined();
}

static zx_value tk_wm_deiconify(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_wm_state"), zxv_string("normal"));
  return zxv_undefined();
}

static zx_value tk_wm_protocol(zx_value self, zx_value args) {
  zx_value name = zxv_get(args, zxv_number(0));
  zx_value prot = zxv_get(self, zxv_string("_protocols"));
  if (zxv_length(args) > 1 && !py_absent(zxv_get(args, zxv_number(1)))) {
    zxv_set(prot, name, zxv_get(args, zxv_number(1)));
    return zxv_undefined();
  }
  return zxv_get(prot, name);
}

static zx_value tk_mainloop(zx_value self, zx_value args) {
  (void)args;
  tk_update(self, args);
  return zxv_undefined();
}

static void tk_attach_wm_api(zx_value w) {
  zxv_set(w, zxv_string("_geo_x"), zxv_number(0));
  zxv_set(w, zxv_string("_geo_y"), zxv_number(0));
  zxv_set(w, zxv_string("_res_w"), zxv_boolean(1));
  zxv_set(w, zxv_string("_res_h"), zxv_boolean(1));
  zxv_set(w, zxv_string("_min_w"), zxv_number(1));
  zxv_set(w, zxv_string("_min_h"), zxv_number(1));
  zxv_set(w, zxv_string("_wm_state"), zxv_string("normal"));
  zxv_set(w, zxv_string("_protocols"), zxv_object());
  zxv_set(w, zxv_string("title"), zxv_bind(tk_wm_title, w));
  zxv_set(w, zxv_string("wm_title"), zxv_bind(tk_wm_title, w));
  zxv_set(w, zxv_string("geometry"), zxv_bind(tk_wm_geometry, w));
  zxv_set(w, zxv_string("wm_geometry"), zxv_bind(tk_wm_geometry, w));
  zxv_set(w, zxv_string("resizable"), zxv_bind(tk_wm_resizable, w));
  zxv_set(w, zxv_string("minsize"), zxv_bind(tk_wm_minsize, w));
  zxv_set(w, zxv_string("state"), zxv_bind(tk_wm_state, w));
  zxv_set(w, zxv_string("withdraw"), zxv_bind(tk_wm_withdraw, w));
  zxv_set(w, zxv_string("deiconify"), zxv_bind(tk_wm_deiconify, w));
  zxv_set(w, zxv_string("protocol"), zxv_bind(tk_wm_protocol, w));
  zxv_set(w, zxv_string("mainloop"), zxv_bind(tk_mainloop, w));
  zxv_set(w, zxv_string("quit"), zxv_bind(tk_destroy, w));
}

static zx_value tk_root_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Tk", args, zxv_undefined());
  tk_attach_wm_api(w);
  tk_layout_tree(w, 0, 0, 200, 200);
  return w;
}

static zx_value tk_toplevel_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Toplevel", args, zxv_undefined());
  tk_attach_wm_api(w);
  return w;
}

/* ---- Button, Checkbutton, Radiobutton ---- */

static zx_value tk_invoke(zx_value self, zx_value args) {
  (void)args;
  if (zxv_equal(tk_get_opt(self, "state", zxv_string("normal")),
                zxv_string("disabled"))) {
    return zxv_undefined();
  }
  zx_value cmd = tk_get_opt(self, "command", zxv_undefined());
  if (!py_absent(cmd) && zxv_equal(zxv_typeof(cmd), zxv_string("function"))) {
    return zxv_call0(cmd);
  }
  return zxv_undefined();
}

static zx_value tk_check_select(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_checked"), zxv_boolean(1));
  zx_value var = tk_get_opt(self, "variable", zxv_undefined());
  if (!py_absent(var) && zxv_truth(zxv_get(var, zxv_string("_tk_var")))) {
    zx_value val =
        zxv_equal(zxv_get(self, zxv_string("_wclass")), zxv_string("Radiobutton"))
            ? tk_get_opt(self, "value", zxv_number(1))
            : tk_get_opt(self, "onvalue", zxv_number(1));
    zxv_method1(var, "set", val);
  }
  return zxv_undefined();
}

static zx_value tk_check_deselect(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_checked"), zxv_boolean(0));
  if (zxv_equal(zxv_get(self, zxv_string("_wclass")), zxv_string("Checkbutton"))) {
    zx_value var = tk_get_opt(self, "variable", zxv_undefined());
    if (!py_absent(var) && zxv_truth(zxv_get(var, zxv_string("_tk_var")))) {
      zxv_method1(var, "set", tk_get_opt(self, "offvalue", zxv_number(0)));
    }
  }
  return zxv_undefined();
}

static zx_value tk_check_toggle(zx_value self, zx_value args) {
  if (zxv_truth(zxv_get(self, zxv_string("_checked")))) {
    return tk_check_deselect(self, args);
  }
  return tk_check_select(self, args);
}

static zx_value tk_check_invoke(zx_value self, zx_value args) {
  if (zxv_equal(zxv_get(self, zxv_string("_wclass")), zxv_string("Radiobutton"))) {
    tk_check_select(self, args);
  } else {
    tk_check_toggle(self, args);
  }
  return tk_invoke(self, args);
}

static zx_value tk_button_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Button", args, zxv_undefined());
  zxv_set(w, zxv_string("invoke"), zxv_bind(tk_invoke, w));
  return w;
}

static zx_value tk_checkbutton_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w =
      tk_make_widget("Checkbutton", args,
                     zxv_record("onvalue", zxv_number(1), "offvalue", zxv_number(0)));
  zxv_set(w, zxv_string("_checked"), zxv_boolean(0));
  zxv_set(w, zxv_string("select"), zxv_bind(tk_check_select, w));
  zxv_set(w, zxv_string("deselect"), zxv_bind(tk_check_deselect, w));
  zxv_set(w, zxv_string("toggle"), zxv_bind(tk_check_toggle, w));
  zxv_set(w, zxv_string("invoke"), zxv_bind(tk_check_invoke, w));
  return w;
}

static zx_value tk_radiobutton_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Radiobutton", args, zxv_undefined());
  zxv_set(w, zxv_string("_checked"), zxv_boolean(0));
  zxv_set(w, zxv_string("select"), zxv_bind(tk_check_select, w));
  zxv_set(w, zxv_string("deselect"), zxv_bind(tk_check_deselect, w));
  zxv_set(w, zxv_string("invoke"), zxv_bind(tk_check_invoke, w));
  return w;
}

/* ---- Entry, Spinbox, Scale ---- */

static zx_value tk_entry_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Entry", args, zxv_undefined());
  tk_attach_entry_api(w);
  zx_value tv = tk_get_opt(w, "textvariable", zxv_undefined());
  if (!py_absent(tv) && zxv_truth(zxv_get(tv, zxv_string("_tk_var")))) {
    zxv_set(w, zxv_string("_entry_val"),
            zxv_to_string(zxv_get(tv, zxv_string("_val"))));
  }
  return w;
}

static zx_value tk_scale_get(zx_value self, zx_value args) {
  (void)args;
  zx_value var = tk_get_opt(self, "variable", zxv_undefined());
  if (!py_absent(var) && zxv_truth(zxv_get(var, zxv_string("_tk_var")))) {
    return zxv_get(var, zxv_string("_val"));
  }
  return zxv_get(self, zxv_string("_scale_val"));
}

static zx_value tk_scale_set(zx_value self, zx_value args) {
  double v = zxv_as_number(zxv_get(args, zxv_number(0)));
  zx_value from_v = tk_get_opt(self, "from_", zxv_undefined());
  if (py_absent(from_v)) {
    from_v = tk_get_opt(self, "from", zxv_number(0));
  }
  double lo = zxv_is_number(from_v) ? zxv_as_number(from_v) : 0.0;
  double hi = zxv_as_number(tk_get_opt(self, "to", zxv_number(100)));
  if (lo <= hi) {
    if (v < lo) {
      v = lo;
    }
    if (v > hi) {
      v = hi;
    }
  }
  zxv_set(self, zxv_string("_scale_val"), zxv_number(v));
  zx_value var = tk_get_opt(self, "variable", zxv_undefined());
  if (!py_absent(var) && zxv_truth(zxv_get(var, zxv_string("_tk_var")))) {
    zxv_method1(var, "set", zxv_number(v));
  }
  return zxv_undefined();
}

static zx_value tk_scale_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget(
      "Scale", args, zxv_record("from_", zxv_number(0), "to", zxv_number(100)));
  zxv_set(w, zxv_string("_scale_val"), tk_get_opt(w, "from_", zxv_number(0)));
  zxv_set(w, zxv_string("get"), zxv_bind(tk_scale_get, w));
  zxv_set(w, zxv_string("set"), zxv_bind(tk_scale_set, w));
  return w;
}

static zx_value tk_spinbox_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Spinbox", args, zxv_undefined());
  tk_attach_entry_api(w);
  return w;
}

/* ---- Text ---- */

static size_t tk_text_pos(const char *s, size_t slen, zx_value idx_v) {
  char *spec = py_cstr(idx_v, NULL);
  size_t pos = slen;
  if (strcmp(spec, "end-1c") == 0) {
    pos = slen > 0 ? slen - 1 : 0;
  } else if (strcmp(spec, "end") == 0 || strcmp(spec, "insert") == 0) {
    pos = slen;
  } else {
    const char *dot = strchr(spec, '.');
    int line = (int)strtol(spec, NULL, 10);
    int col = dot ? (int)strtol(dot + 1, NULL, 10) : 0;
    if (line < 1) {
      line = 1;
    }
    int cur_l = 1;
    size_t i = 0;
    while (i < slen && cur_l < line) {
      if (s[i++] == '\n') {
        cur_l++;
      }
    }
    int cur_c = 0;
    while (i < slen && s[i] != '\n' && cur_c < col) {
      i++;
      cur_c++;
    }
    pos = i;
  }
  free(spec);
  return pos;
}

static zx_value tk_text_index(zx_value self, zx_value args) {
  size_t slen = 0;
  char *s = py_cstr(zxv_get(self, zxv_string("_text_buf")), &slen);
  size_t pos = tk_text_pos(s, slen, zxv_get(args, zxv_number(0)));
  int line = 1, col = 0;
  for (size_t i = 0; i < pos; i++) {
    if (s[i] == '\n') {
      line++;
      col = 0;
    } else {
      col++;
    }
  }
  free(s);
  char buf[32];
  snprintf(buf, sizeof(buf), "%d.%d", line, col);
  return zxv_string(buf);
}

static zx_value tk_text_insert(zx_value self, zx_value args) {
  size_t slen = 0;
  char *s = py_cstr(zxv_get(self, zxv_string("_text_buf")), &slen);
  size_t pos = tk_text_pos(s, slen, zxv_get(args, zxv_number(0)));
  if (pos >= slen && slen > 0) {
    pos = slen - 1;
  }
  size_t ilen = 0;
  char *ins = py_cstr(zxv_get(args, zxv_number(1)), &ilen);
  char *out = (char *)malloc(slen + ilen + 1);
  memcpy(out, s, pos);
  memcpy(out + pos, ins, ilen);
  memcpy(out + pos + ilen, s + pos, slen - pos);
  out[slen + ilen] = 0;
  zxv_set(self, zxv_string("_text_buf"), py_str_n(out, slen + ilen));
  free(out);
  free(ins);
  free(s);
  return zxv_undefined();
}

static zx_value tk_text_get(zx_value self, zx_value args) {
  size_t slen = 0;
  char *s = py_cstr(zxv_get(self, zxv_string("_text_buf")), &slen);
  size_t p1 = tk_text_pos(s, slen, zxv_get(args, zxv_number(0)));
  size_t p2 = zxv_length(args) > 1 ? tk_text_pos(s, slen, zxv_get(args, zxv_number(1)))
                                   : p1 + 1;
  if (p2 > slen) {
    p2 = slen;
  }
  zx_value res = (p2 > p1) ? py_str_n(s + p1, p2 - p1) : __zxv_empty_string();
  free(s);
  return res;
}

static zx_value tk_text_delete(zx_value self, zx_value args) {
  size_t slen = 0;
  char *s = py_cstr(zxv_get(self, zxv_string("_text_buf")), &slen);
  size_t p1 = tk_text_pos(s, slen, zxv_get(args, zxv_number(0)));
  size_t p2 = zxv_length(args) > 1 ? tk_text_pos(s, slen, zxv_get(args, zxv_number(1)))
                                   : p1 + 1;
  if (p2 >= slen && slen > 0) {
    p2 = slen - 1;
  }
  if (p2 > p1) {
    char *out = (char *)malloc(slen - (p2 - p1) + 1);
    memcpy(out, s, p1);
    memcpy(out + p1, s + p2, slen - p2);
    out[slen - (p2 - p1)] = 0;
    zxv_set(self, zxv_string("_text_buf"), py_str_n(out, slen - (p2 - p1)));
    free(out);
  }
  free(s);
  return zxv_undefined();
}

static zx_value tk_text_tag(zx_value self, zx_value args) {
  (void)self;
  (void)args;
  return zxv_undefined();
}

static zx_value tk_text_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Text", args, zxv_undefined());
  zxv_set(w, zxv_string("_text_buf"), zxv_string("\n"));
  zxv_set(w, zxv_string("insert"), zxv_bind(tk_text_insert, w));
  zxv_set(w, zxv_string("get"), zxv_bind(tk_text_get, w));
  zxv_set(w, zxv_string("delete"), zxv_bind(tk_text_delete, w));
  zxv_set(w, zxv_string("index"), zxv_bind(tk_text_index, w));
  zxv_set(w, zxv_string("tag_add"), zxv_bind(tk_text_tag, w));
  zxv_set(w, zxv_string("tag_config"), zxv_bind(tk_text_tag, w));
  zxv_set(w, zxv_string("tag_configure"), zxv_bind(tk_text_tag, w));
  return w;
}

/* ---- Listbox ---- */

static size_t tk_lb_idx(zx_value items, zx_value idx_v, int for_end) {
  size_t len = (size_t)zxv_length(items);
  if (zxv_is_number(idx_v)) {
    int p = (int)zxv_as_number(idx_v);
    return p < 0 ? 0 : (size_t)p > len ? len : (size_t)p;
  }
  char *s = py_cstr(idx_v, NULL);
  size_t res = (strcmp(s, "end") == 0) ? (for_end ? len : (len > 0 ? len - 1 : 0))
                                       : (size_t)strtol(s, NULL, 10);
  free(s);
  return res > len ? len : res;
}

static zx_value tk_lb_insert(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  size_t pos = tk_lb_idx(items, zxv_get(args, zxv_number(0)), 1);
  for (size_t i = 1; i < (size_t)zxv_length(args); i++) {
    zxv_method3(items, "splice", zxv_number((double)(pos++)), zxv_number(0),
                zxv_get(args, zxv_number((double)i)));
  }
  return zxv_undefined();
}

static zx_value tk_lb_delete(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  size_t len = (size_t)zxv_length(items);
  if (len == 0) {
    return zxv_undefined();
  }
  size_t p1 = tk_lb_idx(items, zxv_get(args, zxv_number(0)), 0);
  size_t p2 =
      zxv_length(args) > 1 ? tk_lb_idx(items, zxv_get(args, zxv_number(1)), 0) : p1;
  if (p2 >= len) {
    p2 = len - 1;
  }
  if (p2 >= p1) {
    zxv_method2(items, "splice", zxv_number((double)p1),
                zxv_number((double)(p2 - p1 + 1)));
  }
  return zxv_undefined();
}

static zx_value tk_lb_get(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  size_t p1 = tk_lb_idx(items, zxv_get(args, zxv_number(0)), 0);
  if (zxv_length(args) < 2) {
    return zxv_get(items, zxv_number((double)p1));
  }
  size_t p2 = tk_lb_idx(items, zxv_get(args, zxv_number(1)), 0);
  size_t len = (size_t)zxv_length(items);
  if (p2 >= len && len > 0) {
    p2 = len - 1;
  }
  zx_value out = zxv_array();
  for (size_t i = p1, o = 0; i <= p2 && i < len; i++) {
    zxv_set(out, zxv_number((double)o++), zxv_get(items, zxv_number((double)i)));
  }
  return py_tuple_from_array(out);
}

static zx_value tk_lb_size(zx_value self, zx_value args) {
  (void)args;
  return zxv_number(zxv_length(zxv_get(self, zxv_string("_items"))));
}

static zx_value tk_lb_sel_set(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_items"));
  zx_value sel = zxv_get(self, zxv_string("_sel"));
  size_t p1 = tk_lb_idx(items, zxv_get(args, zxv_number(0)), 0);
  size_t p2 =
      zxv_length(args) > 1 ? tk_lb_idx(items, zxv_get(args, zxv_number(1)), 0) : p1;
  for (size_t i = p1; i <= p2 && i < (size_t)zxv_length(items); i++) {
    zxv_set(sel, zxv_number(zxv_length(sel)), zxv_number((double)i));
  }
  return zxv_undefined();
}

static zx_value tk_lb_cursel(zx_value self, zx_value args) {
  (void)args;
  return py_tuple_from_array(zxv_get(self, zxv_string("_sel")));
}

static zx_value tk_lb_sel_clear(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_sel"), zxv_array());
  return zxv_undefined();
}

static zx_value tk_listbox_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Listbox", args, zxv_undefined());
  zxv_set(w, zxv_string("_items"), zxv_array());
  zxv_set(w, zxv_string("_sel"), zxv_array());
  zxv_set(w, zxv_string("insert"), zxv_bind(tk_lb_insert, w));
  zxv_set(w, zxv_string("delete"), zxv_bind(tk_lb_delete, w));
  zxv_set(w, zxv_string("get"), zxv_bind(tk_lb_get, w));
  zxv_set(w, zxv_string("size"), zxv_bind(tk_lb_size, w));
  zxv_set(w, zxv_string("selection_set"), zxv_bind(tk_lb_sel_set, w));
  zxv_set(w, zxv_string("selection_clear"), zxv_bind(tk_lb_sel_clear, w));
  zxv_set(w, zxv_string("curselection"), zxv_bind(tk_lb_cursel, w));
  return w;
}

/* ---- Canvas ---- */

static zx_value cv_create(const char *itype, zx_value self, zx_value args) {
  zx_value kw;
  size_t n = tk_arg_count(args, &kw);
  zx_value coords = zxv_array();
  for (size_t i = 0; i < n; i++) {
    zx_value a = zxv_get(args, zxv_number((double)i));
    if (zxv_is_array(a)) {
      for (size_t j = 0; j < (size_t)zxv_length(a); j++) {
        zxv_set(coords, zxv_number(zxv_length(coords)),
                zxv_get(a, zxv_number((double)j)));
      }
    } else {
      zxv_set(coords, zxv_number(zxv_length(coords)), zxv_number(zxv_as_number(a)));
    }
  }
  long id = (long)zxv_as_number(zxv_get(self, zxv_string("_next_id")));
  zxv_set(self, zxv_string("_next_id"), zxv_number((double)(id + 1)));
  zx_value opts = zxv_object();
  tk_merge_opts(opts, kw);
  zx_value tags = zxv_array();
  zx_value raw_tags = py_absent(kw) ? zxv_undefined() : zxv_get(kw, zxv_string("tags"));
  if (zxv_is_string(raw_tags)) {
    zxv_set(tags, zxv_number(0), raw_tags);
  } else if (zxv_is_array(raw_tags)) {
    for (size_t i = 0; i < (size_t)zxv_length(raw_tags); i++) {
      zxv_set(tags, zxv_number((double)i), zxv_get(raw_tags, zxv_number((double)i)));
    }
  }
  zx_value item = zxv_record("id", zxv_number((double)id), "type", zxv_string(itype),
                             "coords", coords, "opts", opts, "tags", tags);
  zx_value items = zxv_get(self, zxv_string("_canvas_items"));
  zxv_set(items, zxv_number(zxv_length(items)), item);
  return zxv_number((double)id);
}

static zx_value cv_line(zx_value s, zx_value a) {
  return cv_create("line", s, a);
}

static zx_value cv_rect(zx_value s, zx_value a) {
  return cv_create("rectangle", s, a);
}

static zx_value cv_oval(zx_value s, zx_value a) {
  return cv_create("oval", s, a);
}

static zx_value cv_poly(zx_value s, zx_value a) {
  return cv_create("polygon", s, a);
}

static zx_value cv_arc(zx_value s, zx_value a) {
  return cv_create("arc", s, a);
}

static zx_value cv_text(zx_value s, zx_value a) {
  return cv_create("text", s, a);
}

static zx_value cv_find_item(zx_value self, zx_value id_or_tag) {
  zx_value items = zxv_get(self, zxv_string("_canvas_items"));
  for (size_t i = 0; i < (size_t)zxv_length(items); i++) {
    zx_value it = zxv_get(items, zxv_number((double)i));
    if (zxv_equal(zxv_get(it, zxv_string("id")), id_or_tag)) {
      return it;
    }
  }
  return zxv_undefined();
}

static zx_value cv_coords(zx_value self, zx_value args) {
  zx_value it = cv_find_item(self, zxv_get(args, zxv_number(0)));
  if (py_absent(it)) {
    return zxv_array();
  }
  if (zxv_length(args) <= 1) {
    return zxv_get(it, zxv_string("coords"));
  }
  zx_value nc = zxv_array();
  for (size_t i = 1; i < (size_t)zxv_length(args); i++) {
    zxv_set(nc, zxv_number((double)(i - 1)), zxv_get(args, zxv_number((double)i)));
  }
  zxv_set(it, zxv_string("coords"), nc);
  return zxv_undefined();
}

static zx_value cv_move(zx_value self, zx_value args) {
  zx_value it = cv_find_item(self, zxv_get(args, zxv_number(0)));
  if (py_absent(it)) {
    return zxv_undefined();
  }
  double dx = zxv_as_number(zxv_get(args, zxv_number(1)));
  double dy = zxv_as_number(zxv_get(args, zxv_number(2)));
  zx_value c = zxv_get(it, zxv_string("coords"));
  for (size_t i = 0; i + 1 < (size_t)zxv_length(c); i += 2) {
    zxv_set(c, zxv_number((double)i),
            zxv_number(zxv_as_number(zxv_get(c, zxv_number((double)i))) + dx));
    zxv_set(c, zxv_number((double)(i + 1)),
            zxv_number(zxv_as_number(zxv_get(c, zxv_number((double)(i + 1)))) + dy));
  }
  return zxv_undefined();
}

static zx_value cv_delete(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_canvas_items"));
  zx_value target = zxv_get(args, zxv_number(0));
  if (zxv_equal(target, zxv_string("all"))) {
    zxv_set(self, zxv_string("_canvas_items"), zxv_array());
    return zxv_undefined();
  }
  zx_value kept = zxv_array();
  size_t o = 0;
  for (size_t i = 0; i < (size_t)zxv_length(items); i++) {
    zx_value it = zxv_get(items, zxv_number((double)i));
    if (!zxv_equal(zxv_get(it, zxv_string("id")), target)) {
      zxv_set(kept, zxv_number((double)o++), it);
    }
  }
  zxv_set(self, zxv_string("_canvas_items"), kept);
  return zxv_undefined();
}

static zx_value cv_find_all(zx_value self, zx_value args) {
  (void)args;
  zx_value items = zxv_get(self, zxv_string("_canvas_items"));
  zx_value out = zxv_array();
  for (size_t i = 0; i < (size_t)zxv_length(items); i++) {
    zxv_set(out, zxv_number((double)i),
            zxv_get(zxv_get(items, zxv_number((double)i)), zxv_string("id")));
  }
  return py_tuple_from_array(out);
}

static zx_value cv_find_withtag(zx_value self, zx_value args) {
  zx_value tag = zxv_get(args, zxv_number(0));
  if (zxv_equal(tag, zxv_string("all"))) {
    return cv_find_all(self, args);
  }
  zx_value items = zxv_get(self, zxv_string("_canvas_items"));
  zx_value out = zxv_array();
  size_t o = 0;
  for (size_t i = 0; i < (size_t)zxv_length(items); i++) {
    zx_value it = zxv_get(items, zxv_number((double)i));
    zx_value tags = zxv_get(it, zxv_string("tags"));
    int matched = zxv_equal(zxv_get(it, zxv_string("id")), tag);
    for (size_t j = 0; !matched && j < (size_t)zxv_length(tags); j++) {
      if (zxv_equal(zxv_get(tags, zxv_number((double)j)), tag)) {
        matched = 1;
      }
    }
    if (matched) {
      zxv_set(out, zxv_number((double)o++), zxv_get(it, zxv_string("id")));
    }
  }
  return py_tuple_from_array(out);
}

static zx_value cv_type(zx_value self, zx_value args) {
  zx_value it = cv_find_item(self, zxv_get(args, zxv_number(0)));
  return py_absent(it) ? __zxv_empty_string() : zxv_get(it, zxv_string("type"));
}

static zx_value cv_itemconfig(zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value it = cv_find_item(self, zxv_get(args, zxv_number(0)));
  if (!py_absent(it)) {
    tk_merge_opts(zxv_get(it, zxv_string("opts")), kw);
  }
  return zxv_undefined();
}

static zx_value cv_itemcget(zx_value self, zx_value args) {
  zx_value it = cv_find_item(self, zxv_get(args, zxv_number(0)));
  if (py_absent(it)) {
    return __zxv_empty_string();
  }
  zx_value v = zxv_get(zxv_get(it, zxv_string("opts")), zxv_get(args, zxv_number(1)));
  return zxv_equal(v, zxv_undefined()) ? __zxv_empty_string() : v;
}

static zx_value cv_bbox(zx_value self, zx_value args) {
  zx_value items = zxv_get(self, zxv_string("_canvas_items"));
  zx_value filter =
      zxv_length(args) > 0 ? zxv_get(args, zxv_number(0)) : zxv_string("all");
  int any = 0;
  double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  for (size_t i = 0; i < (size_t)zxv_length(items); i++) {
    zx_value it = zxv_get(items, zxv_number((double)i));
    if (!zxv_equal(filter, zxv_string("all")) &&
        !zxv_equal(zxv_get(it, zxv_string("id")), filter)) {
      continue;
    }
    zx_value c = zxv_get(it, zxv_string("coords"));
    for (size_t j = 0; j + 1 < (size_t)zxv_length(c); j += 2) {
      double x = zxv_as_number(zxv_get(c, zxv_number((double)j)));
      double y = zxv_as_number(zxv_get(c, zxv_number((double)(j + 1))));
      if (!any) {
        x0 = x1 = x;
        y0 = y1 = y;
        any = 1;
      } else {
        if (x < x0) {
          x0 = x;
        }
        if (y < y0) {
          y0 = y;
        }
        if (x > x1) {
          x1 = x;
        }
        if (y > y1) {
          y1 = y;
        }
      }
    }
  }
  if (!any) {
    return zxv_null();
  }
  return py_tuple_from_array(
      zxv_list(zxv_number(x0), zxv_number(y0), zxv_number(x1), zxv_number(y1)));
}

static zx_value tk_canvas_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Canvas", args, zxv_undefined());
  zxv_set(w, zxv_string("_canvas_items"), zxv_array());
  zxv_set(w, zxv_string("_next_id"), zxv_number(1));
  zxv_set(w, zxv_string("create_line"), zxv_bind(cv_line, w));
  zxv_set(w, zxv_string("create_rectangle"), zxv_bind(cv_rect, w));
  zxv_set(w, zxv_string("create_oval"), zxv_bind(cv_oval, w));
  zxv_set(w, zxv_string("create_polygon"), zxv_bind(cv_poly, w));
  zxv_set(w, zxv_string("create_arc"), zxv_bind(cv_arc, w));
  zxv_set(w, zxv_string("create_text"), zxv_bind(cv_text, w));
  zxv_set(w, zxv_string("coords"), zxv_bind(cv_coords, w));
  zxv_set(w, zxv_string("move"), zxv_bind(cv_move, w));
  zxv_set(w, zxv_string("delete"), zxv_bind(cv_delete, w));
  zxv_set(w, zxv_string("find_all"), zxv_bind(cv_find_all, w));
  zxv_set(w, zxv_string("find_withtag"), zxv_bind(cv_find_withtag, w));
  zxv_set(w, zxv_string("type"), zxv_bind(cv_type, w));
  zxv_set(w, zxv_string("itemconfig"), zxv_bind(cv_itemconfig, w));
  zxv_set(w, zxv_string("itemconfigure"), zxv_bind(cv_itemconfig, w));
  zxv_set(w, zxv_string("itemcget"), zxv_bind(cv_itemcget, w));
  zxv_set(w, zxv_string("bbox"), zxv_bind(cv_bbox, w));
  return w;
}

/* ---- Menu & Simple Containers ---- */

static zx_value menu_add(zx_value kind, zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value opts = zxv_object();
  zxv_set(opts, zxv_string("_kind"), kind);
  tk_merge_opts(opts, kw);
  zx_value ent = zxv_get(self, zxv_string("_entries"));
  zxv_set(ent, zxv_number(zxv_length(ent)), opts);
  return zxv_undefined();
}

static zx_value menu_cmd(zx_value s, zx_value a) {
  return menu_add(zxv_string("command"), s, a);
}

static zx_value menu_sep(zx_value s, zx_value a) {
  return menu_add(zxv_string("separator"), s, a);
}

static zx_value menu_cas(zx_value s, zx_value a) {
  return menu_add(zxv_string("cascade"), s, a);
}

static zx_value menu_chk(zx_value s, zx_value a) {
  return menu_add(zxv_string("checkbutton"), s, a);
}

static zx_value menu_rad(zx_value s, zx_value a) {
  return menu_add(zxv_string("radiobutton"), s, a);
}

static zx_value menu_invoke(zx_value self, zx_value args) {
  size_t idx = (size_t)zxv_as_number(zxv_get(args, zxv_number(0)));
  zx_value ent =
      zxv_get(zxv_get(self, zxv_string("_entries")), zxv_number((double)idx));
  if (py_absent(ent)) {
    return zxv_undefined();
  }
  zx_value cmd = zxv_get(ent, zxv_string("command"));
  if (!py_absent(cmd) && zxv_equal(zxv_typeof(cmd), zxv_string("function"))) {
    return zxv_call0(cmd);
  }
  return zxv_undefined();
}

static zx_value tk_menu_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Menu", args, zxv_undefined());
  zxv_set(w, zxv_string("_entries"), zxv_array());
  zxv_set(w, zxv_string("add_command"), zxv_bind(menu_cmd, w));
  zxv_set(w, zxv_string("add_separator"), zxv_bind(menu_sep, w));
  zxv_set(w, zxv_string("add_cascade"), zxv_bind(menu_cas, w));
  zxv_set(w, zxv_string("add_checkbutton"), zxv_bind(menu_chk, w));
  zxv_set(w, zxv_string("add_radiobutton"), zxv_bind(menu_rad, w));
  zxv_set(w, zxv_string("invoke"), zxv_bind(menu_invoke, w));
  return w;
}

static zx_value tk_simple_ctor(zx_value cls, zx_value args) {
  char *name = py_cstr(cls, NULL);
  zx_value w = tk_make_widget(name, args, zxv_undefined());
  free(name);
  return w;
}

static void zx_module_init(void) {
  /* Constants matching CPython tkinter */
  zxv_export("TkVersion", zxv_number(8.6), "number");
  zxv_export("TclVersion", zxv_number(8.6), "number");
  zxv_export("N", zxv_string("n"), "string");
  zxv_export("S", zxv_string("s"), "string");
  zxv_export("E", zxv_string("e"), "string");
  zxv_export("W", zxv_string("w"), "string");
  zxv_export("NE", zxv_string("ne"), "string");
  zxv_export("NW", zxv_string("nw"), "string");
  zxv_export("SE", zxv_string("se"), "string");
  zxv_export("SW", zxv_string("sw"), "string");
  zxv_export("CENTER", zxv_string("center"), "string");
  zxv_export("NS", zxv_string("ns"), "string");
  zxv_export("EW", zxv_string("ew"), "string");
  zxv_export("NSEW", zxv_string("nsew"), "string");
  zxv_export("TOP", zxv_string("top"), "string");
  zxv_export("BOTTOM", zxv_string("bottom"), "string");
  zxv_export("LEFT", zxv_string("left"), "string");
  zxv_export("RIGHT", zxv_string("right"), "string");
  zxv_export("BOTH", zxv_string("both"), "string");
  zxv_export("NONE", zxv_string("none"), "string");
  zxv_export("X", zxv_string("x"), "string");
  zxv_export("Y", zxv_string("y"), "string");
  zxv_export("HORIZONTAL", zxv_string("horizontal"), "string");
  zxv_export("VERTICAL", zxv_string("vertical"), "string");
  zxv_export("NORMAL", zxv_string("normal"), "string");
  zxv_export("DISABLED", zxv_string("disabled"), "string");
  zxv_export("ACTIVE", zxv_string("active"), "string");
  zxv_export("END", zxv_string("end"), "string");
  zxv_export("INSERT", zxv_string("insert"), "string");
  zxv_export("CURRENT", zxv_string("current"), "string");
  zxv_export("ALL", zxv_string("all"), "string");
  zxv_export("WORD", zxv_string("word"), "string");
  zxv_export("CHAR", zxv_string("char"), "string");
  zxv_export("FLAT", zxv_string("flat"), "string");
  zxv_export("RAISED", zxv_string("raised"), "string");
  zxv_export("SUNKEN", zxv_string("sunken"), "string");
  zxv_export("GROOVE", zxv_string("groove"), "string");
  zxv_export("RIDGE", zxv_string("ridge"), "string");
  zxv_export("SOLID", zxv_string("solid"), "string");
  zxv_export("TRUE", zxv_boolean(1), "boolean");
  zxv_export("FALSE", zxv_boolean(0), "boolean");
  zxv_export("YES", zxv_boolean(1), "boolean");
  zxv_export("NO", zxv_boolean(0), "boolean");

  /* Variables */
  zxv_export("Variable", zxv_bind(tk_var_ctor, zxv_string("Variable")),
             "(...args: any[]) => any");
  zxv_export("StringVar", zxv_bind(tk_var_ctor, zxv_string("StringVar")),
             "(...args: any[]) => any");
  zxv_export("IntVar", zxv_bind(tk_var_ctor, zxv_string("IntVar")),
             "(...args: any[]) => any");
  zxv_export("DoubleVar", zxv_bind(tk_var_ctor, zxv_string("DoubleVar")),
             "(...args: any[]) => any");
  zxv_export("BooleanVar", zxv_bind(tk_var_ctor, zxv_string("BooleanVar")),
             "(...args: any[]) => any");

  /* Windows & Widgets */
  zxv_export("Tk", zxv_bind(tk_root_ctor, zxv_undefined()), "(...args: any[]) => any");
  zxv_export("Toplevel", zxv_bind(tk_toplevel_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Frame", zxv_bind(tk_simple_ctor, zxv_string("Frame")),
             "(...args: any[]) => any");
  zxv_export("Label", zxv_bind(tk_simple_ctor, zxv_string("Label")),
             "(...args: any[]) => any");
  zxv_export("LabelFrame", zxv_bind(tk_simple_ctor, zxv_string("LabelFrame")),
             "(...args: any[]) => any");
  zxv_export("PanedWindow", zxv_bind(tk_simple_ctor, zxv_string("PanedWindow")),
             "(...args: any[]) => any");
  zxv_export("Message", zxv_bind(tk_simple_ctor, zxv_string("Message")),
             "(...args: any[]) => any");
  zxv_export("Scrollbar", zxv_bind(tk_simple_ctor, zxv_string("Scrollbar")),
             "(...args: any[]) => any");
  zxv_export("Button", zxv_bind(tk_button_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Checkbutton", zxv_bind(tk_checkbutton_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Radiobutton", zxv_bind(tk_radiobutton_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Entry", zxv_bind(tk_entry_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Spinbox", zxv_bind(tk_spinbox_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Scale", zxv_bind(tk_scale_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Text", zxv_bind(tk_text_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Listbox", zxv_bind(tk_listbox_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Canvas", zxv_bind(tk_canvas_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Menu", zxv_bind(tk_menu_ctor, zxv_undefined()),
             "(...args: any[]) => any");
}
