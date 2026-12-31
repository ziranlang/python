/* The fcntl, resource, select and socket adapters supply the positional signature and
 * defaults.
 */
static Value os_file_control(Value op, Value args) {
  return zx_call(OS_FS, "descriptor", op, args);
}

/* os and posix share the same dictionaries. CPython resolves a symbolic
 * key in the live dictionary, then uses the resulting Linux ABI number. */
static Value os_confstr_names, os_pathconf_names, os_sysconf_names;

static int os_configuration_key(Value name, Value names) {
  if (zxv_is_string(name)) {
    name = zx_method(names, "get", name);
    if (zx_equal(name, zx_undefined())) {
      py_throw("ValueError", "unrecognized configuration name");
    }
  }
  if ((!py_is_real(name) || py_is_float(name)) &&
      !zx_equal(zxv_typeof(name), "bigint")) {
    py_throw("TypeError", "configuration names must be strings or integers");
  }
  return wait_integer(name);
}

static const OsSelector *os_selector(Value name, Value names, const OsSelector *table,
                                     size_t n) {
  int key = os_configuration_key(name, names);
  for (size_t i = 0; i < n; i++) {
    if (key == table[i].key) {
      return table + i;
    }
  }
  return NULL;
}

static Value os_system_limit(Value name) {
  const OsSelector *entry = os_selector(name, os_sysconf_names, sysconf_names,
                                        sizeof sysconf_names / sizeof *sysconf_names);
  if (entry && entry->selector == OS_FIXED_LIMIT) {
    return zx(entry->limit);
  }
  if (entry && entry->selector == OS_SIGNAL_STACK) {
    py_throw("NotImplementedError",
             "SC_MINSIGSTKSZ requires the host signal frame size");
  }
  return zx_call(OS_FS, "descriptor", "sysconf",
                 zx_list(entry ? entry->selector : OS_NO_SELECTOR));
}

/* Normalize calls using the generated CPython positional and keyword rules. */
static Value os_descriptor(Value index, Value args) {
  const OsSignature *sig =
      &descriptor_signatures[(int)zx_number(py_numeric_payload(index))];
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (!sig->positional && !sig->named) {
    if (!py_absent(kw) && zx_length(zxv_keys(kw))) {
      py_throw_val("TypeError",
                   zx_join("posix.", sig->name, "() takes no keyword arguments"));
    }
    if (n) {
      py_throw_val("TypeError", zx_join("posix.", sig->name, "() takes no arguments (",
                                        py_digits(n), " given)"));
    }
  }
  if (n > sig->positional) {
    py_throw("TypeError", "too many positional arguments");
  }
  int only = 0;
  while (only < sig->named && !sig->keys[only]) {
    only++;
  }
  py_validate_keywords(kw, n > only ? n - only : 0, sig->keys + only,
                       sig->named - only);
  Value fields = zx_array();
  int count = sig->named ? sig->named : sig->positional;
  for (int i = 0; i < count; i++) {
    const char *key = sig->named ? sig->keys[i] : NULL;
    Value field = i < sig->required ? py_require_arg(args, n, i, kw, key)
                                    : py_arg(args, n, i, kw, key, zx_undefined());
    zxv_append(fields, field);
  }
  Value op = zx(sig->name);
  if (zx_equal(op, "sched_setparam") || zx_equal(op, "sched_setscheduler")) {
    int index = count - 1;
    Value param = zx_get(fields, index);
    if (py_absent(param) || py_absent(os_scheduler_record) ||
        !zx_equal(zx_get(param, "$type"), os_scheduler_record)) {
      py_throw("TypeError", "must have a sched_param object");
    }
    zx_set(fields, index, zx_get(param, "sched_priority"));
  }
  if (zx_equal(op, "confstr")) {
    return os_confstr(os_configuration_key(zx_get(fields, 0), os_confstr_names));
  }
  if (zx_equal(op, "putenv") || zx_equal(op, "unsetenv")) {
    return os_change_environment(op, fields);
  }
  if (zx_equal(op, "sysconf")) {
    return os_system_limit(zx_get(fields, 0));
  }
  if (zx_equal(op, "pathconf") || zx_equal(op, "fpathconf")) {
    Value path = zx_get(fields, 0);
    if (zx_equal(op, "pathconf")) {
      if (py_is_real(path) || zx_equal(zxv_typeof(path), "bigint") ||
          (!py_absent(path) && !py_absent(zx_get(path, "__index__")))) {
        zx_set(fields, 0, wait_integer(path));
      } else {
        if (!zxv_is_string(path) && !py_is_bytes(path) &&
            (py_absent(path) || py_absent(zx_get(path, "__fspath__")))) {
          py_throw_val("TypeError", zx_join("pathconf: path should be string, bytes, "
                                            "os.PathLike or integer, not ",
                                            py_type_name(path)));
        }
        zx_set(fields, 0, os_filename(path));
      }
    }
    const OsSelector *entry =
        os_selector(zx_get(fields, 1), os_pathconf_names, pathconf_names,
                    sizeof pathconf_names / sizeof *pathconf_names);
    zx_set(fields, 1, entry ? entry->selector : OS_NO_SELECTOR);
  }
  if (zx_equal(op, "chown") || zx_equal(op, "lchown") || zx_equal(op, "statvfs")) {
    Value path = zx_get(fields, 0);
    int link = zx_equal(op, "lchown");
    if (!link && ((py_is_real(path) && !py_is_float(path)) ||
                  zx_equal(zxv_typeof(path), "bigint") ||
                  (!py_absent(path) && !py_absent(zx_get(path, "__index__"))))) {
      zx_set(fields, 0, os_integer(path, 1));
    } else {
      if (!zxv_is_string(path) && !py_is_bytes(path) &&
          (py_absent(path) || py_absent(zx_get(path, "__fspath__")))) {
        py_throw_val(
            "TypeError",
            zx_join(
                op,
                link ? ": path should be string, bytes or os.PathLike, not "
                     : ": path should be string, bytes, os.PathLike or integer, not ",
                py_type_name(path)));
      }
      zx_set(fields, 0, os_filename(path));
    }
  }
  if (zx_equal(op, "getxattr") || zx_equal(op, "setxattr") ||
      zx_equal(op, "listxattr") || zx_equal(op, "removexattr")) {
    Value path = zx_get(fields, 0);
    int list = zx_equal(op, "listxattr");
    if (!zxv_is_number(path)) {
      zx_set(fields, 0, list && py_absent(path) ? zx(".") : os_filename(path));
    }
    if (!list) {
      zx_set(fields, 1, os_filename(zx_get(fields, 1)));
    }
    return zx_call(OS_FS, "xattr", op, fields);
  }
  if (zx_equal(op, "open") || zx_equal(op, "access") || zx_equal(op, "memfd_create") ||
      zx_equal(op, "mkfifo") || zx_equal(op, "mknod") ||
      (zx_equal(zx(sig->name), "truncate") && !zxv_is_number(zx_get(fields, 0)))) {
    zx_set(fields, 0, os_filename(zx_get(fields, 0)));
  }
  Value result = zx_call(OS_FS, "descriptor", sig->name, fields);
  if (zx_equal(op, "statvfs") || zx_equal(op, "fstatvfs")) {
    return zx_call(os_volume_record, result);
  }
  if (zx_equal(op, "get_terminal_size")) {
    return zx_call(os_terminal_record, result);
  }
  if (zx_equal(op, "sched_getparam")) {
    return zx_call(os_scheduler_record, result);
  }
  if (zx_equal(op, "sched_rr_get_interval")) {
    return py_float(index, zx_number(result));
  }
  if (zx_equal(op, "uname")) {
    return zx_call(os_uname_record, result);
  }
  if (zx_equal(op, "getloadavg") || zx_equal(op, "times")) {
    for (size_t i = 0; i < zx_length(result); i++) {
      zx_set(result, i, py_float(index, zx_number(zx_get(result, i))));
    }
    return zx_equal(op, "times") ? zx_call(os_times_record, result)
                                 : py_tuple_from_array(result);
  }
  if (zx_equal(op, "timerfd_gettime") || zx_equal(op, "timerfd_settime")) {
    return py_tuple_from_array(zx_list(py_float(index, zx_number(zx_get(result, 0))),
                                       py_float(index, zx_number(zx_get(result, 1)))));
  }
  return result;
}

/* The Python binding owns its float prototype. Typed imports keep primitive
 * numbers and never see a factory from a different module. */
static Value os_numeric(Value unused, Value args) {
  (void)unused;
  Value result = zx_object();
  for (size_t i = 0; i < sizeof descriptor_signatures / sizeof *descriptor_signatures;
       i++) {
    const char *name = descriptor_signatures[i].name;
    if (!strcmp(name, "timerfd_gettime") || !strcmp(name, "timerfd_settime") ||
        !strcmp(name, "sched_rr_get_interval") || !strcmp(name, "getloadavg") ||
        !strcmp(name, "times")) {
      Value context = py_numeric_context(zx_get(args, 0), zx(i));
      zx_set(result, name, zxv_bind(os_descriptor, context));
    }
  }
  return result;
}

static Value os_spawn_actions(Value source) {
  Value actions = py_absent(source) ? zx_array() : py_to_array(source);
  for (size_t i = 0; i < zx_length(actions); i++) {
    Value item = zx_get(actions, i);
    if (!zxv_is_array(item) || !zx_truth(zx_get(item, "$tuple")) || !zx_length(item)) {
      py_throw("TypeError", "Each file_actions element must be a non-empty tuple");
    }
    int kind = wait_integer(zx_get(item, 0));
    if (kind < 0 || kind > 3) {
      py_throw("TypeError", "Unknown file_actions identifier");
    }
    if (zx_length(item) != (kind == 0 ? 5 : kind == 2 ? 3 : 2)) {
      const char *name = kind == 0   ? "open"
                         : kind == 1 ? "close"
                         : kind == 2 ? "dup2"
                                     : "closefrom";
      py_throw_val("TypeError", zx_join("A ", name, " file_action tuple must have ",
                                        kind == 0   ? "5"
                                        : kind == 2 ? "3"
                                                    : "2",
                                        " elements"));
    }
    if (kind == 3) {
      py_throw("NotImplementedError", "POSIX_SPAWN_CLOSEFROM is unavailable");
    }
    Value action = zx_list(kind, wait_integer(zx_get(item, 1)));
    for (size_t j = 2; j < zx_length(item); j++) {
      Value v = zx_get(item, j);
      zxv_append(action, kind == 0 && j == 2 ? os_env_operand(v) : zx(wait_integer(v)));
    }
    zx_set(actions, i, action);
  }
  return actions;
}

static Value os_spawn_environment(Value env) {
  if (py_absent(env)) {
    return zx_null();
  }
  Value pairs;
  if (py_is_map(env)) {
    pairs = py_map_entries(env);
  } else {
    if (py_absent(zx_get(env, "keys")) || py_absent(zx_get(env, "__getitem__"))) {
      py_throw("TypeError", "environment must be a mapping object");
    }
    pairs = py_to_array(zx_method(env, "keys"));
    for (size_t i = 0; i < zx_length(pairs); i++) {
      Value key = zx_get(pairs, i);
      zx_set(pairs, i, zx_list(key, zx_method(env, "__getitem__", key)));
    }
  }
  for (size_t i = 0; i < zx_length(pairs); i++) {
    Value pair = zx_get(pairs, i);
    Value key = os_env_operand(zx_get(pair, 0));
    if (zx_number(zx_method(key, "indexOf", "=", 1)) >= 0) {
      py_throw("ValueError", "illegal environment variable name");
    }
    zx_set(pairs, i, zx_join(key, "=", os_env_operand(zx_get(pair, 1))));
  }
  return pairs;
}

static Value os_spawn_argv(Value argv) {
  argv = py_to_array(argv);
  for (size_t i = 0; i < zx_length(argv); i++) {
    zx_set(argv, i, os_env_operand(zx_get(argv, i)));
  }
  return argv;
}

/* Finish Python conversions before the descriptor provider allocates the
 * native argument vectors and file actions. */
static Value os_spawn(Value op, Value args) {
  static const char *const keys[] = {"file_actions", "setpgroup", "resetids", "setsid",
                                     "setsigmask",   "setsigdef", "scheduler"};
  Value kw;
  size_t n = py_split_args(args, &kw);
  if (n != 3) {
    py_throw("TypeError", "expected three positional arguments");
  }
  py_validate_keywords(kw, 0, keys, 7);
  Value path = os_filename(zx_get(args, 0)), text = os_env_operand(path);
  Value argv = zx_get(args, 1);
  if (!zxv_is_array(argv)) {
    py_throw_val("TypeError", zx_join(op, ": argv must be a tuple or list"));
  }
  if (!zx_length(argv)) {
    py_throw_val("ValueError", zx_join(op, ": argv must not be empty"));
  }
  argv = os_spawn_argv(argv);
  if (!zx_length(zx_get(argv, 0))) {
    py_throw_val("ValueError", zx_join(op, ": argv first element cannot be empty"));
  }
  Value env = os_spawn_environment(zx_get(args, 2));
  Value options = zx_object();
  for (int i = 0; i < 7; i++) {
    Value v = py_arg(args, n, 3 + i, kw, keys[i], zx_undefined());
    if (zx_equal(v, zx_undefined())) {
      continue;
    }
    if (!strcmp(keys[i], "file_actions")) {
      v = os_spawn_actions(v);
    } else if (!strcmp(keys[i], "setpgroup")) {
      v = zx(wait_integer(v));
    } else if (!strcmp(keys[i], "resetids") || !strcmp(keys[i], "setsid")) {
      v = zx(py_truth(v));
    } else if (!strcmp(keys[i], "setsigmask") || !strcmp(keys[i], "setsigdef")) {
      if (py_absent(v)) {
        py_throw("TypeError", "'NoneType' object is not iterable");
      }
      v = py_to_array(v);
      for (size_t j = 0; j < zx_length(v); j++) {
        int number = wait_integer(zx_get(v, j));
        if (number < 1 || number > 64) {
          py_throw_val("ValueError", zx_join("signal number ", py_digits(number),
                                             " out of range [1; 64]"));
        }
        zx_set(v, j, number);
      }
    } else {
      if (!zxv_is_array(v) || !zx_truth(zx_get(v, "$tuple")) || zx_length(v) != 2) {
        py_throw("TypeError", "scheduler must be a tuple of two elements");
      }
      Value policy = zx_get(v, 0), param = zx_get(v, 1);
      if (py_absent(param) || py_absent(os_scheduler_record) ||
          !zx_equal(zx_get(param, "$type"), os_scheduler_record)) {
        py_throw("TypeError", "must have a sched_param object");
      }
      v = zx_list(py_absent(policy) ? zx_null() : zx(wait_integer(policy)),
                  wait_integer(zx_get(param, "sched_priority")));
    }
    zx_set(options, keys[i], v);
  }
  return zx_call(OS_FS, "descriptor", op, zx_list(text, argv, env, options, path));
}

/* spawnl* takes individual arguments, spawnv* takes a sequence. The 'p'
 * variants search the requested environment, unlike posix_spawnp. */
static Value os_spawn_mode(Value op, Value args) {
  static const char *const keys[] = {"mode", "file", "args", "env"};
  int vector = zx_char_code(op, 5) == 'v';
  int search = zx_length(op) > 6 && zx_char_code(op, 6) == 'p';
  int explicit_env = zx_char_code(op, zx_length(op) - 1) == 'e';
  Value kw;
  size_t n = py_split_args(args, &kw), count = vector ? 3 + explicit_env : 2;
  if (vector && n > count) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(kw, n < count ? n : count, keys, count);
  Value mode = py_require_arg(args, n, 0, kw, "mode");
  Value file = py_require_arg(args, n, 1, kw, "file");
  Value argv, env = zx_null();
  if (vector) {
    argv = py_require_arg(args, n, 2, kw, "args");
    if (explicit_env) {
      env = py_require_arg(args, n, 3, kw, "env");
    }
  } else {
    if (explicit_env) {
      if (n <= 2) {
        py_throw("IndexError", "tuple index out of range");
      }
      env = zx_get(args, --n);
    }
    argv = zx_array();
    for (size_t i = 2; i < n; i++) {
      zxv_append(argv, zx_get(args, i));
    }
  }
  if (!zxv_is_array(argv)) {
    py_throw("TypeError", "argv must be a tuple or a list");
  }
  if (!zx_length(argv) || !py_truth(zx_get(argv, 0))) {
    py_throw("ValueError", "argv first element cannot be empty");
  }
  Value path = os_env_operand(file);
  Value options = zx_object();
  if (search && zx_number(zx_method(path, "indexOf", "/")) < 0) {
    Value dirs = os_exec_path(zx("get_exec_path"), zx_list(env));
    Value paths = zx_array();
    for (size_t i = 0; i < zx_length(dirs); i++) {
      Value dir = os_env_operand(zx_get(dirs, i));
      zxv_append(paths, zx_length(dir) ? zx_join(dir, "/", path) : path);
    }
    zx_set(options, "paths", paths);
  }
  int nowait = zx_equal(mode, 1);
  zx_set(options, "wait", zx_bool(!nowait));
  return zx_call(
      OS_FS, "descriptor", "posix_spawn",
      zx_list(path, os_spawn_argv(argv), os_spawn_environment(env), options, file));
}
