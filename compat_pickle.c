/* CPython name-translation data; upstream PSF attribution in the data header.
 * Containers use the shared ZX map implementation and Python tuple marker. */
#include <stddef.h>
#include <zx.h>
#include "compat_pickle_data.h"
#include "py_values.h"

static Value tuple(const char *const *items, size_t count) {
  Value values = zx_array();
  for (size_t i = 0; i < count; i++) {
    zx_set(values, i, items[i]);
  }
  return py_tuple_from_array(values);
}

static Value mapping(const void *data, size_t count, size_t fields) {
  const char *const *items = data;
  Value entries = zx_array();
  for (size_t i = 0; i < count; i++) {
    const char *const *row = items + fields * i;
    Value key = fields == 2 ? zx(row[0]) : tuple(row, 2);
    Value value = fields == 2 ? zx(row[1]) : tuple(row + 2, 2);
    zx_set(entries, i, zx_list(key, value));
  }
  return zxv_new_map(entries);
}

static void zx_module_init(void) {
  zxv_export("IMPORT_MAPPING",
             mapping(import_mapping, sizeof import_mapping / sizeof *import_mapping, 2),
             "Map<string,string>");
  zxv_export("REVERSE_IMPORT_MAPPING",
             mapping(reverse_import_mapping,
                     sizeof reverse_import_mapping / sizeof *reverse_import_mapping, 2),
             "Map<string,string>");
  zxv_export("NAME_MAPPING",
             mapping(name_mapping, sizeof name_mapping / sizeof *name_mapping, 4),
             "Map<[string,string], [string,string]>");
  zxv_export("REVERSE_NAME_MAPPING",
             mapping(reverse_name_mapping,
                     sizeof reverse_name_mapping / sizeof *reverse_name_mapping, 4),
             "Map<[string,string], [string,string]>");
  zxv_export(
      "PYTHON2_EXCEPTIONS",
      tuple(python2_exceptions, sizeof python2_exceptions / sizeof *python2_exceptions),
      "readonly string[]");
  zxv_export("MULTIPROCESSING_EXCEPTIONS",
             tuple(multiprocessing_exceptions, sizeof multiprocessing_exceptions /
                                                   sizeof *multiprocessing_exceptions),
             "readonly string[]");
  zxv_export("PYTHON3_OSERROR_EXCEPTIONS",
             tuple(python3_oserror_exceptions, sizeof python3_oserror_exceptions /
                                                   sizeof *python3_oserror_exceptions),
             "readonly string[]");
  zxv_export(
      "PYTHON3_IMPORTERROR_EXCEPTIONS",
      tuple(python3_importerror_exceptions, sizeof python3_importerror_exceptions /
                                                sizeof *python3_importerror_exceptions),
      "readonly string[]");
}
