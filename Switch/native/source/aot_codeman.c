// AOT builds only (PEGGLE_AOT, see ../aot.sh): link-time wrappers (-Wl,--wrap, see the Makefile) around mono-nx's
// mono_codeman_enable_write_ex / mono_codeman_disable_write_ex.
//
// On the Switch code memory is W^X, so mono-nx maps every JIT area twice and these functions translate between
// the executable (rx) and the writable (rw) view. With AOT, mono also hands them memory that isn't in any JIT
// area: for example in mini-runtime.c (MONO_PATCH_INFO_SWITCH) an AOT method's jump tables are allocated from the
// ordinary heap, which is already writable. mono-nx only lets such addresses through in MONO_AOT_MODE_FULL and
// otherwise asserts ("jit area not found"), but we run MONO_AOT_MODE_INTERP so the interpreter can handle what
// wasn't compiled. Here an address outside every JIT area is returned unchanged, which is what mono-nx does in
// MONO_AOT_MODE_FULL; addresses inside a JIT area still go through mono-nx.
#ifdef PEGGLE_AOT

#include <stddef.h>
#include <stdint.h>

// From mono-nx's src/mono/mono/utils/mono-codeman-libnx.h (not installed with the runtime headers).
typedef enum {
    JIT_AREA_LOOKUP_BY_RX,
    JIT_AREA_LOOKUP_BY_RW,
} JIT_AREA_LOOKUP;
void *nx_jit_find_area(void *address, JIT_AREA_LOOKUP type, ptrdiff_t *offset);

uint8_t *__real_mono_codeman_enable_write_ex(void *address, const char *trace_line);
uint8_t *__real_mono_codeman_disable_write_ex(void *address, const char *trace_line);

uint8_t *__wrap_mono_codeman_enable_write_ex(void *address, const char *trace_line)
{
    if (address && !nx_jit_find_area(address, JIT_AREA_LOOKUP_BY_RX, NULL))
        return (uint8_t *)address;
    return __real_mono_codeman_enable_write_ex(address, trace_line);
}

uint8_t *__wrap_mono_codeman_disable_write_ex(void *address, const char *trace_line)
{
    if (address && !nx_jit_find_area(address, JIT_AREA_LOOKUP_BY_RW, NULL))
        return (uint8_t *)address;
    return __real_mono_codeman_disable_write_ex(address, trace_line);
}

#endif
