/* Use the portable C99 math functions on every target. The Python frontend
 * converts arguments and distinguishes domain errors from range errors. */
#include <math.h>
#include <zx.h>

#include "../math/sum.h"

/* The frontend advances both iterators together and supplies pairs of
 * primitive numbers. Keep this accumulator local even for nested calls.
 * Preserve the residual of each finite product until the final rounding.
 * After a nonfinite intermediate, Python follows ordinary IEEE addition. */
static double float_products(Value next) {
  ZiranSum sum;
  ziran_sum_init(&sum);
  double running = 0;
  for (;;) {
    Value pair = zxv_call0(next);
    if (zxv_same(pair, zx_null())) {
      return isfinite(running) ? ziran_sum_result(&sum, 0) : running;
    }
    double x = zx_number(zx_get(pair, 0)), y = zx_number(zx_get(pair, 1));
    double product = x * y;
    if (!isfinite(running)) {
      running += product;
      continue;
    }
    running += product;
    if (!isfinite(running)) {
      running = ziran_sum_result(&sum, 0) + product;
      if (!isfinite(running)) {
        continue;
      }
    }
    ziran_sum_add(&sum, product);
    ziran_sum_add(&sum, fma(x, y, -product));
  }
}

static void zx_module_init(void) {
  zxv_export("floatProducts", zxv_callback(float_products));
  zxv_export("erf", zxv_callback(erf));
  zxv_export("erfc", zxv_callback(erfc));
  zxv_export("gamma", zxv_callback(tgamma));
  zxv_export("lgamma", zxv_callback(lgamma));
  zxv_export("fma", zxv_callback(fma));
}
