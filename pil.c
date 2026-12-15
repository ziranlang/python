/* In-memory Pillow images. Keep the backing store in a ZX byte array so the
   image survives its constructor and is shared by all bound pixel methods. */
#include "py_common.h"
#include <zx.h>

static int integer(Value v) {
  if (!zxv_is_number(v) ||
      !(zx_number(v) >= -2147483648.0 && zx_number(v) <= 2147483647.0) ||
      floor(zx_number(v)) != zx_number(v)) {
    py_throw("TypeError", "expected an integer");
  }
  return (int)zx_number(v);
}

static int coordinate(Value pair, int i) {
  if (!zxv_is_array(pair) || zx_length(pair) != 2) {
    py_throw("TypeError", "expected a pair of coordinates");
  }
  return integer(zx_get(pair, i));
}

static int pixel_offset(Value image, Value xy) {
  int x = coordinate(xy, 0), y = coordinate(xy, 1);
  int w = integer(zx_get(image, "width")), h = integer(zx_get(image, "height"));
  if (x < 0) {
    x += w;
  }
  if (y < 0) {
    y += h;
  }
  if (x < 0 || x >= w || y < 0 || y >= h) {
    py_throw("IndexError", "image index out of range");
  }
  return (y * w + x) * integer(zx_get(image, "bands"));
}

static Value channels(Value color, int count) {
  Value result = zx_array();
  if (zxv_is_array(color)) {
    int size = (int)zx_length(color);
    if (size != count && !(size >= 3 && count >= 3)) {
      py_throw("TypeError", "color has the wrong number of channels");
    }
    for (int i = 0; i < count; i++) {
      int c = i < size ? integer(zx_get(color, i)) : 255;
      zx_set(result, i, c < 0 ? 0 : c > 255 ? 255 : c);
    }
  } else {
    unsigned int packed = py_absent(color) ? 0 : (unsigned int)integer(color);
    for (int i = 0; i < count; i++) {
      zx_set(result, i, packed & 255);
      packed >>= 8;
    }
  }
  return result;
}

static Value getpixel(Value image, Value args) {
  int offset = pixel_offset(image, zx_get(args, 0));
  Value data = zx_get(image, "pixels");
  int count = integer(zx_get(image, "bands"));
  if (count == 1) {
    return zx_get(data, offset);
  }
  Value pixel = zx_array();
  for (int i = 0; i < count; i++) {
    zx_set(pixel, i, zx_get(data, offset + i));
  }
  return py_tuple_from_array(pixel);
}

static Value putpixel(Value image, Value args) {
  int offset = pixel_offset(image, zx_get(args, 0));
  int count = integer(zx_get(image, "bands"));
  Value pixel = channels(zx_get(args, 1), count);
  Value data = zx_get(image, "pixels");
  for (int i = 0; i < count; i++) {
    zx_set(data, offset + i, zx_get(pixel, i));
  }
  return zx_null();
}

static Value tobytes(Value image, Value args) {
  (void)args;
  return zx_method(zx_get(image, "pixels"), "slice", 0);
}

static Value new_image(Value context, Value args) {
  (void)context;
  Value kw;
  size_t n = py_split_args(args, &kw);
  Value mode = py_require_arg(args, n, 0, kw, "mode");
  Value size = py_require_arg(args, n, 1, kw, "size");
  Value color = py_arg(args, n, 2, kw, "color", zx(0));
  int w = coordinate(size, 0), h = coordinate(size, 1);
  int count = zx_equal(mode, "L")      ? 1
              : zx_equal(mode, "LA")   ? 2
              : zx_equal(mode, "RGB")  ? 3
              : zx_equal(mode, "RGBA") ? 4
                                       : 0;
  if (!count) {
    py_throw("ValueError", "unsupported image mode");
  }
  if (w < 0 || h < 0 || (double)w * h * count > 2147483647.0) {
    py_throw("ValueError", "invalid image size");
  }
  int len = w * h * count;
  Value pixel = channels(color, count), data = zxv_new_bytes(zx(len));
  for (int i = 0; i < len; i++) {
    zx_set(data, i, zx_get(pixel, i % count));
  }
  Value image =
      zx_props("width", w, "height", h, "size", py_tuple_from_array(zx_list(w, h)),
               "mode", mode, "bands", count, "pixels", data);
  zx_set(image, "getpixel", zxv_bind(getpixel, image));
  zx_set(image, "putpixel", zxv_bind(putpixel, image));
  zx_set(image, "tobytes", zxv_bind(tobytes, image));
  return image;
}

static void zx_module_init(void) {
  Value create = zxv_bind(new_image, zx_undefined());
  zxv_export("Image", zx_props("new", create),
             "{ 'new': (mode: string, size: [number, number], color?: number | "
             "number[]) => any }");
}
