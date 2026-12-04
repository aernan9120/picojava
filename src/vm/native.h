#ifndef PJVM_NATIVE_H
#define PJVM_NATIVE_H
#include "vm.h"

typedef struct NativeEntry {
    const char *cls;
    const char *name;
    const char *desc;   /* NULL matches any descriptor */
    NativeFn    fn;
} NativeEntry;

#define NATIVE(fname) static int fname(Thread *t, Method *m, Slot *args, Slot *ret)
#define UNUSED_NATIVE_ARGS (void)t; (void)m; (void)args; (void)ret

#define FIELD_PTR(o, off, type) ((type *)((uint8_t *)(o) + (off)))

extern const NativeEntry natives_lang[];
extern const NativeEntry natives_io[];
extern const NativeEntry natives_picocalc[];

/* helpers */
Object *make_string_array(Thread *t, int n);
char   *java_name(const Symbol *s, char *buf, size_t n);   /* '/' -> '.' */
void    fmt_double(double d, bool is_float, char *out);

#endif
