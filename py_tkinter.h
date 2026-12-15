#ifndef ZIRAN_PY_TKINTER_H
#define ZIRAN_PY_TKINTER_H

#include "py_common.h"

/* Shared C99 tkinter runtime: Tk variables, widget base, options, geometry,
 * event bindings, timers, and Ziran UI Element serialization. */

static zx_value tk_split_opts(zx_value args, zx_value *kw_out) {
  size_t n = py_split_args(args, kw_out);
  if (py_absent(*kw_out) && n > 0) {
    zx_value last = zxv_get(args, zxv_number((double)(n - 1)));
    if (!py_absent(last) && !zxv_is_string(last) && !zxv_is_array(last) &&
        !zxv_truth(zxv_get(last, zxv_string("_tk_widget"))) &&
        !zxv_truth(zxv_get(last, zxv_string("_tk_var"))) &&
        zxv_equal(zxv_typeof(last), zxv_string("object"))) {
      *kw_out = last;
      n--;
    }
  }
  return zxv_number((double)n);
}

static size_t tk_arg_count(zx_value args, zx_value *kw_out) {
  return (size_t)zxv_as_number(tk_split_opts(args, kw_out));
}

static zx_value tk_get_opt(zx_value w, const char *key, zx_value fallback) {
  zx_value opts = zxv_get(w, zxv_string("_opts"));
  if (py_absent(opts)) {
    return fallback;
  }
  zx_value v = zxv_get(opts, zxv_string(key));
  if (zxv_equal(v, zxv_undefined())) {
    return fallback;
  }
  return v;
}

static void tk_merge_opts(zx_value dst, zx_value kw) {
  if (py_absent(kw)) {
    return;
  }
  zx_value keys = zxv_keys(kw);
  for (size_t i = 0; i < (size_t)zxv_length(keys); i++) {
    zx_value k = zxv_get(keys, zxv_number((double)i));
    zxv_set(dst, k, zxv_get(kw, k));
  }
}

/* ---- Tk Variables (Variable, StringVar, IntVar, DoubleVar, BooleanVar) ---- */

static long tk_var_seq = 0;

static zx_value tk_coerce_var(const char *kind, zx_value val) {
  if (strcmp(kind, "IntVar") == 0) {
    if (zxv_is_string(val)) {
      char *s = py_cstr(val, NULL);
      long v = strtol(s, NULL, 10);
      free(s);
      return zxv_number((double)v);
    }
    if (zxv_equal(val, zxv_boolean(1))) {
      return zxv_number(1);
    }
    if (zxv_equal(val, zxv_boolean(0))) {
      return zxv_number(0);
    }
    return zxv_number((double)(long long)zxv_as_number(val));
  }
  if (strcmp(kind, "DoubleVar") == 0) {
    if (zxv_is_string(val)) {
      char *s = py_cstr(val, NULL);
      double v = strtod(s, NULL);
      free(s);
      return zxv_number(v);
    }
    return zxv_number(zxv_as_number(val));
  }
  if (strcmp(kind, "BooleanVar") == 0) {
    if (zxv_is_string(val)) {
      char *s = py_cstr(val, NULL);
      int b = strcmp(s, "1") == 0 || strcmp(s, "true") == 0 || strcmp(s, "True") == 0 ||
              strcmp(s, "yes") == 0;
      free(s);
      return zxv_boolean(b);
    }
    return zxv_boolean(zxv_truth(val));
  }
  return py_absent(val) ? __zxv_empty_string() : zxv_to_string(val);
}

static zx_value var_get(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_val"));
}

static void var_fire_traces(zx_value self, const char *mode) {
  zx_value traces = zxv_get(self, zxv_string("_traces"));
  size_t len = (size_t)zxv_length(traces);
  zx_value vname = zxv_get(self, zxv_string("_name"));
  zx_value mval = zxv_string(mode);
  for (size_t i = 0; i < len; i++) {
    zx_value t = zxv_get(traces, zxv_number((double)i));
    if (py_absent(t)) {
      continue;
    }
    if (zxv_equal(zxv_get(t, zxv_string("mode")), mval)) {
      zxv_call3(zxv_get(t, zxv_string("cb")), vname, __zxv_empty_string(), mval);
    }
  }
}

static zx_value var_set(zx_value self, zx_value args) {
  zx_value raw = zxv_get(args, zxv_number(0));
  char *kind = py_cstr(zxv_get(self, zxv_string("_kind")), NULL);
  zx_value coerced = tk_coerce_var(kind, raw);
  free(kind);
  zxv_set(self, zxv_string("_val"), coerced);
  var_fire_traces(self, "write");
  return zxv_undefined();
}

static zx_value var_trace_add(zx_value self, zx_value args) {
  zx_value mode = zxv_get(args, zxv_number(0));
  zx_value cb = zxv_get(args, zxv_number(1));
  char buf[48];
  snprintf(buf, sizeof(buf), "trace_%ld", ++tk_var_seq);
  zx_value id = zxv_string(buf);
  zx_value traces = zxv_get(self, zxv_string("_traces"));
  zxv_set(traces, zxv_number(zxv_length(traces)),
          zxv_record("id", id, "mode", mode, "cb", cb));
  return id;
}

static zx_value var_trace_remove(zx_value self, zx_value args) {
  zx_value mode = zxv_get(args, zxv_number(0));
  zx_value cbname = zxv_get(args, zxv_number(1));
  zx_value traces = zxv_get(self, zxv_string("_traces"));
  zx_value kept = zxv_array();
  size_t o = 0;
  for (size_t i = 0; i < (size_t)zxv_length(traces); i++) {
    zx_value t = zxv_get(traces, zxv_number((double)i));
    if (zxv_equal(zxv_get(t, zxv_string("mode")), mode) &&
        zxv_equal(zxv_get(t, zxv_string("id")), cbname)) {
      continue;
    }
    zxv_set(kept, zxv_number((double)o++), t);
  }
  zxv_set(self, zxv_string("_traces"), kept);
  return zxv_undefined();
}

static zx_value var_str(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_name"));
}

static zx_value tk_var_ctor(zx_value kind_v, zx_value args) {
  char *kind = py_cstr(kind_v, NULL);
  zx_value kw;
  size_t n = tk_arg_count(args, &kw);
  zx_value master = py_arg(args, n, 0, kw, "master", zxv_null());
  zx_value init = py_arg(args, n, 1, kw, "value", zxv_undefined());
  zx_value name_opt = py_arg(args, n, 2, kw, "name", zxv_undefined());
  if (!py_absent(master) && !zxv_truth(zxv_get(master, zxv_string("_tk_widget"))) &&
      zxv_equal(init, zxv_undefined())) {
    /* Allow shorthand StringVar("initial") in TS/JS/Lua without master. */
    init = master;
    master = zxv_null();
  }
  zx_value def = strcmp(kind, "IntVar") == 0       ? zxv_number(0)
                 : strcmp(kind, "DoubleVar") == 0  ? zxv_number(0.0)
                 : strcmp(kind, "BooleanVar") == 0 ? zxv_boolean(0)
                                                   : __zxv_empty_string();
  zx_value val = zxv_equal(init, zxv_undefined()) ? def : tk_coerce_var(kind, init);
  zx_value name = name_opt;
  if (py_absent(name)) {
    char buf[48];
    snprintf(buf, sizeof(buf), "PY_VAR%ld", tk_var_seq++);
    name = zxv_string(buf);
  }
  zx_value obj = zxv_record("_tk_var", zxv_boolean(1), "_kind", kind_v, "_master",
                            master, "_name", name, "_val", val, "_traces", zxv_array());
  zxv_set(obj, zxv_string("get"), zxv_bind(var_get, obj));
  zxv_set(obj, zxv_string("set"), zxv_bind(var_set, obj));
  zxv_set(obj, zxv_string("trace_add"), zxv_bind(var_trace_add, obj));
  zxv_set(obj, zxv_string("trace_remove"), zxv_bind(var_trace_remove, obj));
  zxv_set(obj, zxv_string("__str__"), zxv_bind(var_str, obj));
  free(kind);
  return obj;
}

/* ---- Geometry & Layout ---- */

static void tk_estimate_req(zx_value w, int *rw, int *rh) {
  zx_value opts = zxv_get(w, zxv_string("_opts"));
  zx_value txt = zxv_get(opts, zxv_string("text"));
  size_t tlen = zxv_is_string(txt) ? (size_t)zxv_length(txt) : 0;
  char *cls = py_cstr(zxv_get(w, zxv_string("_wclass")), NULL);
  int cw = 80, ch = 28;
  if (strcmp(cls, "Tk") == 0 || strcmp(cls, "Toplevel") == 0) {
    cw = (int)zxv_as_number(zxv_get(w, zxv_string("_geo_w")));
    ch = (int)zxv_as_number(zxv_get(w, zxv_string("_geo_h")));
    if (cw <= 0) {
      cw = 200;
    }
    if (ch <= 0) {
      ch = 200;
    }
  } else if (strcmp(cls, "Canvas") == 0) {
    zx_value wv = zxv_get(opts, zxv_string("width"));
    zx_value hv = zxv_get(opts, zxv_string("height"));
    cw = zxv_is_number(wv) ? (int)zxv_as_number(wv) : 378;
    ch = zxv_is_number(hv) ? (int)zxv_as_number(hv) : 268;
  } else if (strcmp(cls, "Frame") == 0 || strcmp(cls, "TFrame") == 0 ||
             strcmp(cls, "LabelFrame") == 0 || strcmp(cls, "TLabelframe") == 0 ||
             strcmp(cls, "Notebook") == 0) {
    zx_value wv = zxv_get(opts, zxv_string("width"));
    zx_value hv = zxv_get(opts, zxv_string("height"));
    cw = zxv_is_number(wv) ? (int)zxv_as_number(wv) : 120;
    ch = zxv_is_number(hv) ? (int)zxv_as_number(hv) : 60;
  } else {
    zx_value wv = zxv_get(opts, zxv_string("width"));
    zx_value hv = zxv_get(opts, zxv_string("height"));
    if (tlen > 0) {
      cw = (int)(tlen * 8 + 16);
    }
    if (zxv_is_number(wv) && zxv_as_number(wv) > 0) {
      cw = (int)(zxv_as_number(wv) * 8 + 8);
    }
    if (zxv_is_number(hv) && zxv_as_number(hv) > 0) {
      ch = (int)(zxv_as_number(hv) * 20);
    }
  }
  free(cls);
  *rw = cw;
  *rh = ch;
}

static void tk_layout_tree(zx_value w, int ax, int ay, int aw, int ah) {
  zxv_set(w, zxv_string("_x"), zxv_number(ax));
  zxv_set(w, zxv_string("_y"), zxv_number(ay));
  zxv_set(w, zxv_string("_w"), zxv_number(aw));
  zxv_set(w, zxv_string("_h"), zxv_number(ah));
  int rw = 0, rh = 0;
  tk_estimate_req(w, &rw, &rh);
  zxv_set(w, zxv_string("_rw"), zxv_number(rw));
  zxv_set(w, zxv_string("_rh"), zxv_number(rh));

  zx_value children = zxv_get(w, zxv_string("_children"));
  size_t clen = (size_t)zxv_length(children);
  int cx = 0, cy = 0, rx = aw, ry = ah;
  int row_y[32], col_x[32];
  for (int i = 0; i < 32; i++) {
    row_y[i] = i * 32;
    col_x[i] = i * 100;
  }
  for (size_t i = 0; i < clen; i++) {
    zx_value c = zxv_get(children, zxv_number((double)i));
    if (!zxv_truth(zxv_get(c, zxv_string("_exists")))) {
      continue;
    }
    zx_value mgr = zxv_get(c, zxv_string("_mgr"));
    if (zxv_equal(mgr, zxv_string("none"))) {
      continue;
    }
    int crw = 0, crh = 0;
    tk_estimate_req(c, &crw, &crh);
    zx_value lo = zxv_get(c, zxv_string("_lopts"));
    if (zxv_equal(mgr, zxv_string("pack"))) {
      zx_value side = zxv_get(lo, zxv_string("side"));
      zx_value fill = zxv_get(lo, zxv_string("fill"));
      int px = zxv_is_number(zxv_get(lo, zxv_string("padx")))
                   ? (int)zxv_as_number(zxv_get(lo, zxv_string("padx")))
                   : 0;
      int py = zxv_is_number(zxv_get(lo, zxv_string("pady")))
                   ? (int)zxv_as_number(zxv_get(lo, zxv_string("pady")))
                   : 0;
      int fw = (zxv_equal(fill, zxv_string("x")) || zxv_equal(fill, zxv_string("both")))
                   ? (rx - 2 * px)
                   : crw;
      int fh = (zxv_equal(fill, zxv_string("y")) || zxv_equal(fill, zxv_string("both")))
                   ? (ry - 2 * py)
                   : crh;
      if (fw < crw) {
        fw = crw;
      }
      if (fh < crh) {
        fh = crh;
      }
      int wx = cx + px, wy = cy + py;
      if (zxv_equal(side, zxv_string("left"))) {
        cx += fw + 2 * px;
        rx -= fw + 2 * px;
      } else if (zxv_equal(side, zxv_string("right"))) {
        rx -= fw + 2 * px;
        wx = cx + rx + px;
      } else if (zxv_equal(side, zxv_string("bottom"))) {
        ry -= fh + 2 * py;
        wy = cy + ry + py;
      } else {
        wx = cx + (rx - fw) / 2;
        if (wx < cx + px) {
          wx = cx + px;
        }
        cy += fh + 2 * py;
        ry -= fh + 2 * py;
      }
      tk_layout_tree(c, wx, wy, fw, fh);
    } else if (zxv_equal(mgr, zxv_string("grid"))) {
      int r = zxv_is_number(zxv_get(lo, zxv_string("row")))
                  ? (int)zxv_as_number(zxv_get(lo, zxv_string("row")))
                  : 0;
      int col = zxv_is_number(zxv_get(lo, zxv_string("column")))
                    ? (int)zxv_as_number(zxv_get(lo, zxv_string("column")))
                    : 0;
      if (r < 0) {
        r = 0;
      }
      if (r > 31) {
        r = 31;
      }
      if (col < 0) {
        col = 0;
      }
      if (col > 31) {
        col = 31;
      }
      tk_layout_tree(c, col_x[col], row_y[r], crw, crh);
    } else if (zxv_equal(mgr, zxv_string("place"))) {
      int px = zxv_is_number(zxv_get(lo, zxv_string("x")))
                   ? (int)zxv_as_number(zxv_get(lo, zxv_string("x")))
                   : 0;
      int py = zxv_is_number(zxv_get(lo, zxv_string("y")))
                   ? (int)zxv_as_number(zxv_get(lo, zxv_string("y")))
                   : 0;
      int pw = zxv_is_number(zxv_get(lo, zxv_string("width")))
                   ? (int)zxv_as_number(zxv_get(lo, zxv_string("width")))
                   : crw;
      int ph = zxv_is_number(zxv_get(lo, zxv_string("height")))
                   ? (int)zxv_as_number(zxv_get(lo, zxv_string("height")))
                   : crh;
      tk_layout_tree(c, px, py, pw, ph);
    }
  }
}

/* ---- Shared Widget Methods ---- */

static zx_value tk_cget(zx_value self, zx_value args) {
  zx_value key = zxv_get(args, zxv_number(0));
  if (zxv_equal(key, zxv_string("text"))) {
    zx_value tv = tk_get_opt(self, "textvariable", zxv_undefined());
    if (!py_absent(tv) && zxv_truth(zxv_get(tv, zxv_string("_tk_var")))) {
      return zxv_get(tv, zxv_string("_val"));
    }
  }
  zx_value v = zxv_get(zxv_get(self, zxv_string("_opts")), key);
  return zxv_equal(v, zxv_undefined()) ? __zxv_empty_string() : v;
}

static zx_value tk_configure(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = tk_arg_count(args, &kw);
  zx_value opts = zxv_get(self, zxv_string("_opts"));
  if (n == 0 && py_absent(kw)) {
    return opts;
  }
  if (n == 1 && zxv_is_string(zxv_get(args, zxv_number(0))) && py_absent(kw)) {
    zx_value k = zxv_get(args, zxv_number(0));
    zx_value cur = tk_cget(self, zxv_list(k));
    return py_tuple_from_array(zxv_list(k, k, k, __zxv_empty_string(), cur));
  }
  tk_merge_opts(opts, kw);
  zx_value tv =
      py_absent(kw) ? zxv_undefined() : zxv_get(kw, zxv_string("textvariable"));
  if (!py_absent(tv) && zxv_truth(zxv_get(tv, zxv_string("_tk_var")))) {
    zxv_set(opts, zxv_string("text"), zxv_get(tv, zxv_string("_val")));
  }
  zx_value txt = py_absent(kw) ? zxv_undefined() : zxv_get(kw, zxv_string("text"));
  if (!zxv_equal(txt, zxv_undefined())) {
    zx_value cur_tv = tk_get_opt(self, "textvariable", zxv_undefined());
    if (!py_absent(cur_tv) && zxv_truth(zxv_get(cur_tv, zxv_string("_tk_var")))) {
      zxv_method1(cur_tv, "set", txt);
    }
  }
  return zxv_undefined();
}

static zx_value tk_keys(zx_value self, zx_value args) {
  (void)args;
  return zxv_keys(zxv_get(self, zxv_string("_opts")));
}

static zx_value tk_getitem(zx_value self, zx_value args) {
  return tk_cget(self, args);
}

static zx_value tk_setitem(zx_value self, zx_value args) {
  zx_value kw = zxv_object();
  zxv_set(kw, zxv_get(args, zxv_number(0)), zxv_get(args, zxv_number(1)));
  return tk_configure(self, zxv_list(zxv_record("$keywords", kw)));
}

static zx_value tk_mgr_configure(zx_value self, zx_value args, const char *mgr) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zxv_set(self, zxv_string("_mgr"), zxv_string(mgr));
  tk_merge_opts(zxv_get(self, zxv_string("_lopts")), kw);
  return zxv_undefined();
}

static zx_value tk_pack(zx_value self, zx_value args) {
  return tk_mgr_configure(self, args, "pack");
}

static zx_value tk_grid(zx_value self, zx_value args) {
  return tk_mgr_configure(self, args, "grid");
}

static zx_value tk_place(zx_value self, zx_value args) {
  return tk_mgr_configure(self, args, "place");
}

static zx_value tk_forget(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_mgr"), zxv_string("none"));
  return zxv_undefined();
}

static zx_value tk_pack_info(zx_value self, zx_value args) {
  (void)args;
  return zxv_get(self, zxv_string("_lopts"));
}

static zx_value tk_slaves(zx_value self, zx_value mgr_name, const char *target) {
  (void)mgr_name;
  zx_value ch = zxv_get(self, zxv_string("_children"));
  zx_value out = zxv_array();
  size_t o = 0;
  for (size_t i = 0; i < (size_t)zxv_length(ch); i++) {
    zx_value c = zxv_get(ch, zxv_number((double)i));
    if (zxv_truth(zxv_get(c, zxv_string("_exists"))) &&
        zxv_equal(zxv_get(c, zxv_string("_mgr")), zxv_string(target))) {
      zxv_set(out, zxv_number((double)o++), c);
    }
  }
  return out;
}

static zx_value tk_pack_slaves(zx_value self, zx_value a) {
  return tk_slaves(self, a, "pack");
}

static zx_value tk_grid_slaves(zx_value self, zx_value a) {
  return tk_slaves(self, a, "grid");
}

static zx_value tk_place_slaves(zx_value self, zx_value a) {
  return tk_slaves(self, a, "place");
}

static zx_value tk_grid_config_axis(zx_value self, zx_value args) {
  (void)self;
  (void)args;
  return zxv_undefined();
}

static zx_value tk_grid_size(zx_value self, zx_value args) {
  (void)args;
  zx_value ch = zxv_get(self, zxv_string("_children"));
  int max_r = -1, max_c = -1;
  for (size_t i = 0; i < (size_t)zxv_length(ch); i++) {
    zx_value c = zxv_get(ch, zxv_number((double)i));
    if (!zxv_equal(zxv_get(c, zxv_string("_mgr")), zxv_string("grid"))) {
      continue;
    }
    zx_value lo = zxv_get(c, zxv_string("_lopts"));
    int r = (int)zxv_as_number(zxv_get(lo, zxv_string("row")));
    int col = (int)zxv_as_number(zxv_get(lo, zxv_string("column")));
    if (r > max_r) {
      max_r = r;
    }
    if (col > max_c) {
      max_c = col;
    }
  }
  return py_tuple_from_array(zxv_list(zxv_number(max_c + 1), zxv_number(max_r + 1)));
}

static zx_value tk_bind_evt(zx_value self, zx_value args) {
  zx_value seq = zxv_get(args, zxv_number(0));
  zx_value fn = zxv_get(args, zxv_number(1));
  zx_value b = zxv_get(self, zxv_string("_bindings"));
  zxv_set(b, seq, fn);
  return zxv_concat(zxv_string("cb_"), seq);
}

static zx_value tk_unbind_evt(zx_value self, zx_value args) {
  zx_value seq = zxv_get(args, zxv_number(0));
  zxv_set(zxv_get(self, zxv_string("_bindings")), seq, zxv_undefined());
  return zxv_undefined();
}

static zx_value tk_event_generate(zx_value self, zx_value args) {
  zx_value seq = zxv_get(args, zxv_number(0));
  zx_value b = zxv_get(self, zxv_string("_bindings"));
  zx_value fn = zxv_get(b, seq);
  if (!py_absent(fn) && zxv_equal(zxv_typeof(fn), zxv_string("function"))) {
    zx_value evt =
        zxv_record("widget", self, "type", seq, "keysym", __zxv_empty_string(), "char",
                   __zxv_empty_string(), "x", zxv_number(0), "y", zxv_number(0));
    zxv_call1(fn, evt);
  }
  return zxv_undefined();
}

static long tk_after_seq = 0;

static zx_value tk_after(zx_value self, zx_value args) {
  size_t len = (size_t)zxv_length(args);
  zx_value fn = len > 1 ? zxv_get(args, zxv_number(1)) : zxv_undefined();
  char buf[32];
  snprintf(buf, sizeof(buf), "after#%ld", ++tk_after_seq);
  zx_value id = zxv_string(buf);
  if (!py_absent(fn) && zxv_equal(zxv_typeof(fn), zxv_string("function"))) {
    zx_value call_args = zxv_array();
    for (size_t i = 2; i < len; i++) {
      zxv_set(call_args, zxv_number((double)(i - 2)),
              zxv_get(args, zxv_number((double)i)));
    }
    zx_value afters = zxv_get(self, zxv_string("_afters"));
    zxv_set(
        afters, zxv_number(zxv_length(afters)),
        zxv_record("id", id, "fn", fn, "args", call_args, "cancelled", zxv_boolean(0)));
  }
  return id;
}

static zx_value tk_after_idle(zx_value self, zx_value args) {
  zx_value full = zxv_array();
  zxv_set(full, zxv_number(0), zxv_number(0));
  for (size_t i = 0; i < (size_t)zxv_length(args); i++) {
    zxv_set(full, zxv_number((double)(i + 1)), zxv_get(args, zxv_number((double)i)));
  }
  return tk_after(self, full);
}

static zx_value tk_after_cancel(zx_value self, zx_value args) {
  zx_value id = zxv_get(args, zxv_number(0));
  zx_value afters = zxv_get(self, zxv_string("_afters"));
  for (size_t i = 0; i < (size_t)zxv_length(afters); i++) {
    zx_value item = zxv_get(afters, zxv_number((double)i));
    if (zxv_equal(zxv_get(item, zxv_string("id")), id)) {
      zxv_set(item, zxv_string("cancelled"), zxv_boolean(1));
    }
  }
  return zxv_undefined();
}

static void tk_flush_afters(zx_value w) {
  zx_value afters = zxv_get(w, zxv_string("_afters"));
  size_t len = (size_t)zxv_length(afters);
  if (len > 0) {
    zxv_set(w, zxv_string("_afters"), zxv_array());
    for (size_t i = 0; i < len; i++) {
      zx_value item = zxv_get(afters, zxv_number((double)i));
      if (!zxv_truth(zxv_get(item, zxv_string("cancelled")))) {
        zxv_call(zxv_get(item, zxv_string("fn")), zxv_get(item, zxv_string("args")));
      }
    }
  }
  zx_value ch = zxv_get(w, zxv_string("_children"));
  for (size_t i = 0; i < (size_t)zxv_length(ch); i++) {
    tk_flush_afters(zxv_get(ch, zxv_number((double)i)));
  }
}

static zx_value tk_root_of(zx_value w) {
  zx_value cur = w;
  for (int guard = 0; guard < 64; guard++) {
    zx_value p = zxv_get(cur, zxv_string("_master"));
    if (py_absent(p)) {
      break;
    }
    cur = p;
  }
  return cur;
}

static zx_value tk_update_idletasks(zx_value self, zx_value args) {
  (void)args;
  zx_value root = tk_root_of(self);
  int rw = (int)zxv_as_number(zxv_get(root, zxv_string("_geo_w")));
  int rh = (int)zxv_as_number(zxv_get(root, zxv_string("_geo_h")));
  tk_layout_tree(root, 0, 0, rw > 0 ? rw : 200, rh > 0 ? rh : 200);
  return zxv_undefined();
}

static zx_value tk_update(zx_value self, zx_value args) {
  tk_flush_afters(tk_root_of(self));
  return tk_update_idletasks(self, args);
}

static zx_value tk_destroy(zx_value self, zx_value args) {
  (void)args;
  zxv_set(self, zxv_string("_exists"), zxv_boolean(0));
  zx_value ch = zxv_get(self, zxv_string("_children"));
  for (size_t i = 0; i < (size_t)zxv_length(ch); i++) {
    tk_destroy(zxv_get(ch, zxv_number((double)i)), args);
  }
  return zxv_undefined();
}

static zx_value tk_winfo_num(zx_value key, zx_value self) {
  return zxv_get(self, key);
}

static zx_value tk_winfo_w(zx_value s, zx_value a) {
  (void)a;
  return tk_winfo_num(zxv_string("_w"), s);
}

static zx_value tk_winfo_h(zx_value s, zx_value a) {
  (void)a;
  return tk_winfo_num(zxv_string("_h"), s);
}

static zx_value tk_winfo_rw(zx_value s, zx_value a) {
  (void)a;
  return tk_winfo_num(zxv_string("_rw"), s);
}

static zx_value tk_winfo_rh(zx_value s, zx_value a) {
  (void)a;
  return tk_winfo_num(zxv_string("_rh"), s);
}

static zx_value tk_winfo_x(zx_value s, zx_value a) {
  (void)a;
  return tk_winfo_num(zxv_string("_x"), s);
}

static zx_value tk_winfo_y(zx_value s, zx_value a) {
  (void)a;
  return tk_winfo_num(zxv_string("_y"), s);
}

static zx_value tk_winfo_cls(zx_value s, zx_value a) {
  (void)a;
  return zxv_get(s, zxv_string("_wclass"));
}

static zx_value tk_winfo_name(zx_value s, zx_value a) {
  (void)a;
  return zxv_get(s, zxv_string("_short_name"));
}

static zx_value tk_winfo_exists(zx_value s, zx_value a) {
  (void)a;
  return zxv_number(zxv_truth(zxv_get(s, zxv_string("_exists"))) ? 1 : 0);
}

static zx_value tk_winfo_ismapped(zx_value s, zx_value a) {
  (void)a;
  return zxv_number(
      !zxv_equal(zxv_get(s, zxv_string("_mgr")), zxv_string("none")) ||
              zxv_equal(zxv_get(s, zxv_string("_wclass")), zxv_string("Tk"))
          ? 1
          : 0);
}

static zx_value tk_winfo_manager(zx_value s, zx_value a) {
  (void)a;
  zx_value m = zxv_get(s, zxv_string("_mgr"));
  return zxv_equal(m, zxv_string("none")) ? __zxv_empty_string() : m;
}

static zx_value tk_winfo_children(zx_value s, zx_value a) {
  (void)a;
  zx_value ch = zxv_get(s, zxv_string("_children"));
  zx_value out = zxv_array();
  size_t o = 0;
  for (size_t i = 0; i < (size_t)zxv_length(ch); i++) {
    zx_value c = zxv_get(ch, zxv_number((double)i));
    if (zxv_truth(zxv_get(c, zxv_string("_exists")))) {
      zxv_set(out, zxv_number((double)o++), c);
    }
  }
  return out;
}

static zx_value tk_winfo_parent(zx_value s, zx_value a) {
  (void)a;
  zx_value m = zxv_get(s, zxv_string("_master"));
  return py_absent(m) ? __zxv_empty_string() : zxv_get(m, zxv_string("_name"));
}

static zx_value tk_winfo_toplevel(zx_value s, zx_value a) {
  (void)a;
  return tk_root_of(s);
}

static zx_value tk_focus(zx_value s, zx_value a) {
  (void)a;
  return s;
}

static zx_value tk_str(zx_value s, zx_value a) {
  (void)a;
  return zxv_get(s, zxv_string("_name"));
}

/* Serialize any tkinter widget hierarchy into Ziran UI Elements (<window>, <div>,
 * <button>, ...). */
static zx_value tk_to_element(zx_value w, zx_value args) {
  (void)args;
  char *cls = py_cstr(zxv_get(w, zxv_string("_wclass")), NULL);
  zx_value ch_in = zxv_get(w, zxv_string("_children"));
  zx_value ch_out = zxv_array();
  size_t o = 0;
  for (size_t i = 0; i < (size_t)zxv_length(ch_in); i++) {
    zx_value c = zxv_get(ch_in, zxv_number((double)i));
    if (zxv_truth(zxv_get(c, zxv_string("_exists")))) {
      zxv_set(ch_out, zxv_number((double)o++), tk_to_element(c, args));
    }
  }
  zx_value props = zxv_object();
  const char *tag = "div";
  if (strcmp(cls, "Tk") == 0 || strcmp(cls, "Toplevel") == 0) {
    tag = "window";
    zxv_set(props, zxv_string("title"), zxv_get(w, zxv_string("_title")));
    zxv_set(props, zxv_string("w"), zxv_get(w, zxv_string("_geo_w")));
    zxv_set(props, zxv_string("h"), zxv_get(w, zxv_string("_geo_h")));
  } else if (strcmp(cls, "Button") == 0 || strcmp(cls, "TButton") == 0) {
    tag = "button";
    zxv_set(ch_out, zxv_number(0), tk_cget(w, zxv_list(zxv_string("text"))));
    zx_value cmd = tk_get_opt(w, "command", zxv_undefined());
    if (!py_absent(cmd)) {
      zxv_set(props, zxv_string("onClick"), cmd);
    }
  } else if (strcmp(cls, "Label") == 0 || strcmp(cls, "TLabel") == 0 ||
             strcmp(cls, "Message") == 0) {
    tag = "span";
    zxv_set(ch_out, zxv_number(0), tk_cget(w, zxv_list(zxv_string("text"))));
  } else if (strcmp(cls, "Entry") == 0 || strcmp(cls, "TEntry") == 0 ||
             strcmp(cls, "TCombobox") == 0) {
    tag = "input";
    zxv_set(props, zxv_string("value"), zxv_get(w, zxv_string("_entry_val")));
  } else if (strcmp(cls, "Text") == 0) {
    tag = "textarea";
    zxv_set(ch_out, zxv_number(0), zxv_get(w, zxv_string("_text_buf")));
  } else if (strcmp(cls, "TProgressbar") == 0) {
    tag = "progress";
    zxv_set(props, zxv_string("value"), zxv_get(w, zxv_string("_prog_val")));
    zxv_set(props, zxv_string("max"), tk_get_opt(w, "maximum", zxv_number(100)));
  }
  free(cls);
  return zxv_record("tag", zxv_string(tag), "props", props, "children", ch_out);
}

static long tk_widget_seq = 0;

static zx_value tk_make_widget(const char *wclass, zx_value args,
                               zx_value extra_defaults) {
  zx_value kw;
  size_t n = tk_arg_count(args, &kw);
  zx_value master = (n > 0) ? zxv_get(args, zxv_number(0)) : zxv_null();
  int is_root = strcmp(wclass, "Tk") == 0;
  if (is_root) {
    master = zxv_null();
  }

  char short_buf[48];
  const char *p = wclass;
  char lower_cls[48];
  size_t li = 0;
  for (; *p && li + 1 < sizeof(lower_cls); p++) {
    lower_cls[li++] = (*p >= 'A' && *p <= 'Z') ? (char)(*p + 32) : *p;
  }
  lower_cls[li] = 0;
  snprintf(short_buf, sizeof(short_buf), "!%s%ld", lower_cls, ++tk_widget_seq);
  zx_value short_name = is_root ? zxv_string(".") : zxv_string(short_buf);
  zx_value path_name;
  if (is_root) {
    path_name = zxv_string(".");
  } else if (py_absent(master) ||
             zxv_equal(zxv_get(master, zxv_string("_name")), zxv_string("."))) {
    path_name = zxv_concat(zxv_string("."), short_name);
  } else {
    path_name = zxv_concat(zxv_get(master, zxv_string("_name")),
                           zxv_concat(zxv_string("."), short_name));
  }

  zx_value opts = zxv_object();
  if (!py_absent(extra_defaults)) {
    tk_merge_opts(opts, extra_defaults);
  }
  tk_merge_opts(opts, kw);

  zx_value w = zxv_object();
  zxv_set(w, zxv_string("_tk_widget"), zxv_boolean(1));
  zxv_set(w, zxv_string("_wclass"), zxv_string(wclass));
  zxv_set(w, zxv_string("_name"), path_name);
  zxv_set(w, zxv_string("_short_name"), short_name);
  zxv_set(w, zxv_string("_master"), master);
  zxv_set(w, zxv_string("_children"), zxv_array());
  zxv_set(w, zxv_string("_opts"), opts);
  zxv_set(w, zxv_string("_mgr"), zxv_string(is_root ? "wm" : "none"));
  zxv_set(w, zxv_string("_lopts"), zxv_object());
  zxv_set(w, zxv_string("_bindings"), zxv_object());
  zxv_set(w, zxv_string("_afters"), zxv_array());
  zxv_set(w, zxv_string("_exists"), zxv_boolean(1));
  zxv_set(w, zxv_string("_title"), zxv_string("tk"));
  zxv_set(w, zxv_string("_geo_w"), zxv_number(200));
  zxv_set(w, zxv_string("_geo_h"), zxv_number(200));
  zxv_set(w, zxv_string("_x"), zxv_number(0));
  zxv_set(w, zxv_string("_y"), zxv_number(0));
  zxv_set(w, zxv_string("_w"), zxv_number(is_root ? 200 : 1));
  zxv_set(w, zxv_string("_h"), zxv_number(is_root ? 200 : 1));
  zxv_set(w, zxv_string("_rw"), zxv_number(is_root ? 200 : 1));
  zxv_set(w, zxv_string("_rh"), zxv_number(is_root ? 200 : 1));

  if (!py_absent(master) && zxv_truth(zxv_get(master, zxv_string("_tk_widget")))) {
    zx_value mc = zxv_get(master, zxv_string("_children"));
    zxv_set(mc, zxv_number(zxv_length(mc)), w);
  }

  zxv_set(w, zxv_string("cget"), zxv_bind(tk_cget, w));
  zxv_set(w, zxv_string("configure"), zxv_bind(tk_configure, w));
  zxv_set(w, zxv_string("config"), zxv_bind(tk_configure, w));
  zxv_set(w, zxv_string("keys"), zxv_bind(tk_keys, w));
  zxv_set(w, zxv_string("__getitem__"), zxv_bind(tk_getitem, w));
  zxv_set(w, zxv_string("__setitem__"), zxv_bind(tk_setitem, w));
  zxv_set(w, zxv_string("__str__"), zxv_bind(tk_str, w));
  zxv_set(w, zxv_string("pack"), zxv_bind(tk_pack, w));
  zxv_set(w, zxv_string("pack_configure"), zxv_bind(tk_pack, w));
  zxv_set(w, zxv_string("pack_forget"), zxv_bind(tk_forget, w));
  zxv_set(w, zxv_string("pack_info"), zxv_bind(tk_pack_info, w));
  zxv_set(w, zxv_string("pack_slaves"), zxv_bind(tk_pack_slaves, w));
  zxv_set(w, zxv_string("grid"), zxv_bind(tk_grid, w));
  zxv_set(w, zxv_string("grid_configure"), zxv_bind(tk_grid, w));
  zxv_set(w, zxv_string("grid_forget"), zxv_bind(tk_forget, w));
  zxv_set(w, zxv_string("grid_info"), zxv_bind(tk_pack_info, w));
  zxv_set(w, zxv_string("grid_slaves"), zxv_bind(tk_grid_slaves, w));
  zxv_set(w, zxv_string("grid_columnconfigure"), zxv_bind(tk_grid_config_axis, w));
  zxv_set(w, zxv_string("grid_rowconfigure"), zxv_bind(tk_grid_config_axis, w));
  zxv_set(w, zxv_string("columnconfigure"), zxv_bind(tk_grid_config_axis, w));
  zxv_set(w, zxv_string("rowconfigure"), zxv_bind(tk_grid_config_axis, w));
  zxv_set(w, zxv_string("grid_size"), zxv_bind(tk_grid_size, w));
  zxv_set(w, zxv_string("place"), zxv_bind(tk_place, w));
  zxv_set(w, zxv_string("place_configure"), zxv_bind(tk_place, w));
  zxv_set(w, zxv_string("place_forget"), zxv_bind(tk_forget, w));
  zxv_set(w, zxv_string("place_info"), zxv_bind(tk_pack_info, w));
  zxv_set(w, zxv_string("place_slaves"), zxv_bind(tk_place_slaves, w));
  zxv_set(w, zxv_string("bind"), zxv_bind(tk_bind_evt, w));
  zxv_set(w, zxv_string("unbind"), zxv_bind(tk_unbind_evt, w));
  zxv_set(w, zxv_string("event_generate"), zxv_bind(tk_event_generate, w));
  zxv_set(w, zxv_string("after"), zxv_bind(tk_after, w));
  zxv_set(w, zxv_string("after_idle"), zxv_bind(tk_after_idle, w));
  zxv_set(w, zxv_string("after_cancel"), zxv_bind(tk_after_cancel, w));
  zxv_set(w, zxv_string("update"), zxv_bind(tk_update, w));
  zxv_set(w, zxv_string("update_idletasks"), zxv_bind(tk_update_idletasks, w));
  zxv_set(w, zxv_string("destroy"), zxv_bind(tk_destroy, w));
  zxv_set(w, zxv_string("focus_set"), zxv_bind(tk_focus, w));
  zxv_set(w, zxv_string("focus"), zxv_bind(tk_focus, w));
  zxv_set(w, zxv_string("winfo_width"), zxv_bind(tk_winfo_w, w));
  zxv_set(w, zxv_string("winfo_height"), zxv_bind(tk_winfo_h, w));
  zxv_set(w, zxv_string("winfo_reqwidth"), zxv_bind(tk_winfo_rw, w));
  zxv_set(w, zxv_string("winfo_reqheight"), zxv_bind(tk_winfo_rh, w));
  zxv_set(w, zxv_string("winfo_x"), zxv_bind(tk_winfo_x, w));
  zxv_set(w, zxv_string("winfo_y"), zxv_bind(tk_winfo_y, w));
  zxv_set(w, zxv_string("winfo_children"), zxv_bind(tk_winfo_children, w));
  zxv_set(w, zxv_string("winfo_parent"), zxv_bind(tk_winfo_parent, w));
  zxv_set(w, zxv_string("winfo_toplevel"), zxv_bind(tk_winfo_toplevel, w));
  zxv_set(w, zxv_string("winfo_exists"), zxv_bind(tk_winfo_exists, w));
  zxv_set(w, zxv_string("winfo_class"), zxv_bind(tk_winfo_cls, w));
  zxv_set(w, zxv_string("winfo_name"), zxv_bind(tk_winfo_name, w));
  zxv_set(w, zxv_string("winfo_ismapped"), zxv_bind(tk_winfo_ismapped, w));
  zxv_set(w, zxv_string("winfo_manager"), zxv_bind(tk_winfo_manager, w));
  zxv_set(w, zxv_string("to_element"), zxv_bind(tk_to_element, w));
  return w;
}

/* Sync textvariable helper shared by Entry / Spinbox / Combobox. */
static zx_value tk_entry_get_impl(zx_value self, zx_value args) {
  (void)args;
  zx_value tv = tk_get_opt(self, "textvariable", zxv_undefined());
  if (!py_absent(tv) && zxv_truth(zxv_get(tv, zxv_string("_tk_var")))) {
    return zxv_to_string(zxv_get(tv, zxv_string("_val")));
  }
  return zxv_get(self, zxv_string("_entry_val"));
}

static void tk_entry_set_raw(zx_value self, zx_value s) {
  zxv_set(self, zxv_string("_entry_val"), s);
  zx_value tv = tk_get_opt(self, "textvariable", zxv_undefined());
  if (!py_absent(tv) && zxv_truth(zxv_get(tv, zxv_string("_tk_var")))) {
    zxv_method1(tv, "set", s);
  }
}

static size_t tk_entry_idx(zx_value self, zx_value idx_v) {
  zx_value cur = tk_entry_get_impl(self, zxv_array());
  size_t len = (size_t)zxv_length(cur);
  if (zxv_is_number(idx_v)) {
    int p = (int)zxv_as_number(idx_v);
    return p < 0 ? 0 : (size_t)p > len ? len : (size_t)p;
  }
  char *s = py_cstr(idx_v, NULL);
  size_t res = len;
  if (strcmp(s, "insert") == 0) {
    res = (size_t)zxv_as_number(zxv_get(self, zxv_string("_icursor")));
  } else if (strcmp(s, "end") != 0) {
    res = (size_t)strtol(s, NULL, 10);
  }
  free(s);
  return res > len ? len : res;
}

static zx_value tk_entry_insert(zx_value self, zx_value args) {
  size_t pos = tk_entry_idx(self, zxv_get(args, zxv_number(0)));
  zx_value ins = zxv_to_string(zxv_get(args, zxv_number(1)));
  zx_value cur = tk_entry_get_impl(self, zxv_array());
  zx_value head = zxv_method2(cur, "slice", zxv_number(0), zxv_number((double)pos));
  zx_value tail = zxv_method1(cur, "slice", zxv_number((double)pos));
  tk_entry_set_raw(self, zxv_concat(head, zxv_concat(ins, tail)));
  return zxv_undefined();
}

static zx_value tk_entry_delete(zx_value self, zx_value args) {
  size_t p1 = tk_entry_idx(self, zxv_get(args, zxv_number(0)));
  size_t p2 =
      zxv_length(args) > 1 ? tk_entry_idx(self, zxv_get(args, zxv_number(1))) : p1 + 1;
  zx_value cur = tk_entry_get_impl(self, zxv_array());
  size_t len = (size_t)zxv_length(cur);
  if (p2 > len) {
    p2 = len;
  }
  if (p2 <= p1) {
    return zxv_undefined();
  }
  zx_value head = zxv_method2(cur, "slice", zxv_number(0), zxv_number((double)p1));
  zx_value tail = zxv_method1(cur, "slice", zxv_number((double)p2));
  tk_entry_set_raw(self, zxv_concat(head, tail));
  return zxv_undefined();
}

static zx_value tk_entry_icursor(zx_value self, zx_value args) {
  zxv_set(self, zxv_string("_icursor"),
          zxv_number((double)tk_entry_idx(self, zxv_get(args, zxv_number(0)))));
  return zxv_undefined();
}

static zx_value tk_entry_index(zx_value self, zx_value args) {
  return zxv_number((double)tk_entry_idx(self, zxv_get(args, zxv_number(0))));
}

static void tk_attach_entry_api(zx_value w) {
  zxv_set(w, zxv_string("_entry_val"), __zxv_empty_string());
  zxv_set(w, zxv_string("_icursor"), zxv_number(0));
  zxv_set(w, zxv_string("get"), zxv_bind(tk_entry_get_impl, w));
  zxv_set(w, zxv_string("insert"), zxv_bind(tk_entry_insert, w));
  zxv_set(w, zxv_string("delete"), zxv_bind(tk_entry_delete, w));
  zxv_set(w, zxv_string("icursor"), zxv_bind(tk_entry_icursor, w));
  zxv_set(w, zxv_string("index"), zxv_bind(tk_entry_index, w));
}

#endif
