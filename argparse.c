#include "py_common.h"
#include <zx.h>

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

static size_t ap_split_opts(zx_value args, zx_value *kw_out);

static zx_value namespace_ctor(zx_value ctx, zx_value args) {
  (void)ctx;
  zx_value kw;
  ap_split_opts(args, &kw);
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

static Value ap_register(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value name = py_require_arg(args, n, 0, kw, "registry_name"),
        key = py_require_arg(args, n, 1, kw, "value"),
        object = py_require_arg(args, n, 2, kw, "object");
  Value all = zx_get(self, "_registries"), registry = zx_get(all, name);
  if (py_absent(registry)) {
    registry = zx_object();
    zx_set(all, name, registry);
  }
  zx_set(registry, key, object);
  return zx_null();
}

static Value resolve(Value self, const char *name, Value key) {
  Value registry = zx_get(zx_get(self, "_registries"), name);
  if (!zxv_is_string(key) || py_absent(registry)) {
    return key;
  }
  Value result = zx_get(registry, key);
  return py_absent(result) ? key : result;
}

static Value ap_defaults(Value self, Value args) {
  Value kw;
  ap_split_opts(args, &kw);
  if (py_absent(kw)) {
    return zx_null();
  }
  Value keys = zxv_keys(kw), specs = zx_get(self, "_specs");
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i), value = zx_get(kw, key);
    zx_set(zx_get(self, "_defaults"), key, value);
    for (int j = 0; j < zx_length(specs); j++) {
      Value spec = zx_get(specs, j);
      if (zx_equal(zx_get(spec, "dest"), key)) {
        zx_set(spec, "default", value);
      }
    }
  }
  return zx_null();
}

static Value ap_get_default(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value key = py_require_arg(args, n, 0, kw, "dest"), specs = zx_get(self, "_specs");
  for (int j = 0; j < zx_length(specs); j++) {
    Value spec = zx_get(specs, j);
    if (zx_equal(zx_get(spec, "dest"), key)) {
      return zx_get(spec, "default");
    }
  }
  Value val = zx_get(zx_get(self, "_defaults"), key);
  return py_absent(val) ? zx_null() : val;
}

static Value ap_line(Value self, Value args) {
  (void)self;
  Value kw;
  size_t n = py_split_args(args, &kw);
  return zx_list(py_require_arg(args, n, 0, kw, "arg_line"));
}

static Value ap_file(Value options, Value args) {
  Value path = zx_get(args, 0);
  Value errors = zx_get(options, "errors");
  if (!py_absent(errors) && !zx_equal(errors, "strict")) {
    py_throw("NotImplementedError", "only strict file encoding is supported");
  }
  return zx_call(zx_import("./builtin_io.c", "open"), path, zx_get(options, "mode"),
                 zx_get(options, "bufsize"), zx_get(options, "encoding"));
}

static Value file_type(Value ctx, Value args) {
  (void)ctx;
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  Value state = zx_props("mode", py_arg(args, n, 0, kw, "mode", zx("r")), "bufsize",
                         py_arg(args, n, 1, kw, "bufsize", zx(-1)), "encoding",
                         py_arg(args, n, 2, kw, "encoding", zx_null()), "errors",
                         py_arg(args, n, 3, kw, "errors", zx_null()));
  return zxv_bind(ap_file, state);
}

static Value exc_text(Value self, Value args) {
  (void)args;
  return zx_get(self, "message");
}

static Value ap_exception(Value kind, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  int typed = zx_equal(kind, "ArgumentTypeError");
  Value msg = py_require_arg(args, n, typed ? 0 : 1, kw, "message");
  if (!typed) {
    Value arg = py_require_arg(args, n, 0, kw, "argument");
    if (!py_absent(arg)) {
      Value names = zx_get(arg, "option_strings");
      Value label =
          zx_length(names) ? zx_method(names, "join", "/") : zx_get(arg, "dest");
      msg = zx_join("argument ", label, ": ", msg);
    }
  }
  Value obj = zx_props("kind", kind, "message", msg);
  zx_set(obj, "__str__", zxv_bind(exc_text, obj));
  return obj;
}

static Value ap_action(Value boolean, Value args) {
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  Value names = py_to_array(py_require_arg(args, n, 0, kw, "option_strings"));
  Value dest = py_require_arg(args, n, 1, kw, "dest");
  Value opts = zx_array();
  for (int i = 0; i < zx_length(names); i++) {
    Value name = zx_get(names, i);
    zx_method(opts, "push", name);
    if (zx_truth(boolean) && zx_truth(zx_method(name, "startsWith", "--"))) {
      zx_method(opts, "push", zx_join("--no-", zx_method(name, "slice", 2)));
    }
  }
  Value spec =
      zx_props("option_strings", opts, "dest", dest, "nargs",
               zx_truth(boolean) ? zx(0) : py_arg(args, n, 2, kw, "nargs", zx_null()),
               "action", zx_truth(boolean) ? zx("boolean") : zx("store"));
  const char *keys[] = {"const",    "default", "type",    "choices",
                        "required", "help",    "metavar", "deprecated"};
  for (int i = 0; i < 8; i++) {
    if (i == 0 && zx_truth(boolean)) {
      continue;
    }
    zx_set(spec, keys[i],
           py_arg(args, n, (size_t)(3 + i - (zx_truth(boolean) ? 2 : 0)), kw, keys[i],
                  i == 4 || i == 7 ? zx_bool(0) : zx_null()));
  }
  return spec;
}

#include "argparse_format.h"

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
  action = resolve(self, "action", action);
  if (zx_equal(zxv_typeof(action), "function")) {
    Value custom = zx_call(action, names, dest);
    names = zx_get(custom, "option_strings");
    action = zx_get(custom, "action");
  }
  zx_value def_val =
      py_arg(args, 0, 0, kw, "default", zx_get(zx_get(self, "_defaults"), dest));
  if (zxv_equal(def_val, zxv_undefined())) {
    if (zxv_equal(action, zxv_string("store_true"))) {
      def_val = zxv_boolean(0);
    } else if (zxv_equal(action, zxv_string("store_false"))) {
      def_val = zxv_boolean(1);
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
  zx_set(spec, "option_strings", is_option ? names : zx_array());
  zx_set(spec, "type", resolve(self, "type", zx_get(spec, "type")));
  zx_set(spec, "_group", zx_get(zx_get(self, "_groups"), is_option ? 1 : 0));
  zx_set(spec, "metavar", py_arg(args, 0, 0, kw, "metavar", zx_null()));
  zx_set(spec, "const", py_arg(args, 0, 0, kw, "const", zx_null()));
  zx_value specs = zxv_get(self, zxv_string("_specs"));
  zxv_set(specs, zxv_number(zxv_length(specs)), spec);
  return spec;
}

static zx_value ap_make_parser(zx_value prog, zx_value desc, zx_value epilog,
                               zx_value kw);

static zx_value sub_add_parser(zx_value self, zx_value args) {
  zx_value kw;
  size_t n = ap_split_opts(args, &kw);
  zx_value name = py_require_arg(args, n, 0, kw, "name");
  zx_value sub =
      ap_make_parser(zx_join(zx_get(self, "prog"), " ", name),
                     py_arg(args, n, 2, kw, "description", zx_null()), zx_null(), kw);
  zxv_set(zxv_get(self, zxv_string("_map")), name, sub);
  return sub;
}

static zx_value ap_add_subparsers(zx_value self, zx_value args) {
  zx_value kw;
  ap_split_opts(args, &kw);
  zx_value dest = py_arg(args, 0, 0, kw, "dest", zxv_string("==SUPPRESS=="));
  zx_value sub = zxv_record("dest", dest, "_map", zxv_object());
  zx_set(sub, "prog", zx_get(self, "prog"));
  zxv_set(sub, zxv_string("add_parser"), zxv_bind(sub_add_parser, sub));
  zxv_set(self, zxv_string("_subs"), sub);
  return sub;
}

static zx_value convert_arg_value(zx_value spec, zx_value raw) {
  zx_value tp = zxv_get(spec, zxv_string("type"));
  zx_value val = raw;
  if (!py_absent(tp) && zxv_equal(zxv_typeof(tp), zxv_string("function"))) {
    val = zxv_call1(tp, raw);
  } else if (zx_equal(tp, "int") || zx_equal(tp, "float")) {
    char *buf = py_cstr(raw, NULL), *end = NULL;
    double num =
        zx_equal(tp, "int") ? (double)strtol(buf, &end, 10) : strtod(buf, &end);
    int bad = end == buf || *end;
    free(buf);
    if (bad) {
      py_throw("ArgumentError", "invalid numeric argument");
    }
    val = zx(num);
  } else if (!py_absent(tp) && !zx_equal(tp, "str")) {
    py_throw("TypeError", "argument type is not callable");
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

static int ap_is_option(Value token) {
  if (zx_length(token) < 2 || zx_char_code(token, 0) != '-') {
    return 0;
  }
  int first = (int)zx_char_code(token, 1);
  if ((first < '0' || first > '9') && first != '.') {
    return 1;
  }
  char *start = py_cstr(token, NULL), *end = NULL;
  strtod(start, &end);
  int option = *end != 0;
  free(start);
  return option;
}

static void parse_error(Value self, Value message) {
  if (zx_truth(zx_get(self, "exit_on_error"))) {
    ap_error(self, zx_list(message));
  }
  py_throw_val("ArgumentError", message);
}

static zx_value parse_impl(zx_value self, zx_value args, int allow_unknown, int mixed) {
  zx_value kw;
  size_t n = py_split_args(args, &kw);
  zx_value raw_args = py_arg(args, n, 0, kw, "args", zxv_array());
  zx_value argv = py_to_array(raw_args);
  zx_value ns = py_arg(args, n, 1, kw, "namespace", zx_null());
  if (py_absent(ns)) {
    ns = make_namespace(zx_get(self, "_defaults"));
  }
  zx_value specs = zxv_get(self, zxv_string("_specs"));
  size_t slen = (size_t)zxv_length(specs);
  zx_value pos_specs = zxv_array();
  size_t pos_count = 0;
  for (size_t i = 0; i < slen; i++) {
    zx_value sp = zxv_get(specs, zxv_number((double)i));
    Value dest = zx_get(sp, "dest"), def = zx_get(sp, "default");
    if (!zx_equal(def, "==SUPPRESS==") && zx_equal(zx_get(ns, dest), zx_undefined())) {
      if (py_absent(def) && zx_truth(zx_get(sp, "positional")) &&
          zx_equal(zx_get(sp, "nargs"), "*")) {
        def = zx_array();
      }
      zx_set(ns, dest, def);
    }
    if (zxv_truth(zxv_get(sp, zxv_string("positional")))) {
      zxv_set(pos_specs, zxv_number((double)pos_count++), sp);
    }
  }
  zx_value unknown = zxv_array();
  zx_value seen = zxv_object();
  size_t argc = (size_t)zxv_length(argv), pos_idx = 0;
  zx_value subs = zxv_get(self, zxv_string("_subs"));
  if (mixed && !py_absent(subs)) {
    py_throw("TypeError", "intermixed parsing does not support subparsers");
  }
  int positional_only = 0;
  for (size_t i = 0; i < argc; i++) {
    zx_value tok_v = zxv_get(argv, zxv_number((double)i));
    char *tok = py_cstr(tok_v, NULL);
    if (!positional_only && !strcmp(tok, "--")) {
      positional_only = 1;
      free(tok);
      continue;
    }
    if (!positional_only && ap_is_option(tok_v)) {
      char *eq = strchr(tok, '=');
      zx_value eq_val = zxv_undefined();
      if (eq) {
        *eq = 0;
        eq_val = zxv_string(eq + 1);
      }
      zx_value sp = find_option_spec(specs, tok);
      if (py_absent(sp)) {
        zxv_set(unknown, zxv_number(zxv_length(unknown)), tok_v);
        free(tok);
        continue;
      }
      int negative = !strncmp(tok, "--no-", 5);
      free(tok);
      zx_value dest = zxv_get(sp, zxv_string("dest"));
      zx_value act = zxv_get(sp, zxv_string("action"));
      zxv_set(seen, dest, zxv_boolean(1));
      if (zx_equal(act, "help")) {
        ap_write(ap_format_help(self, args), stdout);
        return ap_exit(self, zx_array());
      } else if (zx_equal(act, "boolean")) {
        zx_set(ns, dest, zx_bool(!negative));
      } else if (zx_equal(act, "store_const")) {
        zx_set(ns, dest, zx_get(sp, "const"));
      } else if (zxv_equal(act, zxv_string("store_true"))) {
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
        // Appending must not mutate the default shared by subsequent parses.
        arr = zxv_is_array(arr) ? zx_method(arr, "slice") : zx_array();
        zxv_set(ns, dest, arr);
        zxv_set(arr, zxv_number(zxv_length(arr)), convert_arg_value(sp, val_raw));
      } else {
        zx_value nargs_v = zxv_get(sp, zxv_string("nargs"));
        if (zx_equal(nargs_v, "?") || zx_equal(nargs_v, "+") ||
            zx_equal(nargs_v, "*")) {
          Value values = zx_array();
          if (!py_absent(eq_val)) {
            zx_method(values, "push", convert_arg_value(sp, eq_val));
          }
          while (i + 1 < argc && py_absent(eq_val)) {
            Value next = zx_get(argv, i + 1);
            if (ap_is_option(next)) {
              break;
            }
            zx_method(values, "push", convert_arg_value(sp, next));
            i++;
            if (zx_equal(nargs_v, "?")) {
              break;
            }
          }
          if (!zx_length(values) && zx_equal(nargs_v, "+")) {
            py_throw("ArgumentError", "expected at least one argument");
          }
          zx_set(ns, dest,
                 zx_equal(nargs_v, "?")
                     ? (zx_length(values) ? zx_get(values, 0) : zx_get(sp, "const"))
                     : values);
        } else if (zxv_is_number(nargs_v)) {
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
        if (!zx_equal(zx_get(subs, "dest"), "==SUPPRESS==")) {
          zx_set(ns, zx_get(subs, "dest"), tok_v);
        }
        zx_value rem = zxv_array();
        for (size_t j = i + 1; j < argc; j++) {
          zxv_set(rem, zxv_number((double)(j - i - 1)),
                  zxv_get(argv, zxv_number((double)j)));
        }
        zx_value sub_ns = parse_impl(sub_p, zxv_list(rem), allow_unknown, 0);
        zx_value sub_target = allow_unknown ? zxv_get(sub_ns, zxv_number(0)) : sub_ns;
        zx_value sk = zxv_keys(sub_target);
        for (size_t j = 0; j < (size_t)zxv_length(sk); j++) {
          zx_value k = zxv_get(sk, zxv_number((double)j));
          if (!zx_equal(k, "__str__") && !zx_equal(k, "__repr__")) {
            zxv_set(ns, k, zxv_get(sub_target, k));
          }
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
      zxv_set(unknown, zxv_number(zxv_length(unknown)), tok_v);
      continue;
    }
    zx_value sp = zxv_get(pos_specs, zxv_number((double)pos_idx++));
    zx_value dest = zxv_get(sp, zxv_string("dest"));
    zx_value nargs_v = zxv_get(sp, zxv_string("nargs"));
    zxv_set(seen, dest, zxv_boolean(1));
    if (zx_equal(nargs_v, "*") || zx_equal(nargs_v, "+") || zx_equal(nargs_v, "...") ||
        zxv_is_number(nargs_v)) {
      zx_value list = mixed ? zx_get(ns, dest) : zx_null();
      if (!zxv_is_array(list)) {
        list = zx_array();
      }
      zx_method(list, "push", convert_arg_value(sp, tok_v));
      int rest = zx_equal(nargs_v, "...");
      int limit = zxv_is_number(nargs_v) ? (int)zx_number(nargs_v) : -1;
      while (i + 1 < argc) {
        Value next = zx_get(argv, i + 1);
        if (!rest && !positional_only && zx_equal(next, "--")) {
          positional_only = 1;
          i++;
          continue;
        }
        if (zx_length(list) == limit ||
            (ap_is_option(next) && !rest && !positional_only)) {
          break;
        }
        zxv_set(list, zxv_number(zxv_length(list)),
                convert_arg_value(sp, zxv_get(argv, zxv_number((double)(++i)))));
      }
      if (limit >= 0 && zx_length(list) < limit) {
        py_throw("ArgumentError", "expected more arguments");
      }
      zxv_set(ns, dest, list);
      if (mixed && limit < 0 && pos_idx == pos_count) {
        pos_idx--;
      }
    } else {
      zxv_set(ns, dest, convert_arg_value(sp, tok_v));
    }
  }
  Value missing = zx_array();
  for (size_t i = 0; i < slen; i++) {
    zx_value sp = zxv_get(specs, zxv_number((double)i));
    zx_value dest = zxv_get(sp, zxv_string("dest"));
    int req = zxv_truth(zxv_get(sp, zxv_string("required")));
    int pos_req = zxv_truth(zxv_get(sp, zxv_string("positional"))) &&
                  !zxv_equal(zxv_get(sp, zxv_string("nargs")), zxv_string("?")) &&
                  !zxv_equal(zxv_get(sp, zxv_string("nargs")), zxv_string("*"));
    if ((req || pos_req) && !zxv_truth(zxv_get(seen, dest))) {
      zx_method(missing, "push",
                pos_req ? dest : zx_method(zx_get(sp, "names"), "join", "/"));
    } else if (!zx_truth(zx_get(seen, dest)) && zxv_is_string(zx_get(ns, dest)) &&
               zx_equal(zx_get(ns, dest), zx_get(sp, "default"))) {
      zx_set(ns, dest, convert_arg_value(sp, zx_get(ns, dest)));
    }
  }
  if (zx_length(missing)) {
    parse_error(self, zx_join("the following arguments are required: ",
                              zx_method(missing, "join", ", ")));
  }
  if (!allow_unknown && zx_length(unknown)) {
    parse_error(self,
                zx_join("unrecognized arguments: ", zx_method(unknown, "join", " ")));
  }
  Value groups = zx_get(self, "_exclusive");
  for (int i = 0; i < zx_length(groups); i++) {
    Value group = zx_get(groups, i), members = zx_get(group, "members");
    int count = 0;
    for (int j = 0; j < zx_length(members); j++) {
      if (zx_truth(zx_get(seen, zx_get(zx_get(members, j), "dest")))) {
        count++;
      }
    }
    if (count > 1) {
      parse_error(self, zx("mutually exclusive arguments"));
    }
    if (!count && zx_truth(zx_get(group, "required"))) {
      parse_error(self, zx("one of the arguments is required"));
    }
  }
  return allow_unknown ? py_tuple_from_array(zxv_list(ns, unknown)) : ns;
}

static zx_value ap_parse_args(zx_value self, zx_value args) {
  return parse_impl(self, args, 0, 0);
}

static zx_value ap_parse_known_args(zx_value self, zx_value args) {
  return parse_impl(self, args, 1, 0);
}

static Value ap_group_add(Value group, Value args) {
  Value sp = ap_add_argument(zx_get(group, "_parser"), args);
  if (zx_truth(zx_get(group, "exclusive"))) {
    zx_set(sp, "_exclusive", group);
    zx_method(zx_get(group, "members"), "push", sp);
  } else {
    zx_set(sp, "_group", group);
  }
  return sp;
}

static Value ap_group(Value ctx, Value args) {
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  Value parser = zx_get(ctx, "parser");
  int exclusive = zx_truth(zx_get(ctx, "exclusive"));
  Value group =
      zx_props("_parser", parser, "exclusive", zx_bool(exclusive), "members",
               zx_array(), "required", py_arg(args, 0, 0, kw, "required", zx_bool(0)));
  zx_set(group, "add_argument", zxv_bind(ap_group_add, group));
  zx_set(group, "title", py_arg(args, n, 0, kw, "title", zx_null()));
  zx_set(group, "description", py_arg(args, n, 1, kw, "description", zx_null()));
  zx_method(zx_get(parser, exclusive ? "_exclusive" : "_groups"), "push", group);
  return group;
}

static Value ap_mixed(Value self, Value args) {
  return parse_impl(self, args, 0, 1);
}

static Value ap_known_mixed(Value self, Value args) {
  return parse_impl(self, args, 1, 1);
}

static Value ap_make_parser(Value prog, Value desc, Value epilog, Value kw) {
  Value groups =
      zx_list(zx_props("title", "positional arguments"), zx_props("title", "options"));
  Value obj =
      zx_props("prog", prog, "description", desc, "epilog", epilog, "_specs",
               zx_array(), "_subs", zx_null(), "_groups", groups, "_exclusive",
               zx_array(), "_registries", zx_object(), "_defaults", zx_object());
  Value fmt = py_arg(zx_array(), 0, 0, kw, "formatter_class", zx_null());
  if (!py_absent(fmt)) {
    zx_set(obj, "_style", zx_get(zx_call(fmt, prog), "_style"));
  }
  zx_set(obj, "usage", py_arg(zx_array(), 0, 0, kw, "usage", zx_null()));
  zx_set(obj, "add_argument", zxv_bind(ap_add_argument, obj));
  zx_set(obj, "add_subparsers", zxv_bind(ap_add_subparsers, obj));
  zx_set(obj, "exit_on_error",
         py_arg(zx_array(), 0, 0, kw, "exit_on_error", zx_bool(1)));
  zx_set(obj, "parse_args", zxv_bind(ap_parse_args, obj));
  zx_set(obj, "parse_known_args", zxv_bind(ap_parse_known_args, obj));
  zx_set(obj, "parse_intermixed_args", zxv_bind(ap_mixed, obj));
  zx_set(obj, "parse_known_intermixed_args", zxv_bind(ap_known_mixed, obj));
  zx_set(obj, "format_usage", zxv_bind(ap_format_usage, obj));
  zx_set(obj, "format_help", zxv_bind(ap_format_help, obj));
  zx_set(obj, "print_usage",
         zxv_bind(ap_print, zx_props("parser", obj, "help", zx_bool(0))));
  zx_set(obj, "print_help",
         zxv_bind(ap_print, zx_props("parser", obj, "help", zx_bool(1))));
  zx_set(obj, "add_argument_group",
         zxv_bind(ap_group, zx_props("parser", obj, "exclusive", zx_bool(0))));
  zx_set(obj, "add_mutually_exclusive_group",
         zxv_bind(ap_group, zx_props("parser", obj, "exclusive", zx_bool(1))));
  zx_set(obj, "error", zxv_bind(ap_error, obj));
  zx_set(obj, "exit", zxv_bind(ap_exit, obj));
  zx_set(obj, "get_default", zxv_bind(ap_get_default, obj));
  zx_set(obj, "set_defaults", zxv_bind(ap_defaults, obj));
  zx_set(obj, "register", zxv_bind(ap_register, obj));
  zx_set(obj, "convert_arg_line_to_args", zxv_bind(ap_line, obj));
  if (zx_truth(py_arg(zx_array(), 0, 0, kw, "add_help", zx_bool(1)))) {
    ap_add_argument(obj, zx_list("-h", "--help",
                                 zx_props("action", "help", "help",
                                          "show this help message and exit", "default",
                                          "==SUPPRESS==")));
  }
  return obj;
}

static Value parser_ctor(Value ctx, Value args) {
  (void)ctx;
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  Value prog = py_arg(args, n, 0, kw, "prog", zx("ziran"));
  Value desc = py_arg(args, n, 2, kw, "description", zx_null()),
        epilog = py_arg(args, n, 3, kw, "epilog", zx_null());
  Value self = ap_make_parser(prog, desc, epilog, kw);
  if (n > 1) {
    zx_set(self, "usage", zx_get(args, 1));
  }
  return self;
}

static void zx_module_init(void) {
  zxv_export("ArgumentParser", zxv_bind(parser_ctor, zx_undefined()),
             "(options?: any) => any");
  zxv_export("Namespace", zxv_bind(namespace_ctor, zx_undefined()),
             "(fields?: any) => any");
  zxv_export("FileType", zxv_bind(file_type, zx_null()),
             "(mode?: string, bufsize?: number, encoding?: string, errors?: string) => "
             "(path: string) => any");
  zxv_export("ArgumentError", zxv_bind(ap_exception, zx("ArgumentError")),
             "(argument: any, message: string) => any");
  zxv_export("ArgumentTypeError", zxv_bind(ap_exception, zx("ArgumentTypeError")),
             "(message: string) => any");
  zxv_export("Action", zxv_bind(ap_action, zx_bool(0)),
             "(options: string[], dest: string, ...args: any[]) => any");
  zxv_export("BooleanOptionalAction", zxv_bind(ap_action, zx_bool(1)),
             "(options: string[], dest: string, ...args: any[]) => any");
  zxv_export("HelpFormatter", zxv_bind(formatter, zx("normal")),
             "(prog: string) => any");
  zxv_export("RawTextHelpFormatter", zxv_bind(formatter, zx("text")),
             "(prog: string) => any");
  zxv_export("RawDescriptionHelpFormatter", zxv_bind(formatter, zx("raw")),
             "(prog: string) => any");
  zxv_export("MetavarTypeHelpFormatter", zxv_bind(formatter, zx("type")),
             "(prog: string) => any");
  zxv_export("ArgumentDefaultsHelpFormatter", zxv_bind(formatter, zx("defaults")),
             "(prog: string) => any");
  zxv_export("SUPPRESS", zx("==SUPPRESS=="), "string");
  zxv_export("PARSER", zx("A..."), "string");
  zxv_export("OPTIONAL", zx("?"), "string");
  zxv_export("ZERO_OR_MORE", zx("*"), "string");
  zxv_export("ONE_OR_MORE", zx("+"), "string");
  zxv_export("REMAINDER", zx("..."), "string");
}
