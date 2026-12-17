/* CPython bytecode introspection, not ZX execution. See OPCODE_METADATA.md. */
#include <limits.h>
#include <zx.h>
#include "py_common.h"
#define OPCODE_INVALID (-9223372036854775807LL - 1)
#include "opcode_behavior.h"

/* Clinic's opcode is a C int; oparg is a C long narrowed to int afterward.
 * Keep wide inputs out of an unchecked floating-to-integer conversion. */
static double integer(Value value, int long_argument) {
  if (py_is_float(value)) {
    py_throw("TypeError", "object cannot be interpreted as an integer");
  }
  if (!zxv_is_number(value) && !zx_equal(zxv_typeof(value), "boolean") &&
      !zx_equal(zxv_typeof(value), "bigint")) {
    Value method = py_absent(value) ? zx_undefined() : zx_get(value, "__index__");
    if (!zx_equal(zxv_typeof(method), "function")) {
      py_throw("TypeError", "object cannot be interpreted as an integer");
    }
    value = zxv_call0(method);
  }
  if (zx_equal(zxv_typeof(value), "bigint")) {
    char *text = py_cstr(value, NULL);
    int negative = text[0] == '-';
    const char *digits = text + negative;
    const char *limit = long_argument
                            ? (negative ? "9223372036854775808" : "9223372036854775807")
                            : (negative ? "2147483648" : "2147483647");
    if (strlen(digits) > strlen(limit) ||
        (strlen(digits) == strlen(limit) && strcmp(digits, limit) > 0)) {
      free(text);
      py_throw("OverflowError", "Python int too large to convert to C integer");
    }
    double number = 0;
    size_t i = negative ? 1 : 0;
    for (; text[i]; i++) {
      number = fmod(number * 10 + text[i] - '0', 4294967296.0);
    }
    if (negative) {
      number = -number;
    }
    free(text);
    return number;
  }
  if (py_is_float(value) ||
      (!zxv_is_number(value) && !zx_equal(zxv_typeof(value), "boolean"))) {
    py_throw("TypeError", "__index__ returned non-int");
  }
  double number = zx_number(value);
  if (!isfinite(number) || floor(number) != number) {
    py_throw("TypeError", "object cannot be interpreted as an integer");
  }
  return number;
}

static int opcode_argument(Value value) {
  double number = integer(value, 0);
  if (number < -2147483648.0 || number > 2147483647.0) {
    py_throw("OverflowError", "Python int too large to convert to C int");
  }
  return (int)number;
}

static Value classify(Value mask, Value args) {
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *const names[] = {"opcode"};
  py_validate_keywords(kw, n, names, 1);
  if (n > 1) {
    py_throw("TypeError", "expected one argument");
  }
  int op = opcode_argument(py_require_arg(args, n, 0, kw, "opcode"));
  unsigned flags = op >= 0 && op < 268 ? opcode_flags[op] : 0;
  return zx_bool((flags & 128) && (flags & (unsigned)zx_number(mask)));
}

static Value effect(Value self, Value args) {
  (void)self;
  Value kw;
  size_t n = py_split_args(args, &kw);
  const char *const names[] = {"jump"};
  py_validate_keywords(kw, 0, names, 1);
  if (n < 1 || n > 2) {
    py_throw("TypeError", "stack_effect expected one or two positional arguments");
  }
  int op = opcode_argument(zx_get(args, 0));
  Value arg = n > 1 ? zx_get(args, 1) : zx_null();
  int operand = 0;
  if (!py_absent(arg)) {
    double number = integer(arg, 1);
    if (number < -9223372036854775808.0 || number >= 9223372036854775808.0) {
      py_throw("OverflowError", "Python int too large to convert to C long");
    }
    /* Match CPython's narrowing independently of the host C int width. */
    double narrowed = fmod(number, 4294967296.0);
    if (narrowed < 0) {
      narrowed += 4294967296.0;
    }
    operand = narrowed >= 2147483648.0 ? (int)(narrowed - 4294967296.0) : (int)narrowed;
  }
  Value jump = py_arg(args, 0, 0, kw, "jump", zx_null());
  int branch = -1;
  if (!py_absent(jump)) {
    if (!zx_equal(zxv_typeof(jump), "boolean")) {
      py_throw("ValueError", "stack_effect: jump must be False, True or None");
    }
    branch = zx_truth(jump);
  }
  long long result = stack_effect(op, operand, branch);
  if (result == OPCODE_INVALID) {
    py_throw("ValueError", "invalid opcode or oparg");
  }
  return zx((double)result);
}

static Value descriptions(Value arity, Value args) {
  if (zx_length(args)) {
    py_throw("TypeError", "expected no arguments");
  }
  const char *const *names = zx_number(arity) == 1 ? intrinsic1 : intrinsic2;
  size_t count = zx_number(arity) == 1 ? sizeof intrinsic1 / sizeof *intrinsic1
                                       : sizeof intrinsic2 / sizeof *intrinsic2;
  Value result = zx_array();
  for (size_t i = 0; i < count; i++) {
    zx_set(result, i, names[i]);
  }
  return result;
}

static Value nb_ops(Value self, Value args) {
  (void)self;
  if (zx_length(args)) {
    py_throw("TypeError", "expected no arguments");
  }
  Value result = zx_array();
  for (size_t i = 0; i < sizeof binary_ops / sizeof *binary_ops; i++) {
    zx_set(result, i, py_tuple_from_array(zx_list(binary_ops[i][0], binary_ops[i][1])));
  }
  return result;
}

static Value stats(Value self, Value args) {
  (void)self;
  if (zx_length(args)) {
    py_throw("TypeError", "expected no arguments");
  }
  return zx_null();
}

static void zx_module_init(void) {
  zxv_export("has_arg", zxv_bind(classify, zx(1)), "(opcode: number) => boolean");
  zxv_export("has_const", zxv_bind(classify, zx(2)), "(opcode: number) => boolean");
  zxv_export("has_name", zxv_bind(classify, zx(4)), "(opcode: number) => boolean");
  zxv_export("has_jump", zxv_bind(classify, zx(8)), "(opcode: number) => boolean");
  zxv_export("has_free", zxv_bind(classify, zx(16)), "(opcode: number) => boolean");
  zxv_export("has_local", zxv_bind(classify, zx(32)), "(opcode: number) => boolean");
  zxv_export("has_exc", zxv_bind(classify, zx(64)), "(opcode: number) => boolean");
  zxv_export("is_valid", zxv_bind(classify, zx(128)), "(opcode: number) => boolean");
  zxv_export("stack_effect", zxv_bind(effect, zx_null()),
             "(opcode: number, oparg?: number | null, keywords?: { $keywords: { jump?: "
             "boolean | null } }) => number");
  zxv_export("get_intrinsic1_descs", zxv_bind(descriptions, zx(1)), "() => string[]");
  zxv_export("get_intrinsic2_descs", zxv_bind(descriptions, zx(2)), "() => string[]");
  zxv_export("get_nb_ops", zxv_bind(nb_ops, zx_null()), "() => [string, string][]");
  zxv_export("get_specialization_stats", zxv_bind(stats, zx_null()), "() => null");
}
