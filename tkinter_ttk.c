#include "py_tkinter.h"

/* Pure C99 tkinter.ttk themed widgets & Style implementation. */

static zx_value ttk_invoke(zx_value self, zx_value args) {
  (void)args;
  zx_value cmd = tk_get_opt(self, "command", zxv_undefined());
  if (!py_absent(cmd) && zxv_equal(zxv_typeof(cmd), zxv_string("function"))) {
    return zxv_call0(cmd);
  }
  return zxv_undefined();
}

static zx_value ttk_combo_set(zx_value self, zx_value args) {
  zx_value v = zxv_to_string(zxv_get(args, zxv_number(0)));
  tk_entry_set_raw(self, v);
  return zxv_undefined();
}

static zx_value ttk_combo_current(zx_value self, zx_value args) {
  zx_value vals = tk_get_opt(self, "values", zxv_array());
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    size_t idx = (size_t)zxv_as_number(zxv_get(args, zxv_number(0)));
    if (idx < (size_t)zxv_length(vals)) {
      tk_entry_set_raw(self, zxv_to_string(zxv_get(vals, zxv_number((double)idx))));
    }
    return zxv_undefined();
  }
  zx_value cur = tk_entry_get_impl(self, zxv_array());
  for (size_t i = 0; i < (size_t)zxv_length(vals); i++) {
    if (zxv_equal(zxv_to_string(zxv_get(vals, zxv_number((double)i))), cur)) {
      return zxv_number((double)i);
    }
  }
  return zxv_number(-1);
}

static zx_value ttk_combobox_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("TCombobox", args, zxv_undefined());
  tk_attach_entry_api(w);
  zxv_set(w, zxv_string("set"), zxv_bind(ttk_combo_set, w));
  zxv_set(w, zxv_string("current"), zxv_bind(ttk_combo_current, w));
  return w;
}

static zx_value ttk_pb_step(zx_value self, zx_value args) {
  double amt = zxv_length(args) > 0 ? zxv_as_number(zxv_get(args, zxv_number(0))) : 1.0;
  double maxv = zxv_as_number(tk_get_opt(self, "maximum", zxv_number(100)));
  double cur = zxv_as_number(zxv_get(self, zxv_string("_prog_val"))) + amt;
  if (maxv > 0 && cur >= maxv) {
    cur = fmod(cur, maxv);
  }
  zxv_set(self, zxv_string("_prog_val"), zxv_number(cur));
  zxv_set(zxv_get(self, zxv_string("_opts")), zxv_string("value"), zxv_number(cur));
  return zxv_undefined();
}

static zx_value ttk_pb_noop(zx_value s, zx_value a) {
  (void)s;
  (void)a;
  return zxv_undefined();
}

static zx_value ttk_pb_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w =
      tk_make_widget("TProgressbar", args,
                     zxv_record("maximum", zxv_number(100), "value", zxv_number(0)));
  zx_value v = tk_get_opt(w, "value", zxv_number(0));
  zxv_set(w, zxv_string("_prog_val"), v);
  zxv_set(w, zxv_string("step"), zxv_bind(ttk_pb_step, w));
  zxv_set(w, zxv_string("start"), zxv_bind(ttk_pb_noop, w));
  zxv_set(w, zxv_string("stop"), zxv_bind(ttk_pb_noop, w));
  return w;
}

static zx_value ttk_nb_add(zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value child = zxv_get(args, zxv_number(0));
  zx_value tabs = zxv_get(self, zxv_string("_tabs"));
  zx_value opts = zxv_object();
  tk_merge_opts(opts, kw);
  zxv_set(tabs, zxv_number(zxv_length(tabs)), zxv_record("child", child, "opts", opts));
  if (zxv_length(tabs) == 1) {
    zxv_set(self, zxv_string("_selected"), zxv_get(child, zxv_string("_name")));
  }
  return zxv_undefined();
}

static zx_value ttk_nb_tabs(zx_value self, zx_value args) {
  (void)args;
  zx_value tabs = zxv_get(self, zxv_string("_tabs"));
  zx_value out = zxv_array();
  for (size_t i = 0; i < (size_t)zxv_length(tabs); i++) {
    zxv_set(out, zxv_number((double)i),
            zxv_get(zxv_get(zxv_get(tabs, zxv_number((double)i)), zxv_string("child")),
                    zxv_string("_name")));
  }
  return py_tuple_from_array(out);
}

static zx_value ttk_nb_select(zx_value self, zx_value args) {
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    zx_value target = zxv_get(args, zxv_number(0));
    if (zxv_is_number(target)) {
      zx_value tabs = zxv_get(self, zxv_string("_tabs"));
      size_t idx = (size_t)zxv_as_number(target);
      if (idx < (size_t)zxv_length(tabs)) {
        zxv_set(self, zxv_string("_selected"),
                zxv_get(zxv_get(zxv_get(tabs, zxv_number((double)idx)),
                                zxv_string("child")),
                        zxv_string("_name")));
      }
    } else if (zxv_truth(zxv_get(target, zxv_string("_tk_widget")))) {
      zxv_set(self, zxv_string("_selected"), zxv_get(target, zxv_string("_name")));
    } else {
      zxv_set(self, zxv_string("_selected"), zxv_to_string(target));
    }
    return zxv_undefined();
  }
  return zxv_get(self, zxv_string("_selected"));
}

static zx_value ttk_nb_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("TNotebook", args, zxv_undefined());
  zxv_set(w, zxv_string("_tabs"), zxv_array());
  zxv_set(w, zxv_string("_selected"), __zxv_empty_string());
  zxv_set(w, zxv_string("add"), zxv_bind(ttk_nb_add, w));
  zxv_set(w, zxv_string("tabs"), zxv_bind(ttk_nb_tabs, w));
  zxv_set(w, zxv_string("select"), zxv_bind(ttk_nb_select, w));
  return w;
}

static long ttk_tv_seq = 0;

static zx_value ttk_tv_insert(zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value parent = zxv_get(args, zxv_number(0));
  zx_value iid = py_absent(kw) ? zxv_undefined() : zxv_get(kw, zxv_string("iid"));
  if (py_absent(iid)) {
    char buf[32];
    snprintf(buf, sizeof(buf), "I%03lX", ++ttk_tv_seq);
    iid = zxv_string(buf);
  }
  zx_value nodes = zxv_get(self, zxv_string("_nodes"));
  zx_value node = zxv_record(
      "parent", parent, "text",
      py_absent(kw) ? __zxv_empty_string() : zxv_get(kw, zxv_string("text")), "values",
      py_absent(kw) ? zxv_array() : zxv_get(kw, zxv_string("values")), "children",
      zxv_array());
  zxv_set(nodes, iid, node);
  zx_value pnode = zxv_get(nodes, parent);
  if (!py_absent(pnode)) {
    zx_value pc = zxv_get(pnode, zxv_string("children"));
    zxv_set(pc, zxv_number(zxv_length(pc)), iid);
  }
  return iid;
}

static zx_value ttk_tv_children(zx_value self, zx_value args) {
  zx_value parent = zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))
                        ? zxv_get(args, zxv_number(0))
                        : __zxv_empty_string();
  zx_value pnode = zxv_get(zxv_get(self, zxv_string("_nodes")), parent);
  if (py_absent(pnode)) {
    return py_tuple_from_array(zxv_array());
  }
  return py_tuple_from_array(zxv_get(pnode, zxv_string("children")));
}

static zx_value ttk_tv_heading(zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value col = zxv_get(args, zxv_number(0));
  zx_value heads = zxv_get(self, zxv_string("_headings"));
  if (py_absent(kw)) {
    return zxv_get(heads, col);
  }
  zxv_set(heads, col, kw);
  return zxv_undefined();
}

static zx_value ttk_tv_column(zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value col = zxv_get(args, zxv_number(0));
  zx_value cols = zxv_get(self, zxv_string("_columns_meta"));
  if (py_absent(kw)) {
    return zxv_get(cols, col);
  }
  zxv_set(cols, col, kw);
  return zxv_undefined();
}

static zx_value ttk_tv_item(zx_value self, zx_value args) {
  zx_value iid = zxv_get(args, zxv_number(0));
  return zxv_get(zxv_get(self, zxv_string("_nodes")), iid);
}

static zx_value ttk_tv_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("Treeview", args, zxv_undefined());
  zx_value nodes = zxv_object();
  zxv_set(nodes, __zxv_empty_string(), zxv_record("children", zxv_array()));
  zxv_set(w, zxv_string("_nodes"), nodes);
  zxv_set(w, zxv_string("_headings"), zxv_object());
  zxv_set(w, zxv_string("_columns_meta"), zxv_object());
  zxv_set(w, zxv_string("insert"), zxv_bind(ttk_tv_insert, w));
  zxv_set(w, zxv_string("get_children"), zxv_bind(ttk_tv_children, w));
  zxv_set(w, zxv_string("heading"), zxv_bind(ttk_tv_heading, w));
  zxv_set(w, zxv_string("column"), zxv_bind(ttk_tv_column, w));
  zxv_set(w, zxv_string("item"), zxv_bind(ttk_tv_item, w));
  return w;
}

static zx_value ttk_style_themes(zx_value s, zx_value a) {
  (void)s;
  (void)a;
  return py_tuple_from_array(zxv_list(zxv_string("clam"), zxv_string("alt"),
                                      zxv_string("default"), zxv_string("classic")));
}

static zx_value ttk_style_use(zx_value self, zx_value args) {
  if (zxv_length(args) > 0 && !py_absent(zxv_get(args, zxv_number(0)))) {
    zxv_set(self, zxv_string("_theme"), zxv_to_string(zxv_get(args, zxv_number(0))));
    return zxv_undefined();
  }
  return zxv_get(self, zxv_string("_theme"));
}

static zx_value ttk_style_cfg(zx_value self, zx_value args) {
  zx_value kw;
  tk_arg_count(args, &kw);
  zx_value style = zxv_get(args, zxv_number(0));
  zx_value map = zxv_get(self, zxv_string("_styles"));
  zx_value rec = zxv_get(map, style);
  if (py_absent(rec)) {
    rec = zxv_object();
    zxv_set(map, style, rec);
  }
  tk_merge_opts(rec, kw);
  return zxv_undefined();
}

static zx_value ttk_style_lookup(zx_value self, zx_value args) {
  zx_value style = zxv_get(args, zxv_number(0));
  zx_value opt = zxv_get(args, zxv_number(1));
  zx_value rec = zxv_get(zxv_get(self, zxv_string("_styles")), style);
  if (!py_absent(rec)) {
    zx_value v = zxv_get(rec, opt);
    if (!zxv_equal(v, zxv_undefined())) {
      return v;
    }
  }
  return zxv_length(args) > 3 ? zxv_get(args, zxv_number(3)) : __zxv_empty_string();
}

static zx_value ttk_style_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  (void)args;
  zx_value obj = zxv_record("_theme", zxv_string("default"), "_styles", zxv_object());
  zxv_set(obj, zxv_string("theme_names"), zxv_bind(ttk_style_themes, obj));
  zxv_set(obj, zxv_string("theme_use"), zxv_bind(ttk_style_use, obj));
  zxv_set(obj, zxv_string("configure"), zxv_bind(ttk_style_cfg, obj));
  zxv_set(obj, zxv_string("lookup"), zxv_bind(ttk_style_lookup, obj));
  return obj;
}

static zx_value ttk_btn_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("TButton", args, zxv_undefined());
  zxv_set(w, zxv_string("invoke"), zxv_bind(ttk_invoke, w));
  return w;
}

static zx_value ttk_entry_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value w = tk_make_widget("TEntry", args, zxv_undefined());
  tk_attach_entry_api(w);
  return w;
}

static zx_value ttk_simple_ctor(zx_value cls, zx_value args) {
  char *name = py_cstr(cls, NULL);
  zx_value w = tk_make_widget(name, args, zxv_undefined());
  free(name);
  return w;
}

static void zx_module_init(void) {
  zxv_export("Style", zxv_bind(ttk_style_ctor, zxv_undefined()),
             "(master?: any) => any");
  zxv_export("Frame", zxv_bind(ttk_simple_ctor, zxv_string("TFrame")),
             "(...args: any[]) => any");
  zxv_export("Label", zxv_bind(ttk_simple_ctor, zxv_string("TLabel")),
             "(...args: any[]) => any");
  zxv_export("Labelframe", zxv_bind(ttk_simple_ctor, zxv_string("TLabelframe")),
             "(...args: any[]) => any");
  zxv_export("Button", zxv_bind(ttk_btn_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Entry", zxv_bind(ttk_entry_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Checkbutton", zxv_bind(ttk_simple_ctor, zxv_string("TCheckbutton")),
             "(...args: any[]) => any");
  zxv_export("Radiobutton", zxv_bind(ttk_simple_ctor, zxv_string("TRadiobutton")),
             "(...args: any[]) => any");
  zxv_export("Combobox", zxv_bind(ttk_combobox_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Progressbar", zxv_bind(ttk_pb_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Notebook", zxv_bind(ttk_nb_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Treeview", zxv_bind(ttk_tv_ctor, zxv_undefined()),
             "(...args: any[]) => any");
  zxv_export("Separator", zxv_bind(ttk_simple_ctor, zxv_string("TSeparator")),
             "(...args: any[]) => any");
  zxv_export("Scrollbar", zxv_bind(ttk_simple_ctor, zxv_string("TScrollbar")),
             "(...args: any[]) => any");
  zxv_export("Scale", zxv_bind(ttk_simple_ctor, zxv_string("TScale")),
             "(...args: any[]) => any");
  zxv_export("Spinbox", zxv_bind(ttk_simple_ctor, zxv_string("TSpinbox")),
             "(...args: any[]) => any");
  zxv_export("Sizegrip", zxv_bind(ttk_simple_ctor, zxv_string("TSizegrip")),
             "(...args: any[]) => any");
}
