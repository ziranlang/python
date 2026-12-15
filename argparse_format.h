/* Help renders the same argument specifications used by the parser. */
static Value ap_fold(Value text) {
  Value words = zx_array();
  size_t n = zx_length(text);
  for (size_t i = 0; i < n;) {
    if (zx_char_code(text, i) <= 32) {
      i++;
      continue;
    }
    size_t start = i++;
    while (i < n && zx_char_code(text, i) > 32) {
      i++;
    }
    zx_method(words, "push", zx_method(text, "slice", start, i));
  }
  return zx_method(words, "join", " ");
}

static Value ap_description(Value format, Value text) {
  if (py_absent(text) || zx_equal(text, "==SUPPRESS==")) {
    return zx("");
  }
  return zx_equal(format, "raw") || zx_equal(format, "text") ? text : ap_fold(text);
}

static Value fmt_text(Value self, Value args) {
  Value text = ap_description(zx_get(self, "_style"), zx_get(args, 0));
  if (zx_truth(text)) {
    zx_method(zx_get(self, "_parts"), "push", text);
  }
  return zx_null();
}

static Value fmt_help(Value self, Value args) {
  (void)args;
  Value parts = zx_get(self, "_parts");
  return zx_length(parts) ? zx_join(zx_method(parts, "join", "\n\n"), "\n") : zx("");
}

static Value formatter(Value style, Value args) {
  Value kw;
  size_t n = ap_split_opts(args, &kw);
  Value obj = zx_props("_style", style, "_parts", zx_array(), "_prog",
                       py_require_arg(args, n, 0, kw, "prog"));
  zx_set(obj, "add_text", zxv_bind(fmt_text, obj));
  zx_set(obj, "format_help", zxv_bind(fmt_help, obj));
  return obj;
}

static Value ap_label(Value self, Value sp, int usage) {
  Value names = zx_get(sp, "names"), act = zx_get(sp, "action"),
        dest = zx_get(sp, "dest");
  int pos = zx_truth(zx_get(sp, "positional"));
  Value label =
      pos ? zx("") : (usage ? zx_get(names, 0) : zx_method(names, "join", ", "));
  if (ap_no_value(act)) {
    return zx_equal(act, "boolean") ? zx_method(names, "join", usage ? " | " : ", ")
                                    : label;
  }
  Value metavar = zx_get(sp, "metavar");
  Value choices = zx_get(sp, "choices");
  if (py_absent(metavar) && !py_absent(choices)) {
    metavar = zx_join("{", zx_method(py_to_array(choices), "join", ","), "}");
  }
  if (py_absent(metavar)) {
    Value type = zx_get(sp, "type");
    if (zx_equal(zx_get(self, "_style"), "type") && !py_absent(type)) {
      metavar = zxv_is_string(type) ? type : zx_get(type, "__name__");
      if (py_absent(metavar)) {
        metavar = zx_get(type, "name");
      }
    }
    if (py_absent(metavar)) {
      metavar = pos ? dest : zx_method(dest, "toUpperCase");
    }
  }
  Value nargs = zx_get(sp, "nargs");
  if (usage || !pos) {
    if (zx_equal(nargs, "?")) {
      metavar = zx_join("[", metavar, "]");
    } else if (zx_equal(nargs, "*")) {
      metavar = zx_join("[", metavar, " ...]");
    } else if (zx_equal(nargs, "+")) {
      metavar = zx_join(metavar, " [", metavar, " ...]");
    } else if (zx_equal(nargs, "...")) {
      metavar = zx("...");
    } else if (zxv_is_number(nargs)) {
      Value token = metavar;
      for (int i = 1; i < zx_number(nargs); i++) {
        metavar = zx_join(metavar, " ", token);
      }
    }
  }
  return pos ? metavar : zx_join(label, " ", metavar);
}

static Value spaces(int n) {
  Value s = zx("");
  while (n-- > 0) {
    s = zx_join(s, " ");
  }
  return s;
}

/* Reserve two terminal columns as Python's HelpFormatter does. Keep each
 * option and its metavariables together when wrapping the usage line. */
static Value usage_lines(Value parts) {
  const char *columns = getenv("COLUMNS");
  int width = columns ? atoi(columns) : 0;
  width = width > 0 ? width - 2 : 78;
  Value line = zx_get(parts, 0), out = zx("");
  int indent = (int)zx_length(line) + 1;
  if (indent > width * 3 / 4) {
    indent = 7;
  }
  for (int i = 1; i < zx_length(parts); i++) {
    Value part = zx_get(parts, i);
    if ((int)(zx_length(line) + 1 + zx_length(part)) > width) {
      out = zx_join(out, line, "\n");
      line = zx_join(spaces(indent), part);
    } else {
      line = zx_join(line, " ", part);
    }
  }
  return zx_join(out, line, "\n");
}

static Value ap_format_usage(Value self, Value args) {
  (void)args;
  Value prog = zx_get(self, "prog"), custom = zx_get(self, "usage");
  if (zx_equal(custom, "==SUPPRESS==")) {
    return zx("");
  }
  if (!py_absent(custom)) {
    return zx_join("usage: ", zx_method(custom, "replace", "%(prog)s", prog), "\n");
  }
  Value parts = zx_list(zx_join("usage: ", prog)), specs = zx_get(self, "_specs");
  for (int pos = 0; pos < 2; pos++) {
    for (int i = 0; i < zx_length(specs); i++) {
      Value sp = zx_get(specs, i);
      if (zx_truth(zx_get(sp, "positional")) != pos ||
          zx_equal(zx_get(sp, "help"), "==SUPPRESS==")) {
        continue;
      }
      Value group = zx_get(sp, "_exclusive"), label = ap_label(self, sp, 1);
      if (!py_absent(group)) {
        Value members = zx_get(group, "members");
        if (!zx_equal(zx_get(members, 0), sp)) {
          continue;
        }
        for (int j = 1; j < zx_length(members); j++) {
          label = zx_join(label, " | ", ap_label(self, zx_get(members, j), 1));
        }
        label = zx_truth(zx_get(group, "required")) ? zx_join("(", label, ")")
                                                    : zx_join("[", label, "]");
      } else if (!pos && !zx_truth(zx_get(sp, "required"))) {
        label = zx_join("[", label, "]");
      }
      zx_method(parts, "push", label);
    }
  }
  Value subs = zx_get(self, "_subs");
  if (!py_absent(subs)) {
    zx_method(
        parts, "push",
        zx_join("{", zx_method(zxv_keys(zx_get(subs, "_map")), "join", ","), "} ..."));
  }
  return usage_lines(parts);
}

static Value ap_format_help(Value self, Value args) {
  Value out = ap_format_usage(self, args), style = zx_get(self, "_style");
  Value desc = ap_description(style, zx_get(self, "description"));
  if (zx_truth(desc)) {
    out = zx_join(out, "\n", desc, "\n");
  }
  Value specs = zx_get(self, "_specs"), groups = zx_get(self, "_groups"),
        labels = zx_array();
  int col = 4;
  for (int i = 0; i < zx_length(specs); i++) {
    Value spec = zx_get(specs, i), label = ap_label(self, spec, 0);
    zx_set(labels, i, label);
    int w = (int)zx_length(label) + 4;
    if (w > col && !zx_equal(zx_get(spec, "help"), "==SUPPRESS==")) {
      col = w > 24 ? 24 : w;
    }
  }
  for (int g = 0; g < zx_length(groups); g++) {
    Value group = zx_get(groups, g), body = zx("");
    for (int i = 0; i < zx_length(specs); i++) {
      Value sp = zx_get(specs, i), help = zx_get(sp, "help");
      if (!zx_equal(zx_get(sp, "_group"), group) || zx_equal(help, "==SUPPRESS==")) {
        continue;
      }
      Value label = zx_get(labels, i);
      body = zx_join(body, "  ", label);
      if (zx_truth(help)) {
        int gap = col - 2 - (int)zx_length(label);
        if (gap < 2) {
          body = zx_join(body, "\n");
          gap = col;
        }
        Value def = zx_get(sp, "default");
        Value desc = py_absent(def)              ? zx("None")
                     : zx_equal(def, zx_bool(1)) ? zx("True")
                     : zx_equal(def, zx_bool(0)) ? zx("False")
                                                 : zx_text(def);
        if (zx_equal(style, "defaults") && !zx_equal(def, "==SUPPRESS==") &&
            !zx_truth(zx_get(sp, "positional")) &&
            !zx_truth(zx_method(help, "includes", "%(default)s"))) {
          help = zx_join(help, " (default: ", desc, ")");
        }
        help = zx_method(help, "replace", "%(default)s", desc);
        help = zx_equal(style, "text") ? zx_method(zx_method(help, "split", "\n"),
                                                   "join", zx_join("\n", spaces(col)))
                                       : ap_fold(help);
        body = zx_join(body, spaces(gap), help);
      }
      body = zx_join(body, "\n");
    }
    if (zx_truth(body)) {
      out = zx_join(out, "\n", zx_get(group, "title"), ":\n");
      Value description = ap_description(style, zx_get(group, "description"));
      if (zx_truth(description)) {
        out = zx_join(out, "  ", description, "\n\n");
      }
      out = zx_join(out, body);
    }
  }
  Value epilog = ap_description(style, zx_get(self, "epilog"));
  if (zx_truth(epilog)) {
    out = zx_join(out, "\n", epilog, "\n");
  }
  return out;
}

static void ap_write(Value text, FILE *stream) {
  char *s = py_cstr(text, NULL);
  fputs(s, stream);
  free(s);
  fflush(stream);
}

static Value ap_print(Value ctx, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value file = py_arg(args, n, 0, kw, "file", zx_null());
  Value self = zx_get(ctx, "parser");
  Value out = zx_truth(zx_get(ctx, "help")) ? ap_format_help(self, args)
                                            : ap_format_usage(self, args);
  if (py_absent(file)) {
    ap_write(out, stdout);
  } else {
    zx_method(file, "write", out);
  }
  return zx_null();
}

static Value ap_exit(Value self, Value args) {
  (void)self;
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value status = py_arg(args, n, 0, kw, "status", zx(0)),
        message = py_arg(args, n, 1, kw, "message", zx_null());
  if (zx_truth(message)) {
    ap_write(message, stderr);
  }
  zxv_throw(zx_props("kind", "SystemExit", "message", zx_text(status), "code", status));
  return zx_null();
}

static Value ap_error(Value self, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value message = py_require_arg(args, n, 0, kw, "message");
  ap_write(ap_format_usage(self, args), stderr);
  return ap_exit(self,
                 zx_list(2, zx_join(zx_get(self, "prog"), ": error: ", message, "\n")));
}
