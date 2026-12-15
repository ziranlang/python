#include "py_common.h"
#include <zx.h>

/* The published Python colorsys coordinate systems; all arithmetic is shared
 * C99 so the same implementation runs on each ZX execution target. */
static double unit(double value) {
  return value - floor(value);
}

static double clamp(double value) {
  return value < 0 ? 0 : value > 1 ? 1 : value;
}

static double hue_channel(double low, double high, double hue) {
  hue = unit(hue);
  if (hue < 1.0 / 6) {
    return low + (high - low) * hue * 6;
  }
  if (hue < 0.5) {
    return high;
  }
  if (hue < 2.0 / 3) {
    return low + (high - low) * (2.0 / 3 - hue) * 6;
  }
  return low;
}

static Value convert(Value operation, Value args) {
  Value kw;
  size_t count = py_split_args(args, &kw);
  if (count > 3) {
    py_throw("TypeError", "color conversion requires three coordinates");
  }
  int mode = (int)zx_number(operation);
  const char *rgb[] = {"r", "g", "b"}, *yiq[] = {"y", "i", "q"};
  const char *hls[] = {"h", "l", "s"}, *hsv[] = {"h", "s", "v"};
  const char **names = mode == 1 ? yiq : mode == 3 ? hls : mode == 5 ? hsv : rgb;
  py_validate_keywords(kw, count, names, 3);
  double c[3];
  for (int n = 0; n < 3; n++) {
    Value value = py_require_arg(args, count, n, kw, names[n]);
    if (!zxv_is_number(value) && !zx_equal(zxv_typeof(value), zx("boolean"))) {
      py_throw("TypeError", "color coordinates must be real numbers");
    }
    c[n] = zx_number(value);
  }
  double a = c[0], b = c[1], d = c[2], x, y, z;
  if (mode == 0) {
    x = 0.30 * a + 0.59 * b + 0.11 * d;
    y = 0.74 * (a - x) - 0.27 * (d - x);
    z = 0.48 * (a - x) + 0.41 * (d - x);
  } else if (mode == 1) {
    x = clamp(a + 0.9468822170900693 * b + 0.6235565819861433 * d);
    y = clamp(a - 0.27478764629897834 * b - 0.6356910791873801 * d);
    z = clamp(a - 1.1085450346420322 * b + 1.7090069284064666 * d);
  } else if (mode == 2 || mode == 4) {
    double high = fmax(a, fmax(b, d)), low = fmin(a, fmin(b, d));
    double range = high - low;
    y = mode == 2 ? (high + low) / 2 : high;
    x = z = 0;
    if (range != 0) {
      z = mode == 4  ? range / high
          : y <= 0.5 ? range / (high + low)
                     : range / (2 - high - low);
      double rc = (high - a) / range, gc = (high - b) / range;
      double bc = (high - d) / range;
      x = unit((a == high ? bc - gc : b == high ? 2 + rc - bc : 4 + gc - rc) / 6);
    }
    if (mode == 4) {
      double swap = y;
      y = z;
      z = swap;
    }
  } else if (mode == 3) {
    if (d == 0) {
      x = y = z = b;
    } else {
      double high = b <= 0.5 ? b * (1 + d) : b + d - b * d;
      double low = 2 * b - high;
      x = hue_channel(low, high, a + 1.0 / 3);
      y = hue_channel(low, high, a);
      z = hue_channel(low, high, a - 1.0 / 3);
    }
  } else {
    if (b == 0) {
      x = y = z = d;
    } else {
      /* Python uses int(h * 6), which truncates rather than floors. */
      if (!isfinite(a * 6)) {
        py_throw(isnan(a) ? "ValueError" : "OverflowError", "invalid hue");
      }
      double sector = trunc(a * 6), fraction = a * 6 - sector;
      int index = (int)fmod(sector, 6);
      if (index < 0) {
        index += 6;
      }
      double p = d * (1 - b), q = d * (1 - b * fraction);
      double t = d * (1 - b * (1 - fraction));
      x = index == 0 || index == 5 ? d : index == 1 ? q : index == 4 ? t : p;
      y = index == 1 || index == 2 ? d : index == 0 ? t : index == 3 ? q : p;
      z = index == 3 || index == 4 ? d : index == 2 ? t : index == 5 ? q : p;
    }
  }
  return py_tuple_from_array(zx_list(x, y, z));
}

static void zx_module_init(void) {
  zxv_export("rgb_to_yiq", zxv_bind(convert, zx(0)),
             "(r: number, g: number, b: number) => [number, number, number]");
  zxv_export("yiq_to_rgb", zxv_bind(convert, zx(1)),
             "(y: number, i: number, q: number) => [number, number, number]");
  zxv_export("rgb_to_hls", zxv_bind(convert, zx(2)),
             "(r: number, g: number, b: number) => [number, number, number]");
  zxv_export("hls_to_rgb", zxv_bind(convert, zx(3)),
             "(h: number, l: number, s: number) => [number, number, number]");
  zxv_export("rgb_to_hsv", zxv_bind(convert, zx(4)),
             "(r: number, g: number, b: number) => [number, number, number]");
  zxv_export("hsv_to_rgb", zxv_bind(convert, zx(5)),
             "(h: number, s: number, v: number) => [number, number, number]");
}
