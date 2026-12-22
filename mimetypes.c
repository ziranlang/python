#include <zx.h>
#include "py_common.h"
#include "../text/uri.h"
#include "../text/unicode.h"
#include "../text/ziran_text.h"
#define HTTP_MIME_ZX
#include "../http/mime.h"
#include "mimetypes_defaults.h"

/* CPython exposes the original tables before initialization and publishes the
 * active database's maps afterwards. MimeTypes instances copy the originals. */
static Value module, defaults, current;
static Value new_database(void);
static void initialize(Value files);

static Value database(Value self) {
  if (!py_absent(self)) {
    return self;
  }
  if (py_absent(current)) {
    initialize(zx_null());
  }
  return current;
}

static size_t arguments(Value args, Value *kw, const char *const *names, size_t count,
                        size_t positional) {
  size_t n = py_split_args(args, kw);
  if (n > positional) {
    py_throw("TypeError", "too many positional arguments");
  }
  py_validate_keywords(*kw, n, names, count);
  return n;
}

static int layer(Value strict) {
  if (zx_equal(zxv_typeof(strict), "boolean")) {
    return zx_truth(strict);
  }
  if (!zxv_is_number(strict) || floor(zx_number(strict)) != zx_number(strict)) {
    py_throw("TypeError", "tuple indices must be integers or slices");
  }
  if (zx_number(strict) < -2 || zx_number(strict) > 1) {
    py_throw("IndexError", "tuple index out of range");
  }
  return zx_equal(strict, 1) || zx_equal(strict, -1);
}

static Value types(Value self, int strict) {
  return zx_get(zx_get(self, "types_map"), strict);
}

static Value inverse(Value self, int strict) {
  return zx_get(zx_get(self, "types_map_inv"), strict);
}

static void insert(Value self, Value type, Value ext, int strict) {
  http_mime_register(types(self, strict), inverse(self, strict), ext, type, type);
}

static Value add_type(Value self, Value args) {
  static const char *const names[] = {"type", "ext", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 3, 3);
  Value type = py_require_arg(args, n, 0, kw, "type");
  Value ext = py_require_arg(args, n, 1, kw, "ext");
  self = database(self);
  if (py_truth(type)) {
    int strict = layer(py_arg(args, n, 2, kw, "strict", zx_bool(1)));
    /* Lua supplies UTF-8 byte strings. Store the same ZX text keys used by
     * the path decoder and by inverse lookups. */
    if (zxv_is_string(type)) {
      type = zx_text(type);
    }
    if (zxv_is_string(ext)) {
      ext = zx_text(ext);
    }
    insert(self, type, ext, strict);
  }
  return zx_null();
}

static Value all_extensions(Value self, Value args) {
  static const char *const names[] = {"type", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 2, 2);
  Value type = py_require_arg(args, n, 0, kw, "type");
  self = database(self);
  if (!zxv_is_string(type)) {
    py_throw("AttributeError", "expected a MIME type with a lower method");
  }
  Value key = zx_method(zx_text(type), "toLowerCase");
  Value result = http_mime_extensions(inverse(self, 1), key);
  if (!py_truth(py_arg(args, n, 1, kw, "strict", zx_bool(1)))) {
    Value common = http_mime_extensions(inverse(self, 0), key);
    for (size_t i = 0; i < (size_t)zx_length(common); i++) {
      http_mime_append_unique(result, zx_get(common, i));
    }
  }
  return result;
}

static Value first_extension(Value self, Value args) {
  Value list = all_extensions(self, args);
  return zx_length(list) ? zx_get(list, 0) : zx_null();
}

static Value fspath(Value value) {
  if (!zxv_is_string(value) && !py_is_bytes(value) && !py_absent(value) &&
      zx_equal(zxv_typeof(zx_get(value, "__fspath__")), "function")) {
    value = zx_method(value, "__fspath__");
  }
  if (zxv_is_string(value)) {
    return zx_text(value);
  }
  if (py_is_bytes(value)) {
    return value;
  }
  py_throw("TypeError", "expected str, bytes or os.PathLike object");
  return zx_null();
}

static Value guess_pair(Value type, Value encoding) {
  return py_tuple_from_array(zx_list(type, encoding));
}

typedef struct {
  Value db;
  int strict;
  char *values[HTTP_MIME_ALIAS + 1];
} Guess;

static int lookup(void *opaque, int kind, http_mime_span suffix, http_mime_span *out) {
  Guess *q = opaque;
  Value key = py_str_n(suffix.data, suffix.len);
  if (kind != HTTP_MIME_ENCODING) {
    key = zx_method(key, "toLowerCase");
  }
  Value table = kind == HTTP_MIME_TYPE    ? types(q->db, 1)
                : kind == HTTP_MIME_ALIAS ? zx_get(q->db, "suffix_map")
                                          : zx_get(q->db, "encodings_map");
  Value value = zx_method(table, "get", key);
  if (kind == HTTP_MIME_TYPE && !q->strict && zx_equal(value, zx_undefined())) {
    value = zx_method(types(q->db, 0), "get", key);
  }
  if (zx_equal(value, zx_undefined())) {
    return 0;
  }
  if (!zxv_is_string(value)) {
    return -1;
  }
  char *data = py_cstr(value, &out->len);
  free(q->values[kind]);
  q->values[kind] = data;
  out->data = data;
  return 1;
}

static Value data_url(const char *path, size_t length) {
  const char *comma = memchr(path, ',', length);
  if (!comma) {
    return guess_pair(zx_null(), zx_null());
  }
  size_t n = (size_t)(comma - path);
  const char *semi = memchr(path, ';', n);
  if (semi) {
    n = (size_t)(semi - path);
  }
  Value type = memchr(path, '=', n) || !memchr(path, '/', n) ? zx("text/plain")
                                                             : py_str_n(path, n);
  return guess_pair(type, zx_null());
}

/* urllib.parse removes final segment parameters for this set of schemes. */
static int has_params(const char *scheme, size_t n) {
  static const char *const schemes[] = {"ftp",   "hdl",   "prospero", "http",  "imap",
                                        "https", "shttp", "rtsp",     "rtsps", "rtspu",
                                        "sip",   "sips",  "mms",      "sftp",  "tel"};
  for (size_t i = 0; i < sizeof schemes / sizeof schemes[0]; ++i) {
    if (strlen(schemes[i]) == n && !memcmp(schemes[i], scheme, n)) {
      return 1;
    }
  }
  return 0;
}

/* Work on a separate URL buffer. With no scheme or a single-letter drive,
 * CPython uses the original path, including query and fragment characters. */
static Value resolve_path(Value db, Value path, int strict, int url) {
  path = fspath(path);
  int bytes = py_is_bytes(path);
  size_t length;
  char *raw = bytes ? (char *)py_bytes_data(path, &length) : py_cstr(path, &length);
  http_mime_span input = {raw, length};
  char *clean = NULL;
  if (url) {
    clean = malloc(length + 1);
    if (!clean) {
      free(raw);
      py_throw("MemoryError", "cannot parse URL");
    }
    size_t n = 0;
    for (size_t i = 0; i < length; i++) {
      unsigned char c = (unsigned char)raw[i];
      if (bytes && c > 127) {
        free(clean);
        free(raw);
        py_throw("UnicodeDecodeError", "URL bytes must be ASCII");
      }
      if ((n || c > ' ') && c != '\t' && c != '\r' && c != '\n') {
        clean[n++] = (char)c;
      }
    }
    clean[n] = 0;
    ZiranUri parts;
    ziran_uri_split(clean, n, 1, &parts);
    const char *host = clean + parts.authority;
    if (!!memchr(host, '[', parts.authority_len) !=
        !!memchr(host, ']', parts.authority_len)) {
      free(clean);
      free(raw);
      py_throw("ValueError", "Invalid IPv6 URL");
    }
    if (parts.scheme_len > 1) {
      http_mime_span scheme = {clean, parts.scheme_len};
      http_mime_fold(clean, scheme);
      input.data = clean + parts.path;
      input.len = parts.path_len;
      if (bytes || (scheme.len == 4 && !memcmp(clean, "data", 4))) {
        Value pair =
            bytes ? guess_pair(zx_null(), zx_null()) : data_url(input.data, input.len);
        free(clean);
        free(raw);
        return pair;
      }
      if (has_params(clean, scheme.len)) {
        size_t start = input.len;
        while (start && input.data[start - 1] != '/') {
          start--;
        }
        const char *semi = memchr(input.data + start, ';', input.len - start);
        if (semi) {
          input.len = (size_t)(semi - input.data);
        }
      }
    }
  }
  Guess query = {db, strict, {NULL, NULL, NULL}};
  http_mime_result result;
  int ok = http_mime_resolve(input, lookup, &query, &result);
  Value type =
      ok && result.type.data ? py_str_n(result.type.data, result.type.len) : zx_null();
  Value encoding = ok && result.encoding.data
                       ? py_str_n(result.encoding.data, result.encoding.len)
                       : zx_null();
  for (size_t i = 0; i <= HTTP_MIME_ALIAS; ++i) {
    free(query.values[i]);
  }
  free(clean);
  free(raw);
  if (!ok) {
    py_throw("ValueError", "invalid MIME mapping or cyclic alias");
  }
  return guess_pair(type, encoding);
}

static Value guess_type(Value self, Value args) {
  static const char *const names[] = {"url", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 2, 2);
  Value url = py_require_arg(args, n, 0, kw, "url");
  int strict = py_truth(py_arg(args, n, 1, kw, "strict", zx_bool(1)));
  return resolve_path(database(self), url, strict, 1);
}

static Value guess_file_type(Value self, Value args) {
  static const char *const names[] = {"path", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 2, 1);
  Value path = py_require_arg(args, n, 0, kw, "path");
  int strict = py_truth(py_arg(args, n, 1, kw, "strict", zx_bool(1)));
  return resolve_path(database(self), path, strict, 0);
}

typedef struct {
  Value db;
  int strict;
} Reader;

static int emit(void *ctx, http_mime_span type, http_mime_span suffix) {
  Reader *r = ctx;
  Value extension = zx_join(".", py_str_n(suffix.data, suffix.len));
  insert(r->db, py_str_n(type.data, type.len), extension, r->strict);
  return 1;
}

/* Convert Python's additional word separators in place, after validation.
 * Preserve physical line boundaries for the neutral mime.types parser. */
static int parse_text(Reader *r, char *text, size_t length) {
  if (!zx_text_utf8_valid((unsigned char *)text, length)) {
    return 0;
  }
  for (size_t i = 0; i < length;) {
    size_t start = i;
    unsigned code = (unsigned char)text[i++];
    if (code < 128) {
      if (code >= 28 && code <= 31) {
        text[start] = ' ';
      }
      continue;
    }
    unsigned count = zx_text_continuation_count(code);
    code &= 0x7f >> (count + 1);
    while (count--) {
      code = (code << 6) | (text[i++] & 63);
    }
    if (zx_text_is_space(code)) {
      memset(text + start, ' ', i - start);
    }
  }
  http_mime_span input = {text, length};
  return http_mime_parse(input, emit, r);
}

static Value readfp(Value self, Value args) {
  static const char *const names[] = {"fp", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 2, 2);
  Value fp = py_require_arg(args, n, 0, kw, "fp");
  Reader r = {self, layer(py_arg(args, n, 1, kw, "strict", zx_bool(1)))};
  if (py_absent(fp) || !zx_equal(zxv_typeof(zx_get(fp, "readline")), "function")) {
    py_throw("AttributeError", "file object has no readline method");
  }
  for (;;) {
    Value line = zx_method(fp, "readline");
    if (!py_truth(line)) {
      break;
    }
    if (!zxv_is_string(line)) {
      py_throw("TypeError", "expected a text stream");
    }
    size_t len;
    char *bytes = py_cstr(zx_text(line), &len);
    int ok = parse_text(&r, bytes, len);
    free(bytes);
    if (!ok) {
      py_throw("UnicodeDecodeError", "invalid UTF-8 in MIME text");
    }
  }
  return zx_null();
}

static FILE *open_types(Value filename, int required) {
  Value value = fspath(filename);
  if (py_is_bytes(value)) {
    size_t size;
    unsigned char *bytes = py_bytes_data(value, &size);
    value = py_str_n((const char *)bytes, size);
    free(bytes);
  }
  size_t len;
  char *name = py_cstr(value, &len);
  if (strlen(name) != len) {
    free(name);
    py_throw("ValueError", "embedded null byte");
  }
  FILE *file = fopen(name, "rb");
  free(name);
  if (required && !file) {
    py_throw("FileNotFoundError", "MIME file not found");
  }
  return file;
}

/* A private ZX C stream is shared with the Python open() implementation.
 * Bound temporary storage by the longest physical record. */
static void read_stream(Value self, FILE *file, int strict) {
  Reader r = {self, strict};
  size_t capacity = 0, length = 0;
  char *line = NULL;
  int status = 0;
  for (;;) {
    int c = fgetc(file);
    if (c == EOF || c == '\r' || c == '\n') {
      if (length && !parse_text(&r, line, length)) {
        status = 1;
        break;
      }
      length = 0;
      if (c == EOF) {
        break;
      }
      continue;
    }
    if (length == capacity) {
      size_t next = capacity ? 2 * capacity : 256;
      char *larger = next > capacity ? realloc(line, next) : NULL;
      if (!larger) {
        status = 2;
        break;
      }
      capacity = next;
      line = larger;
    }
    line[length++] = (char)c;
  }
  free(line);
  int failed = ferror(file);
  if (fclose(file) || failed) {
    py_throw("OSError", "MIME file read failed");
  }
  if (status == 1) {
    py_throw("UnicodeDecodeError", "invalid UTF-8 in MIME file");
  }
  if (status == 2) {
    py_throw("MemoryError", "cannot allocate MIME line");
  }
}

static Value read_file(Value self, Value args) {
  static const char *const names[] = {"filename", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 2, 2);
  Value name = py_require_arg(args, n, 0, kw, "filename");
  int strict = layer(py_arg(args, n, 1, kw, "strict", zx_bool(1)));
  read_stream(self, open_types(name, 1), strict);
  return zx_null();
}

static void read_files(Value db, Value files, int strict, int required) {
  Value paths = py_to_array(files);
  for (size_t i = 0; i < (size_t)zx_length(paths); ++i) {
    FILE *file = open_types(zx_get(paths, i), required);
    if (file) {
      read_stream(db, file, strict);
    }
  }
}

static Value read_mime_types(Value unused, Value args) {
  (void)unused;
  static const char *const names[] = {"file"};
  Value kw;
  size_t n = arguments(args, &kw, names, 1, 1);
  FILE *file = open_types(py_require_arg(args, n, 0, kw, "file"), 0);
  if (!file) {
    return zx_null();
  }
  if (!zx_truth(zx_get(module, "inited"))) {
    initialize(zx_null());
  }
  Value db = new_database();
  read_stream(db, file, 1);
  return types(db, 1);
}

static Value read_windows_registry(Value self, Value args) {
  (void)self;
  static const char *const names[] = {"strict"};
  Value kw;
  arguments(args, &kw, names, 1, 1);
  /* CPython returns immediately on a host without winreg. */
  return zx_null();
}

static Value table(const PyMimeDefault *pairs, size_t count) {
  Value result = zxv_new_map(zx_array());
  for (size_t i = 0; i < count; ++i) {
    zx_method(result, "set", zxv_string(pairs[i].extension),
              zxv_string(pairs[i].value));
  }
  return result;
}

static Value clone_table(const char *name) {
  return zxv_new_map(zx_method(zx_get(defaults, name), "entries"));
}

static Value new_database(void) {
  Value maps =
      py_tuple_from_array(zx_list(zxv_new_map(zx_array()), zxv_new_map(zx_array())));
  Value reverse =
      py_tuple_from_array(zx_list(zxv_new_map(zx_array()), zxv_new_map(zx_array())));
  Value self = zx_props("types_map", maps, "types_map_inv", reverse, "suffix_map",
                        clone_table("suffix_map"), "encodings_map",
                        clone_table("encodings_map"));
  for (int strict = 1; strict >= 0; strict--) {
    Value source = zx_get(defaults, strict ? "types_map" : "common_types");
    Value it = zx_method(source, "entries");
    for (;;) {
      Value step = zx_method(it, "next");
      if (zx_truth(zx_get(step, "done"))) {
        break;
      }
      Value pair = zx_get(step, "value");
      insert(self, zx_get(pair, 1), zx_get(pair, 0), strict);
    }
  }
  zx_set(self, "add_type", zxv_bind(add_type, self));
  zx_set(self, "guess_type", zxv_bind(guess_type, self));
  zx_set(self, "guess_file_type", zxv_bind(guess_file_type, self));
  zx_set(self, "guess_all_extensions", zxv_bind(all_extensions, self));
  zx_set(self, "guess_extension", zxv_bind(first_extension, self));
  zx_set(self, "read", zxv_bind(read_file, self));
  zx_set(self, "readfp", zxv_bind(readfp, self));
  zx_set(self, "read_windows_registry", zxv_bind(read_windows_registry, self));
  return self;
}

static void publish(Value db) {
  zx_set(module, "types_map", types(db, 1));
  zx_set(module, "common_types", types(db, 0));
  zx_set(module, "suffix_map", zx_get(db, "suffix_map"));
  zx_set(module, "encodings_map", zx_get(db, "encodings_map"));
}

static void initialize(Value files) {
  zx_set(module, "inited", zx_bool(1));
  Value db = current;
  if (py_absent(files) || py_absent(db)) {
    db = new_database();
    read_files(db, zx_get(module, "knownfiles"), 1, 0);
  }
  if (!py_absent(files)) {
    read_files(db, files, 1, 0);
  }
  current = db;
  publish(db);
}

static Value init(Value unused, Value args) {
  (void)unused;
  static const char *const names[] = {"files"};
  Value kw;
  size_t n = arguments(args, &kw, names, 1, 1);
  initialize(py_arg(args, n, 0, kw, "files", zx_null()));
  return zx_null();
}

static Value constructor(Value unused, Value args) {
  (void)unused;
  static const char *const names[] = {"filenames", "strict"};
  Value kw;
  size_t n = arguments(args, &kw, names, 2, 2);
  if (!zx_truth(zx_get(module, "inited"))) {
    initialize(zx_null());
  }
  Value db = new_database();
  Value paths = py_arg(args, n, 0, kw, "filenames", zx_array());
  int strict = layer(py_arg(args, n, 1, kw, "strict", zx_bool(1)));
  read_files(db, paths, strict, 1);
  zx_set(db, "$type", zx_get(module, "MimeTypes"));
  return db;
}

static Value attach(Value library) {
  module = library;
  if (!py_absent(current)) {
    publish(current);
    zx_set(module, "inited", zx_bool(1));
  }
  return zx_null();
}

#define DEFAULT_MAP(name) table(name, sizeof(name) / sizeof(name[0]))

static void zx_module_init(void) {
  zxv_type_source(
      "export type MimePath = string | Uint8Array | { __fspath__(): string | "
      "Uint8Array; };\n"
      "export type MimeGuess = [ string | null, string | null ];\n"
      "export type MimeFileOptions = { $keywords: { strict?: boolean; }; };\n"
      "export interface MimeTypesDB { types_map: [ Map<string, string>, "
      "Map<string, string> ]; types_map_inv: [ Map<string, string[]>, "
      "Map<string, string[]> ]; encodings_map: Map<string, string>; suffix_map: "
      "Map<string, string>; add_type(type: string, ext: string, strict?: "
      "boolean): null; guess_type(url: MimePath, strict?: boolean): MimeGuess; "
      "guess_file_type(path: MimePath, options?: MimeFileOptions): MimeGuess; "
      "guess_all_extensions(type: string, strict?: boolean): string[]; "
      "guess_extension(type: string, strict?: boolean): string | null; "
      "read(filename: MimePath, strict?: boolean): null; readfp(fp: { "
      "readline(): string; }, strict?: boolean): null; "
      "read_windows_registry(strict?: boolean): null; }\n"
      "export declare const _attach: (library: object) => null;\n"
      "export declare const MimeTypes: (filenames?: MimePath[], strict?: "
      "boolean) => MimeTypesDB;\n"
      "export declare const knownfiles: string[];\n"
      "export declare const inited: boolean;\n"
      "export declare const types_map: Map<string, string>;\n"
      "export declare const common_types: Map<string, string>;\n"
      "export declare const suffix_map: Map<string, string>;\n"
      "export declare const encodings_map: Map<string, string>;\n"
      "export declare const init: (files?: MimePath[] | null) => null;\n"
      "export declare const add_type: (type: string, ext: string, strict?: "
      "boolean) => null;\n"
      "export declare const guess_type: (url: MimePath, strict?: boolean) => "
      "MimeGuess;\n"
      "export declare const guess_file_type: (path: MimePath, options?: "
      "MimeFileOptions) => MimeGuess;\n"
      "export declare const guess_all_extensions: (type: string, strict?: "
      "boolean) => string[];\n"
      "export declare const guess_extension: (type: string, strict?: boolean) "
      "=> string | null;\n"
      "export declare const read_mime_types: (file: MimePath) => Map<string, "
      "string> | null;\n");
  defaults = zx_props("types_map", DEFAULT_MAP(_types_map_default), "common_types",
                      DEFAULT_MAP(_common_types_default), "suffix_map",
                      DEFAULT_MAP(_suffix_map_default), "encodings_map",
                      DEFAULT_MAP(_encodings_map_default));
  Value paths = zx_list(
      "/etc/mime.types", "/etc/httpd/mime.types", "/etc/httpd/conf/mime.types",
      "/etc/apache/mime.types", "/etc/apache2/mime.types",
      "/usr/local/etc/httpd/conf/mime.types", "/usr/local/lib/netscape/mime.types",
      "/usr/local/etc/httpd/conf/mime.types", "/usr/local/etc/mime.types");
  Value ctor = zxv_bind(constructor, zx_null());
  zx_set(ctor, "__name__", "MimeTypes");
  module = zx_props("inited", zx_bool(0), "knownfiles", paths, "MimeTypes", ctor);
  current = zx_null();
  zxv_export("_attach", zxv_callback(attach));
  zxv_export("MimeTypes", ctor);
  zxv_export("knownfiles", paths);
  zxv_export("inited", zx_bool(0));
  zxv_export("types_map", zx_get(defaults, "types_map"));
  zxv_export("common_types", zx_get(defaults, "common_types"));
  zxv_export("suffix_map", zx_get(defaults, "suffix_map"));
  zxv_export("encodings_map", zx_get(defaults, "encodings_map"));
  zxv_export("init", zxv_bind(init, zx_null()));
  zxv_export("add_type", zxv_bind(add_type, zx_null()));
  zxv_export("guess_type", zxv_bind(guess_type, zx_null()));
  zxv_export("guess_file_type", zxv_bind(guess_file_type, zx_null()));
  zxv_export("guess_all_extensions", zxv_bind(all_extensions, zx_null()));
  zxv_export("guess_extension", zxv_bind(first_extension, zx_null()));
  zxv_export("read_mime_types", zxv_bind(read_mime_types, zx_null()));
}
