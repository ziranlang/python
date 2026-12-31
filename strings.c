/* What every program with a text needs. The methods are in string_methods.c, so that a
 * program that calls none leaves them out. */
#include "text_points.h"

static void zx_module_init(void) {
  zxv_export("character", zxv_bind(character, zxv_null()));
  zxv_export("ordinal", zxv_bind(ordinal, zxv_null()));
  zxv_export("characters", zxv_bind(characters, zxv_null()));
  zxv_export("scalarAt", zxv_bind(scalar_at, zxv_null()));
  zxv_export("scalarLength", zxv_bind(scalar_length, zxv_null()));
  zxv_export("compare", zxv_bind(compare, zxv_null()));
}
