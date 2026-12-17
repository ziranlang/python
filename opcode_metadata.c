/* Release-pinned CPython opcode metadata. See opcode_metadata_data.h and
 * LICENSE-CPython.txt. Mutable containers are constructed anew per module init;
 * there is no embedded Python interpreter or host dependency. */
#include <stddef.h>
#include <zx.h>
#include "opcode_metadata_data.h"

static Value opcode_map(const OpcodeEntry *entries, size_t count) {
  Value pairs = zx_array();
  for (size_t i = 0; i < count; i++) {
    zx_set(pairs, i, zx_list(entries[i].name, entries[i].opcode));
  }
  return zxv_new_map(pairs);
}

static Value specialization_map(void) {
  Value pairs = zx_array();
  Value values = zx_array();
  const char *previous = NULL;
  size_t pair_index = 0;
  size_t value_index = 0;
  for (size_t i = 0; i < sizeof specializations / sizeof *specializations; i++) {
    const SpecializationEntry *entry = &specializations[i];
    if (!previous || !zxv_equal(zx(previous), zx(entry->name))) {
      values = zx_array();
      value_index = 0;
      zx_set(pairs, pair_index++, zx_list(entry->name, values));
      previous = entry->name;
    }
    zx_set(values, value_index++, entry->specialization);
  }
  return zxv_new_map(pairs);
}

static void zx_module_init(void) {
  zxv_export("_specializations", specialization_map(), "Map<string, string[]>");
  zxv_export("_specialized_opmap",
             opcode_map(specialized_opmap,
                        sizeof specialized_opmap / sizeof *specialized_opmap),
             "Map<string, number>");
  zxv_export("opmap", opcode_map(opmap, sizeof opmap / sizeof *opmap),
             "Map<string, number>");
  zxv_export("HAVE_ARGUMENT", zx(OPCODE_HAVE_ARGUMENT), "number");
  zxv_export("MIN_INSTRUMENTED_OPCODE", zx(OPCODE_MIN_INSTRUMENTED), "number");
}
