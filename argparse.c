#include "py_common.h"

/* Pure C99 argparse: ArgumentParser, Namespace, subparsers, options & flags. */

static zx_value ns_str(zx_value self, zx_value args) {
  (void)args;
  zx_value keys = zxv_keys(self);
  size_t len = (size_t)zxv_length(keys);
  zx_value parts = zxv_array();
  size_t idx = 0;
  for (size_t i = 0; i < len; i++) {
    zx_value k = zxv_get(keys, zxv_number((double)i));
    char *ks = py_cstr(k, NULL);
    int skip =
        strcmp(ks, "__str__") == 0 || strcmp(ks, "__repr__") == 0 || ks[0] == '_';
    free(ks);
    if (skip) {
      continue;
    }
    zx_value v = zxv_get(self, k);
    zx_value vs = zxv_is_string(v)
                      ? zxv_concat(zxv_string("'"), zxv_concat(v, zxv_string("'")))
                      : zxv_to_string(v);
    zxv_set(parts, zxv_number((double)idx++),
            zxv_concat(k, zxv_concat(zxv_string("="), vs)));
  }
  return zxv_concat(
      zxv_string("Namespace("),
      zxv_concat(zxv_method1(parts, "join", zxv_string(", ")), zxv_string(")")));
}

static zx_value make_namespace(zx_value kw) {
  zx_value ns = zxv_object();
  if (!py_absent(kw)) {
    zx_value keys = zxv_keys(kw);
    for (size_t i = 0; i < (size_t)zxv_length(keys); i++) {
      zx_value k = zxv_get(keys, zxv_number((double)i));
      zxv_set(ns, k, zxv_get(kw, k));
    }
  }
  zxv_set(ns, zxv_string("__str__"), zxv_bind(ns_str, ns));
  zxv_set(ns, zxv_string("__repr__"), zxv_bind(ns_str, ns));
  return ns;
}

static zx_value namespace_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  py_split_args(args, &kw);
  return make_namespace(kw);
}

static zx_value derive_dest(zx_value names, zx_value kw) {
  zx_value explicit = py_absent(kw) ? zxv_undefined() : zxv_get(kw, zxv_string("dest"));
  if (!zxv_equal(explicit, zxv_undefined()) && !py_absent(explicit)) {
    return explicit;
  }
  size_t len = (size_t)zxv_length(names);
  const char *chosen = NULL;
  char *buf = NULL;
  for (size_t i = 0; i < len; i++) {
    char *s = py_cstr(zxv_get(names, zxv_number((double)i)), NULL);
    if (strncmp(s, "--", 2) == 0) {
      free(buf);
      buf = s;
      chosen = buf + 2;
      break;
    }
    if (!buf) {
      buf = s;
      chosen = (buf[0] == '-') ? buf + 1 : buf;
    } else {
      free(s);
    }
  }
  if (!chosen) {
    return zxv_string("arg");
  }
  char *out = py_strdup(chosen);
  for (char *c = out; *c; c++) {
    if (*c == '-') {
      *c = '_';
    }
  }
  zx_value res = zxv_string(out);
  free(out);
  free(buf);
  return res;
}

static size_t ap_split_opts(zx_value args, zx_value *kw_out) {
  size_t n = py_split_args(args, kw_out);
  if (py_absent(*kw_out) && n > 0) {
    zx_value last = zxv_get(args, zxv_number((double)(n - 1)));
    if (!py_absent(last) && !zxv_is_string(last) && !zxv_is_array(last) &&
        zxv_equal(zxv_typeof(last), zxv_string("object"))) {
      *kw_out = last;
      n--;
    }
  }
  return n;
}

static zx_value ap_add_argument(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = ap_split_opts(args, &kw);
  zx_value names = zxv_array();
  int is_option = 0;
  for (size_t i = 0; i < n; i++) {
    zx_value nm = zxv_get(args, zxv_number((double)i));
    zxv_set(names, zxv_number((double)i), nm);
    char *s = py_cstr(nm, NULL);
    if (s[0] == '-') {
      is_option = 1;
    }
    free(s);
  }
  zx_value dest = derive_dest(names, kw);
  zx_value action = py_arg(args, 0, 0, kw, "action", zxv_string("store"));
  zx_value def_val = py_arg(args, 0, 0, kw, "default", zxv_undefined());
  if (zxv_equal(def_val, zxv_undefined())) {
    if (zxv_equal(action, zxv_string("store_true"))) {
      def_val = zxv_boolean(0);
    } else if (zxv_equal(action, zxv_string("store_false"))) {
      def_val = zxv_boolean(1);
    } else if (zxv_equal(action, zxv_string("count"))) {
      def_val = zxv_number(0);
    } else {
      def_val = zxv_null();
    }
  }
  zx_value spec =
      zxv_record("names", names, "dest", dest, "action", action, "default", def_val,
                 "type", py_arg(args, 0, 0, kw, "type", zxv_null()), "nargs",
                 py_arg(args, 0, 0, kw, "nargs", zxv_null()), "choices",
                 py_arg(args, 0, 0, kw, "choices", zxv_null()), "required",
                 py_arg(args, 0, 0, kw, "required", zxv_boolean(0)), "help",
                 py_arg(args, 0, 0, kw, "help", __zxv_empty_string()), "positional",
                 zxv_boolean(!is_option));
  zx_value specs = zxv_get(self, zxv_string("_specs"));
  zxv_set(specs, zxv_number(zxv_length(specs)), spec);
  return spec;
}

static zx_value ap_make_parser(zx_value prog, zx_value desc, zx_value epilog);

static zx_value sub_add_parser(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value name = py_require_arg(args, n, 0, kw, "name");
  zx_value sub = ap_make_parser(
      name, py_arg(args, n, 1, kw, "help", __zxv_empty_string()), __zxv_empty_string());
  zxv_set(zxv_get(self, zxv_string("_map")), name, sub);
  return sub;
}

static zx_value ap_add_subparsers(zx_value self, zx_value args) {
  zx_value kw;
  ap_split_opts(args, &kw);
  zx_value dest = py_arg(args, 0, 0, kw, "dest", zxv_string("command"));
  zx_value sub = zxv_record("dest", dest, "_map", zxv_object());
  zxv_set(sub, zxv_string("add_parser"), zxv_bind(sub_add_parser, sub));
  zxv_set(self, zxv_string("_subs"), sub);
  return sub;
}

static zx_value convert_arg_value(zx_value spec, zx_value raw) {
  zx_value tp = zxv_get(spec, zxv_string("type"));
  zx_value val = raw;
  if (!py_absent(tp) && zxv_equal(zxv_typeof(tp), zxv_string("function"))) {
    val = zxv_call1(tp, raw);
  }
  zx_value choices = zxv_get(spec, zxv_string("choices"));
  if (!py_absent(choices)) {
    zx_value arr = py_to_array(choices);
    size_t clen = (size_t)zxv_length(arr);
    int ok = 0;
    for (size_t i = 0; i < clen; i++) {
      if (zxv_equal(zxv_get(arr, zxv_number((double)i)), val)) {
        ok = 1;
        break;
      }
    }
    if (!ok) {
      py_throw("ValueError", "invalid choice");
    }
  }
  return val;
}

static zx_value find_option_spec(zx_value specs, const char *tok) {
  size_t slen = (size_t)zxv_length(specs);
  for (size_t i = 0; i < slen; i++) {
    zx_value sp = zxv_get(specs, zxv_number((double)i));
    if (zxv_truth(zxv_get(sp, zxv_string("positional")))) {
      continue;
    }
    zx_value names = zxv_get(sp, zxv_string("names"));
    for (size_t j = 0; j < (size_t)zxv_length(names); j++) {
      char *ns = py_cstr(zxv_get(names, zxv_number((double)j)), NULL);
      int eq = strcmp(ns, tok) == 0;
      free(ns);
      if (eq) {
        return sp;
      }
    }
  }
  return zxv_null();
}

static zx_value parse_impl(zx_value self, zx_value args, int allow_unknown) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value raw_args = py_arg(args, n, 0, kw, "args", zxv_array());
  zx_value argv = py_to_array(raw_args);
  zx_value ns = make_namespace(zxv_undefined());
  zx_value specs = zxv_get(self, zxv_string("_specs"));
  size_t slen = (size_t)zxv_length(specs);
  zx_value pos_specs = zxv_array();
  size_t pos_count = 0;
  for (size_t i = 0; i < slen; i++) {
    zx_value sp = zxv_get(specs, zxv_number((double)i));
    zxv_set(ns, zxv_get(sp, zxv_string("dest")), zxv_get(sp, zxv_string("default")));
    if (zxv_truth(zxv_get(sp, zxv_string("positional")))) {
      zxv_set(pos_specs, zxv_number((double)pos_count++), sp);
    }
  }
  zx_value unknown = zxv_array();
  zx_value seen = zxv_object();
  size_t argc = (size_t)zxv_length(argv), pos_idx = 0;
  zx_value subs = zxv_get(self, zxv_string("_subs"));
  for (size_t i = 0; i < argc; i++) {
    zx_value tok_v = zxv_get(argv, zxv_number((double)i));
    char *tok = py_cstr(tok_v, NULL);
    if (tok[0] == '-' && tok[1] != 0) {
      char *eq = strchr(tok, '=');
      zx_value eq_val = zxv_undefined();
      if (eq) {
        *eq = 0;
        eq_val = zxv_string(eq + 1);
      }
      zx_value sp = find_option_spec(specs, tok);
      if (py_absent(sp)) {
        if (!allow_unknown) {
          free(tok);
          py_throw("ValueError", "unrecognized arguments");
        }
        if (eq) {
          *eq = '=';
        }
        zxv_set(unknown, zxv_number(zxv_length(unknown)), tok_v);
        free(tok);
        continue;
      }
      free(tok);
      zx_value dest = zxv_get(sp, zxv_string("dest"));
      zx_value act = zxv_get(sp, zxv_string("action"));
      zxv_set(seen, dest, zxv_boolean(1));
      if (zxv_equal(act, zxv_string("store_true"))) {
        zxv_set(ns, dest, zxv_boolean(1));
      } else if (zxv_equal(act, zxv_string("store_false"))) {
        zxv_set(ns, dest, zxv_boolean(0));
      } else if (zxv_equal(act, zxv_string("count"))) {
        zxv_set(ns, dest, zxv_number(zxv_as_number(zxv_get(ns, dest)) + 1));
      } else if (zxv_equal(act, zxv_string("append"))) {
        zx_value val_raw =
            !zxv_equal(eq_val, zxv_undefined())
                ? eq_val
                : (i + 1 < argc ? zxv_get(argv, zxv_number((double)(++i)))
                                : py_require_arg(zxv_array(), 0, 0, zxv_undefined(),
                                                 "expected argument"));
        zx_value arr = zxv_get(ns, dest);
        if (!zxv_is_array(arr)) {
          arr = zxv_array();
          zxv_set(ns, dest, arr);
        }
        zxv_set(arr, zxv_number(zxv_length(arr)), convert_arg_value(sp, val_raw));
      } else {
        zx_value nargs_v = zxv_get(sp, zxv_string("nargs"));
        if (zxv_is_number(nargs_v)) {
          int cnt = (int)zxv_as_number(nargs_v);
          zx_value list = zxv_array();
          for (int k = 0; k < cnt; k++) {
            if (i + 1 >= argc) {
              py_throw("ValueError", "expected more arguments");
            }
            zxv_set(list, zxv_number((double)k),
                    convert_arg_value(sp, zxv_get(argv, zxv_number((double)(++i)))));
          }
          zxv_set(ns, dest, list);
        } else {
          zx_value val_raw =
              !zxv_equal(eq_val, zxv_undefined())
                  ? eq_val
                  : (i + 1 < argc ? zxv_get(argv, zxv_number((double)(++i)))
                                  : py_require_arg(zxv_array(), 0, 0, zxv_undefined(),
                                                   "expected argument"));
          zxv_set(ns, dest, convert_arg_value(sp, val_raw));
        }
      }
      continue;
    }
    free(tok);
    if (!py_absent(subs) && pos_idx >= pos_count) {
      zx_value sub_map = zxv_get(subs, zxv_string("_map"));
      zx_value sub_p = zxv_get(sub_map, tok_v);
      if (!py_absent(sub_p)) {
        zxv_set(ns, zxv_get(subs, zxv_string("dest")), tok_v);
        zx_value rem = zxv_array();
        for (size_t j = i + 1; j < argc; j++) {
          zxv_set(rem, zxv_number((double)(j - i - 1)),
                  zxv_get(argv, zxv_number((double)j)));
        }
        zx_value sub_ns = parse_impl(sub_p, zxv_list(rem), allow_unknown);
        zx_value sub_target = allow_unknown ? zxv_get(sub_ns, zxv_number(0)) : sub_ns;
        zx_value sk = zxv_keys(sub_target);
        for (size_t j = 0; j < (size_t)zxv_length(sk); j++) {
          zx_value k = zxv_get(sk, zxv_number((double)j));
          zxv_set(ns, k, zxv_get(sub_target, k));
        }
        if (allow_unknown) {
          zx_value su = zxv_get(sub_ns, zxv_number(1));
          for (size_t j = 0; j < (size_t)zxv_length(su); j++) {
            zxv_set(unknown, zxv_number(zxv_length(unknown)),
                    zxv_get(su, zxv_number((double)j)));
          }
        }
        break;
      }
    }
    if (pos_idx >= pos_count) {
      if (!allow_unknown) {
        py_throw("ValueError", "unrecognized arguments");
      }
      zxv_set(unknown, zxv_number(zxv_length(unknown)), tok_v);
      continue;
    }
    zx_value sp = zxv_get(pos_specs, zxv_number((double)pos_idx++));
    zx_value dest = zxv_get(sp, zxv_string("dest"));
    zx_value nargs_v = zxv_get(sp, zxv_string("nargs"));
    zxv_set(seen, dest, zxv_boolean(1));
    if (zxv_equal(nargs_v, zxv_string("*")) || zxv_equal(nargs_v, zxv_string("+"))) {
      zx_value list = zxv_array();
      zxv_set(list, zxv_number(0), convert_arg_value(sp, tok_v));
      while (i + 1 < argc) {
        char *nxt = py_cstr(zxv_get(argv, zxv_number((double)(i + 1))), NULL);
        int is_opt = nxt[0] == '-' && nxt[1] != 0;
        free(nxt);
        if (is_opt) {
          break;
        }
        zxv_set(list, zxv_number(zxv_length(list)),
                convert_arg_value(sp, zxv_get(argv, zxv_number((double)(++i)))));
      }
      zxv_set(ns, dest, list);
    } else {
      zxv_set(ns, dest, convert_arg_value(sp, tok_v));
    }
  }
  for (size_t i = 0; i < slen; i++) {
    zx_value sp = zxv_get(specs, zxv_number((double)i));
    zx_value dest = zxv_get(sp, zxv_string("dest"));
    int req = zxv_truth(zxv_get(sp, zxv_string("required")));
    int pos_req = zxv_truth(zxv_get(sp, zxv_string("positional"))) &&
                  !zxv_equal(zxv_get(sp, zxv_string("nargs")), zxv_string("?")) &&
                  !zxv_equal(zxv_get(sp, zxv_string("nargs")), zxv_string("*"));
    if ((req || pos_req) && !zxv_truth(zxv_get(seen, dest))) {
      py_throw("ValueError", "missing required argument");
    }
  }
  return allow_unknown ? py_tuple_from_array(zxv_list(ns, unknown)) : ns;
}

static zx_value ap_parse_args(zx_value self, zx_value args) {
  return parse_impl(self, args, 0);
}

static zx_value ap_parse_known_args(zx_value self, zx_value args) {
  return parse_impl(self, args, 1);
}

static zx_value ap_format_usage(zx_value self, zx_value args) {
  (void)args;
  zx_value parts = zxv_array();
  zxv_set(parts, zxv_number(0),
          zxv_concat(zxv_string("usage: "), zxv_get(self, zxv_string("prog"))));
  zx_value specs = zxv_get(self, zxv_string("_specs"));
  for (size_t i = 0; i < (size_t)zxv_length(specs); i++) {
    zx_value sp = zxv_get(specs, zxv_number((double)i));
    zx_value nm = zxv_get(zxv_get(sp, zxv_string("names")), zxv_number(0));
    zx_value label = zxv_truth(zxv_get(sp, zxv_string("positional")))
                         ? nm
                         : zxv_concat(zxv_string("["), zxv_concat(nm, zxv_string("]")));
    zxv_set(parts, zxv_number(zxv_length(parts)), label);
  }
  return zxv_concat(zxv_method1(parts, "join", zxv_string(" ")), zxv_string("\n"));
}

static zx_value ap_format_help(zx_value self, zx_value args) {
  zx_value out = ap_format_usage(self, args);
  zx_value desc = zxv_get(self, zxv_string("description"));
  if (zxv_length(desc) > 0) {
    out = zxv_concat(out,
                     zxv_concat(zxv_string("\n"), zxv_concat(desc, zxv_string("\n"))));
  }
  return out;
}

static zx_value ap_make_parser(zx_value prog, zx_value desc, zx_value epilog) {
  zx_value obj = zxv_record("prog", prog, "description", desc, "epilog", epilog,
                            "_specs", zxv_array(), "_subs", zxv_null());
  zxv_set(obj, zxv_string("add_argument"), zxv_bind(ap_add_argument, obj));
  zxv_set(obj, zxv_string("add_subparsers"), zxv_bind(ap_add_subparsers, obj));
  zxv_set(obj, zxv_string("parse_args"), zxv_bind(ap_parse_args, obj));
  zxv_set(obj, zxv_string("parse_known_args"), zxv_bind(ap_parse_known_args, obj));
  zxv_set(obj, zxv_string("format_usage"), zxv_bind(ap_format_usage, obj));
  zxv_set(obj, zxv_string("format_help"), zxv_bind(ap_format_help, obj));
  return obj;
}

static zx_value parser_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  size_t n = ap_split_opts(args, &kw);
  zx_value prog = py_arg(args, n, 0, kw, "prog", zxv_string("ziran"));
  zx_value desc = py_arg(args, n, 1, kw, "description", __zxv_empty_string());
  zx_value epilog = py_arg(args, n, 2, kw, "epilog", __zxv_empty_string());
  return ap_make_parser(prog, desc, epilog);
}

static void zx_module_init(void) {
  zxv_export("ArgumentParser", zxv_bind(parser_ctor, zxv_undefined()),
             "(options?: any) => any");
  zxv_export("Namespace", zxv_bind(namespace_ctor, zxv_undefined()),
             "(fields?: any) => any");
}
