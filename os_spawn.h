#ifndef ZIRAN_PY_OS_SPAWN_H
#define ZIRAN_PY_OS_SPAWN_H

#include <spawn.h>
#include <sys/syscall.h>
#include <sys/wait.h>

static void os_free_vector(char **words) {
  if (words) {
    for (size_t i = 0; words[i]; i++) {
      free(words[i]);
    }
    free(words);
  }
}

static char **os_spawn_vector(Value items) {
  size_t n = zx_length(items);
  char **words = calloc(n + 1, sizeof(char *));
  if (words) {
    for (size_t i = 0; i < n; i++) {
      words[i] = zxv_utf8(zx_get(items, i));
      if (!words[i]) {
        os_free_vector(words);
        return NULL;
      }
    }
  }
  return words;
}

static int os_spawn_action(posix_spawn_file_actions_t *actions, Value item) {
  int kind = zx_number(zx_get(item, 0)), fd = zx_number(zx_get(item, 1));
  if (kind == 1) {
    return posix_spawn_file_actions_addclose(actions, fd);
  }
  if (kind == 2) {
    return posix_spawn_file_actions_adddup2(actions, fd, zx_number(zx_get(item, 2)));
  }
  char *path = zxv_utf8(zx_get(item, 2));
  if (!path) {
    return ENOMEM;
  }
  int error = posix_spawn_file_actions_addopen(
      actions, fd, path, zx_number(zx_get(item, 3)), zx_number(zx_get(item, 4)));
  free(path);
  return error;
}

static int os_spawn_attributes(posix_spawnattr_t *attr, Value options) {
  short flags = 0;
  if (zx_truth(zx_get(options, "setsid"))) {
    flags |= POSIX_SPAWN_SETSID;
  }
  if (zx_truth(zx_get(options, "resetids"))) {
    flags |= POSIX_SPAWN_RESETIDS;
  }
  Value group = zx_get(options, "setpgroup");
  if (!py_absent(group)) {
    flags |= POSIX_SPAWN_SETPGROUP;
    int error = posix_spawnattr_setpgroup(attr, zx_number(group));
    if (error) {
      return error;
    }
  }
  for (int mask = 0; mask < 2; mask++) {
    Value signals = zx_get(options, mask ? "setsigmask" : "setsigdef");
    if (py_absent(signals)) {
      continue;
    }
    sigset_t set;
    sigemptyset(&set);
    for (size_t i = 0; i < zx_length(signals); i++) {
      if (sigaddset(&set, zx_number(zx_get(signals, i))) < 0) {
        return errno;
      }
    }
    flags |= mask ? POSIX_SPAWN_SETSIGMASK : POSIX_SPAWN_SETSIGDEF;
    int error = mask ? posix_spawnattr_setsigmask(attr, &set)
                     : posix_spawnattr_setsigdefault(attr, &set);
    if (error) {
      return error;
    }
  }
  Value scheduler = zx_get(options, "scheduler");
  if (!py_absent(scheduler)) {
    Value policy = zx_get(scheduler, 0);
    if (!py_absent(policy)) {
      flags |= POSIX_SPAWN_SETSCHEDULER;
      int error = posix_spawnattr_setschedpolicy(attr, zx_number(policy));
      if (error) {
        return error;
      }
    }
    flags |= POSIX_SPAWN_SETSCHEDPARAM;
    struct sched_param param = {0};
    param.sched_priority = zx_number(zx_get(scheduler, 1));
    int error = posix_spawnattr_setschedparam(attr, &param);
    if (error) {
      return error;
    }
  }
  return posix_spawnattr_setflags(attr, flags);
}

/* Spawn in the file table that owns the caller's pipe endpoints. */
static Value os_spawn_child(Value op, Value args) {
  Value environment = zx_get(args, 2), options = zx_get(args, 3);
  Value items = zx_get(options, "file_actions");
  posix_spawnattr_t attr;
  posix_spawn_file_actions_t actions;
  Value filename = zx_null();
  pid_t pid = 0;
  int error = posix_spawnattr_init(&attr);
  if (error) {
    return os_failure(error, zx_null());
  }
  error = posix_spawn_file_actions_init(&actions);
  if (!error) {
    error = os_spawn_attributes(&attr, options);
    if (!py_absent(items)) {
      for (size_t i = 0; !error && i < zx_length(items); i++) {
        error = os_spawn_action(&actions, zx_get(items, i));
      }
    }
    if (!error) {
      filename = zx_get(args, 4);
      Value paths = zx_get(options, "paths");
      if (py_absent(paths)) {
        paths = zx_list(zx_get(args, 0));
      }
      char **argv = os_spawn_vector(zx_get(args, 1));
      char **envp = py_absent(environment) ? environ : os_spawn_vector(environment);
      if (!argv || (!envp && !py_absent(environment))) {
        error = ENOMEM;
      } else {
        error = ENOENT;
        for (size_t i = 0; i < zx_length(paths); i++) {
          char *path = zxv_utf8(zx_get(paths, i));
          if (!path) {
            error = ENOMEM;
            break;
          }
          error = zx_equal(op, "posix_spawnp")
                      ? posix_spawnp(&pid, path, &actions, &attr, argv, envp)
                      : posix_spawn(&pid, path, &actions, &attr, argv, envp);
          free(path);
          if (error != ENOENT && error != ENOTDIR && error != EACCES) {
            break;
          }
        }
      }
      if (!py_absent(environment)) {
        os_free_vector(envp);
      }
      os_free_vector(argv);
    }
    posix_spawn_file_actions_destroy(&actions);
  }
  posix_spawnattr_destroy(&attr);
  if (!zx_truth(zx_get(options, "wait"))) {
    return error ? os_failure(error, filename) : zx(pid);
  }
  /* CPython forks before exec. A failed exec exits the child with 127. */
  if (error) {
    if (error == ENOENT || error == ENOTDIR || error == ENOEXEC || error == EACCES ||
        error == E2BIG || error == ENAMETOOLONG || error == ELOOP || error == ETXTBSY) {
      return zx(127);
    }
    return os_failure(error, filename);
  }
  int status = 0;
  for (;;) {
    if (waitpid(pid, &status, 0) < 0) {
      if (errno == EINTR) {
        continue;
      }
      return os_failure(errno, zx_null());
    }
    if (WIFEXITED(status)) {
      return zx(WEXITSTATUS(status));
    }
    if (WIFSIGNALED(status)) {
      return zx(-WTERMSIG(status));
    }
  }
}
#endif
