/* CPython bytecode introspection, not ZX execution. See OPCODE_METADATA.md. */
#include <zx.h>
#include "py_args.h"
#include "py_numeric.h"
#include "py_warnings.h"
#define OPCODE_INVALID (-9223372036854775807LL - 1)
#include "opcode_behavior.h"

/* Clinic's opcode is a C int; oparg is a C long narrowed to int afterward.
 * Keep wide inputs out of an unchecked floating-to-integer conversion. */
static int convert_integer(Value value, Value operand_limits, int need_value) {
  if (!zxv_is_number(value)) {
    Value kind = zxv_typeof(value);
    if (!zx_equal(kind, "boolean") && !zx_equal(kind, "bigint")) {
      Value method = py_absent(value) ? zx_undefined() : zx_get(value, "__index__");
      if (py_is_float(value) || !zx_equal(zxv_typeof(method), "function")) {
        py_throw("TypeError", "object cannot be interpreted as an integer");
      }
      value = zx_method(value, "__index__");
      kind = zxv_typeof(value);
      if (zx_equal(kind, "boolean")) {
        py_deprecated("__index__ returned non-int (type bool).  The ability to return "
                      "an instance of a strict subclass of int is deprecated, and "
                      "may be removed in a future version of Python.");
      }
    }
    if (zx_equal(kind, "bigint")) {
      /* Check the full signed range before extracting the low word. */
      int long_argument = !zx_equal(operand_limits, zx_null());
      Value lower = long_argument ? zx_get(operand_limits, 0)
                                  : zx_call(zxv_builtin(114), -2147483648.0);
      Value upper = long_argument ? zx_get(operand_limits, 1)
                                  : zx_call(zxv_builtin(114), 2147483648.0);
      if (zxv_integer_less(value, lower) || !zxv_integer_less(value, upper)) {
        py_throw("OverflowError", "Python int too large to convert to C integer");
      }
      if (!need_value) {
        return 0;
      }
      if (long_argument) {
        value = zxv_integer_remainder(value, zx_get(operand_limits, 2));
      }
      /* Number() is exact after the range check and low-word reduction. */
      return (int)opcode_signed32(
          (long long)zx_number(zx_call(zxv_builtin(32), value)));
    }
    if (zx_equal(kind, "boolean")) {
      return zx_truth(value);
    }
    if (!zxv_is_number(value)) {
      py_throw("TypeError", "__index__ returned non-int");
    }
  }
  double number = zxv_as_number(value);
  if (!isfinite(number) || floor(number) != number ||
      (number == 0 && signbit(number))) {
    py_throw("TypeError", "object cannot be interpreted as an integer");
  }
  if (number >= -2147483648.0 && number <= 2147483647.0) {
    return (int)number;
  }
  if (zx_equal(operand_limits, zx_null())) {
    py_throw("OverflowError", "Python int too large to convert to C int");
  }
  if (number < -0x1p63 || number >= 0x1p63) {
    py_throw("OverflowError", "Python int too large to convert to C long");
  }
  return need_value ? (int)opcode_signed32((long long)number) : 0;
}

/* Keep common integers in the callback. Validate before casting, including
 * negative zero, which represents a float in the Python value model. */
#define READ_OPCODE(out, input)                                                        \
  do {                                                                                 \
    Value raw = (input);                                                               \
    if (zxv_is_number(raw)) {                                                          \
      double x = zxv_as_number(raw);                                                   \
      if (x >= -2147483648.0 && x <= 2147483647.0 && floor(x) == x &&                  \
          (x != 0 || !signbit(x))) {                                                   \
        (out) = (int)x;                                                                \
        break;                                                                         \
      }                                                                                \
    }                                                                                  \
    (out) = convert_integer(raw, zx_null(), 1);                                        \
  } while (0)

static Value classify(Value mask, Value args) {
  Value value = zx_get(args, 0);
  if (zxv_length(args) != 1 || !zxv_is_number(value)) {
    Value kw;
    size_t n = py_split_args(args, &kw);
    const char *const names[] = {"opcode"};
    py_validate_keywords(kw, n, names, 1);
    if (n > 1) {
      py_throw("TypeError", "expected one argument");
    }
    value = py_require_arg(args, n, 0, kw, "opcode");
  }
  int op;
  READ_OPCODE(op, value);
  unsigned flags = op >= 0 && op < 268 ? opcode_flags[op] : 0;
  return zx_bool((flags & 128) && (flags & (unsigned)zx_number(mask)));
}

static Value effect(Value operand_limits, Value args) {
  size_t n = zxv_length(args);
  Value jump = zx_null();
  /* Strip padding, then inspect the last slot once. The keyword envelope
   * and its payload are records, so their truth tests do not inspect the
   * Python values inside (including jump=False and jump=None). */
  Value last = zx_undefined();
  while (n) {
    last = zx_get(args, n - 1);
    if (!zx_equal(last, zx_undefined())) {
      break;
    }
    n--;
  }
  if (zx_truth(last) && zx_equal(zxv_typeof(last), "object")) {
    Value kw = zx_get(last, "$keywords");
    if (zx_truth(kw)) {
      n--;
      Value keys = zxv_keys(kw);
      size_t count = zxv_length(keys);
      if (count) {
        if (count != 1 || !zx_equal(zx_get(keys, 0), "jump")) {
          py_throw("TypeError", "unexpected keyword argument");
        }
        jump = zx_get(kw, "jump");
      }
    }
  }
  if (n < 1 || n > 2) {
    py_throw("TypeError", "stack_effect expected one or two positional arguments");
  }
  int op, operand = 0;
  READ_OPCODE(op, zx_get(args, 0));
  /* Constant effects still require index conversion and C long range checks.
   * Only operand formulas need the narrowed low word. */
  int real = op >= 0 && op < (int)(sizeof opcode_effects / sizeof *opcode_effects);
  int entry = real ? opcode_effects[op] : OPCODE_UNAVAILABLE;
  Value arg = n > 1 ? zx_get(args, 1) : zx_null();
  double x = zxv_is_number(arg) ? zxv_as_number(arg) : NAN;
  if (x >= -0x1p63 && x < 0x1p63 && floor(x) == x && (x != 0 || !signbit(x))) {
    if (entry == OPCODE_FORMULA) {
      operand = x >= -2147483648.0 && x <= 2147483647.0
                    ? (int)x
                    : (int)opcode_signed32((long long)x);
    }
  } else if (!py_absent(arg)) {
    operand = convert_integer(arg, operand_limits, entry == OPCODE_FORMULA);
  }
  int branch = -1;
  if (zx_equal(jump, zx_bool(1))) {
    branch = 1;
  } else if (zx_equal(jump, zx_bool(0))) {
    branch = 0;
  } else if (!py_absent(jump)) {
    py_throw("ValueError", "stack_effect: jump must be False, True or None");
  }
  if (entry < OPCODE_FORMULA) {
    return zx((double)entry);
  }
  long long result = entry == OPCODE_FORMULA ? operand_effect(op, operand)
                     : real                  ? OPCODE_INVALID
                                             : pseudo_effect(op, branch);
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
  zxv_export("has_arg", zxv_bind(classify, zx(1)));
  zxv_export("has_const", zxv_bind(classify, zx(2)));
  zxv_export("has_name", zxv_bind(classify, zx(4)));
  zxv_export("has_jump", zxv_bind(classify, zx(8)));
  zxv_export("has_free", zxv_bind(classify, zx(16)));
  zxv_export("has_local", zxv_bind(classify, zx(32)));
  zxv_export("has_exc", zxv_bind(classify, zx(64)));
  zxv_export("is_valid", zxv_bind(classify, zx(128)));
  Value bigint = zxv_builtin(114);
  Value limits = zx_list(zx_call(bigint, -0x1p63), zx_call(bigint, 0x1p63),
                         zx_call(bigint, 0x1p32));
  zxv_export("stack_effect", zxv_bind(effect, limits));
  zxv_export("get_intrinsic1_descs", zxv_bind(descriptions, zx(1)));
  zxv_export("get_intrinsic2_descs", zxv_bind(descriptions, zx(2)));
  zxv_export("get_nb_ops", zxv_bind(nb_ops, zx_null()));
  zxv_export("get_specialization_stats", zxv_bind(stats, zx_null()));
}
