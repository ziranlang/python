#include "../math/digits.h"
#include <math.h>
#include <string.h>
#include <ziran_value.h>

static size_t fixed(char *text, size_t at, const char *digits, int n, int k) {
  if (k <= 0) {
    text[at++] = '0';
    text[at++] = '.';
    for (int i = k; i < 0; i++) {
      text[at++] = '0';
    }
    memcpy(text + at, digits, (size_t)n);
    return at + (size_t)n;
  }
  if (k < n) {
    memcpy(text + at, digits, (size_t)k);
    at += (size_t)k;
    text[at++] = '.';
    memcpy(text + at, digits + k, (size_t)(n - k));
    return at + (size_t)(n - k);
  }
  memcpy(text + at, digits, (size_t)n);
  at += (size_t)n;
  for (int i = n; i < k; i++) {
    text[at++] = '0';
  }
  text[at++] = '.';
  text[at++] = '0';
  return at;
}

static size_t scientific(char *text, size_t at, const char *digits, int n, int k) {
  text[at++] = digits[0];
  if (n > 1) {
    text[at++] = '.';
    memcpy(text + at, digits + 1, (size_t)(n - 1));
    at += (size_t)(n - 1);
  }
  int exponent = k - 1;
  text[at++] = 'e';
  text[at++] = exponent < 0 ? '-' : '+';
  exponent = exponent < 0 ? -exponent : exponent;
  if (exponent >= 100) {
    text[at++] = (char)('0' + exponent / 100);
  }
  text[at++] = (char)('0' + exponent / 10 % 10);
  text[at++] = (char)('0' + exponent % 10);
  return at;
}

static zx_value repr(zx_value value) {
  if (!zxv_is_number(value)) {
    zxv_throw(zxv_string("float repr requires a number"));
  }
  double x = zxv_as_number(value);
  if (isnan(x)) {
    return zxv_string("nan");
  }
  if (isinf(x)) {
    return zxv_string(x < 0 ? "-inf" : "inf");
  }
  char text[40];
  size_t at = 0;
  if (signbit(x)) {
    text[at++] = '-';
  }
  if (x == 0) {
    memcpy(text + at, "0.0", 4);
    return zxv_string(text);
  }
  char digits[18];
  int k;
  int n = ziran_shortest_digits(fabs(x), digits, &k);
  at = k > -4 && k <= 16 ? fixed(text, at, digits, n, k)
                         : scientific(text, at, digits, n, k);
  text[at] = 0;
  return zxv_string(text);
}

static void zx_module_init(void) {
  zxv_export("repr", zxv_callback(repr));
}
