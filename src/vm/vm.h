/*
 * PicoJVM - a small Java Virtual Machine for the ClockworkPi PicoCalc
 * (RP2350, Waveshare RP2350B-Plus-W) and for Linux hosts (testing).
 *
 * Core type definitions shared by every VM module.
 */
#ifndef PJVM_VM_H
#define PJVM_VM_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>

#include "config.h"

typedef int8_t   jbyte;
typedef uint8_t  jboolean;
typedef uint16_t jchar;
typedef int16_t  jshort;
typedef int32_t  jint;
typedef int64_t  jlong;
typedef float    jfloat;
typedef double   jdouble;

typedef uint8_t  u1;
typedef uint16_t u2;
typedef uint32_t u4;

/* ------------------------------------------------------------------ */
/* Basic VM structures                                                 */
/* ------------------------------------------------------------------ */

struct Class;
struct Method;
struct Field;
struct Thread;
struct Frame;

/* An interpreter slot. Pointer-sized so a reference fits in one slot.
 * long/double take two slots (as in the JVM spec); the 8-byte value is
 * memcpy'd starting at the first slot (on 64-bit hosts only the first
 * slot is actually used). */
typedef union Slot {
    jint      i;
    jfloat    f;
    void     *ref;
    uintptr_t raw;
} Slot;

static inline jlong slot_get_long(const Slot *p) { jlong v; memcpy(&v, p, 8); return v; }
static inline void slot_set_long(Slot *p, jlong v) { memcpy(p, &v, 8); }
static inline jdouble slot_get_double(const Slot *p) { jdouble v; memcpy(&v, p, 8); return v; }
static inline void slot_set_double(Slot *p, jdouble v) { memcpy(p, &v, 8); }

/* Every heap object starts with this header. */
typedef struct Object {
    struct Class *cls;
    uint32_t      monitor;   /* index into monitor table, 0 = none */
#if UINTPTR_MAX > 0xffffffffu
    uint32_t      pad_;
#endif
} Object;

typedef struct Array {
    Object  hdr;
    jint    length;
} Array;

#define ARRAY_DATA_OFFSET ((sizeof(Object) + sizeof(jint) + 7) & ~(size_t)7)
#define ARRAY_DATA(a)  ((void *)((uint8_t *)(a) + ARRAY_DATA_OFFSET))
#define ARR_LEN(a)     (((Array *)(a))->length)

/* Interned symbol (UTF-8, modified-UTF8 as found in class files). */
typedef struct Symbol {
    const char    *str;      /* NOT necessarily NUL terminated */
    uint16_t       len;
    uint32_t       hash;
    struct Symbol *next;
} Symbol;

/* Primitive / element type codes (match newarray atype values) */
enum {
    T_BOOLEAN = 4, T_CHAR = 5, T_FLOAT = 6, T_DOUBLE = 7,
    T_BYTE = 8, T_SHORT = 9, T_INT = 10, T_LONG = 11,
    T_OBJECT = 12, T_VOID = 13
};

/* Access flags */
#define ACC_PUBLIC       0x0001
#define ACC_PRIVATE      0x0002
#define ACC_PROTECTED    0x0004
#define ACC_STATIC       0x0008
#define ACC_FINAL        0x0010
#define ACC_SYNCHRONIZED 0x0020
#define ACC_SUPER        0x0020
#define ACC_VOLATILE     0x0040
#define ACC_BRIDGE       0x0040
#define ACC_TRANSIENT    0x0080
#define ACC_VARARGS      0x0080
#define ACC_NATIVE       0x0100
#define ACC_INTERFACE    0x0200
#define ACC_ABSTRACT     0x0400
#define ACC_STRICT       0x0800
#define ACC_SYNTHETIC    0x1000
#define ACC_ANNOTATION   0x2000
#define ACC_ENUM         0x4000

/* Constant pool tags */
enum {
    CONST_Utf8 = 1, CONST_Integer = 3, CONST_Float = 4, CONST_Long = 5,
    CONST_Double = 6, CONST_Class = 7, CONST_String = 8, CONST_Fieldref = 9,
    CONST_Methodref = 10, CONST_InterfaceMethodref = 11, CONST_NameAndType = 12,
    CONST_MethodHandle = 15, CONST_MethodType = 16, CONST_Dynamic = 17,
    CONST_InvokeDynamic = 18, CONST_Module = 19, CONST_Package = 20
};

/* Native method return codes */
enum {
    NAT_OK = 0,      /* result in *ret, continue                     */
    NAT_EXC,         /* exception pending in t->exception           */
    NAT_PUSHED,      /* a Java frame was pushed; its result is ours */
    NAT_BLOCK,       /* thread blocked; re-execute invoke later     */
    NAT_YIELD        /* result in *ret, then reschedule              */
};

typedef int (*NativeFn)(struct Thread *t, struct Method *m, Slot *args, Slot *ret);

typedef struct Field {
    struct Class *cls;
    Symbol       *name;
    Symbol       *desc;
    uint16_t      access;
    uint8_t       type;        /* descriptor char: B C D F I J S Z L [ */
    uint8_t       size;
    uint32_t      offset;      /* instance: byte offset in object; static: byte offset in statics */
    uint16_t      const_idx;   /* ConstantValue cp index (statics) or 0 */
} Field;

struct LambdaInfo;

typedef struct Method {
    struct Class *cls;
    Symbol       *name;
    Symbol       *desc;
    const u1     *code;         /* bytecode (code length is the u4 just before it);
                                   LambdaInfo* for synthetic lambda methods (MF_LAMBDA) */
    NativeFn      native;
    uint16_t      access;
    uint16_t      max_stack;
    uint16_t      max_locals;
    uint16_t      arg_slots;    /* including 'this' */
    int16_t       vtable_index; /* -1 if not virtual */
    uint8_t       ret_type;     /* descriptor char of return type */
    uint8_t       flags;
} Method;

#define METHOD_CODE_LEN(m) rd_u4((m)->code - 4)
#define METHOD_LAMBDA(m)   ((struct LambdaInfo *)(void *)(m)->code)
const u1 *method_exc_table(Method *m, int *count);

#define MF_CONSTRUCTOR 0x01
#define MF_CLINIT      0x02
#define MF_CALLER_SENSITIVE 0x04
#define MF_LAMBDA      0x08

/* Class states */
enum { CS_LOADED = 0, CS_LINKED, CS_INITIALIZING, CS_INITIALIZED, CS_ERROR };

struct ClassPathEntry;

typedef struct Class {
    Object        *mirror;      /* java.lang.Class instance */
    Symbol        *name;        /* internal name, e.g. java/lang/String */
    struct Class  *super;
    struct Class **interfaces;
    uint16_t       n_interfaces;
    uint16_t       access;
    uint8_t        state;
    uint8_t        is_array;
    uint8_t        is_primitive;
    uint8_t        elem_type;   /* arrays: T_xxx of component; primitives: own type */
    uint8_t        elem_size;   /* arrays: size of an element in bytes */
    uint8_t        dims;
    uint16_t       major_version;
    struct Thread *init_thread;
    struct Class  *component;   /* arrays */
    struct Class  *array_class; /* cached [this */

    const u1      *data;        /* class file bytes (flash or heap) */
    uint32_t       data_len;
    uint16_t       cp_count;
    uint16_t       n_cp_slots;
    const uint32_t *cp_off;     /* offset of each cp entry's tag (flash for built-in classes) */
    const uint16_t *cp_slot;    /* cp index -> cache slot (0 = not cached); flash for built-in classes */
    void         **cp_cache;    /* resolved entries, indexed by slot */

    Field         *fields;
    uint16_t       n_fields;
    Method        *methods;
    uint16_t       n_methods;
    Method       **vtable;
    uint16_t       vtable_len;
    uint16_t       n_ref_offsets;
    uint16_t      *ref_offsets; /* byte offsets of reference fields (incl. super) */
    uint32_t       instance_size;
    uint8_t       *statics;
    uint32_t       statics_size;
    uint16_t       n_static_refs;
    uint16_t      *static_ref_offsets;
    Symbol        *source_file;
    const u1      *bootstrap_methods; /* BootstrapMethods attribute body */
    struct ClassPathEntry *source;
    struct Class  *next;        /* global list */
    struct Class  *hash_next;   /* class table chain */
} Class;

/* Interpreter frame. Lives on the thread's Java stack directly after the
 * frame's local variables; the operand stack follows it. */
typedef struct Frame {
    struct Frame *prev;
    Method       *m;
    const u1     *pc;
    Slot         *locals;
    Slot         *sp;       /* saved operand stack pointer */
    Slot         *stack;    /* operand stack base */
    Class        *clinit;   /* class being initialised by this frame */
    Object       *lock;     /* monitor held by synchronized method */
    Object       *ret_obj;  /* result override (constructor refs) */
    uint8_t       flags;
    uint8_t       conv;     /* return conversion target type */
} Frame;

/* Frame flags */
#define FF_REEXEC    0x01   /* caller re-executes its instruction, result discarded */
#define FF_RET_OBJ   0x02   /* return ret_obj instead of method result */
#define FF_CONV      0x04   /* convert return value to 'conv' type */
#define FF_DISCARD   0x08   /* discard result, caller still advances */
#define FF_STOP      0x10   /* nested run: stop interpreter when this frame returns */

enum { TS_NEW = 0, TS_RUNNABLE, TS_BLOCKED, TS_WAITING, TS_SLEEPING, TS_REACQUIRE, TS_IOWAIT, TS_TERMINATED };

typedef struct Thread {
    Object        *jthread;
    Slot          *stack_base;
    Slot          *stack_end;
    Frame         *frame;
    Object        *exception;
    uint8_t        state;
    uint8_t        phase;        /* for re-entrant blocking natives */
    uint8_t        interrupted;
    uint8_t        daemon;
    uint8_t        timed;
    uint8_t        notified;
    uint64_t       wake_time;    /* us */
    Object        *wait_obj;     /* monitor waited for / blocked on */
    uint32_t       saved_count;  /* monitor recursion count saved by wait() */
    uint32_t       id;
    int            native_depth;
    Object        *stack_obj;    /* heap array backing the stack (and struct), if not malloc'd */
    uint8_t        in_heap;      /* Thread struct lives inside stack_obj */
    Slot           nested_ret[2];
    struct Thread *next;
} Thread;

typedef struct Monitor {
    Thread  *owner;
    uint32_t count;
    Object  *obj;       /* 0 when free */
    uint32_t next_free;
} Monitor;

/* Class path entries */
enum { CPE_RT = 0, CPE_DIR, CPE_JAR };
typedef struct ClassPathEntry {
    int   kind;
    char *path;
    void *jar;      /* jar handle */
    struct ClassPathEntry *next;
} ClassPathEntry;

/* ------------------------------------------------------------------ */
/* Global VM state                                                     */
/* ------------------------------------------------------------------ */

typedef struct VM {
    Class   *classes;          /* list of all loaded classes */
    Class  **class_table;
    uint32_t class_table_size;
    ClassPathEntry *classpath;

    Thread  *threads;
    Thread  *current;
    uint32_t next_thread_id;
    int      exit_requested;
    int      exit_code;

    /* well known classes */
    Class *c_Object, *c_Class, *c_String, *c_Throwable, *c_Thread, *c_Cloneable,
          *c_Serializable, *c_charArray, *c_byteArray, *c_ObjectArray, *c_StringArray,
          *c_StackTraceElement, *c_Integer, *c_Long, *c_Short, *c_Byte, *c_Character,
          *c_Boolean, *c_Float, *c_Double, *c_Void, *c_Enum, *c_longArray, *c_intArray;
    Class *prim[16];           /* primitive classes by T_ code */

    /* well known field offsets */
    uint32_t off_String_value, off_String_hash, off_Class_vmref, off_Thread_vmref,
             off_Thread_name, off_Thread_daemon, off_Thread_priority,
             off_Throwable_message, off_Throwable_backtrace, off_Throwable_cause,
             off_box_value[16], off_Enum_name, off_Enum_ordinal;

    Object *oom_error;         /* preallocated */
    Object *main_thread_obj;

    char   *user_dir;
    char   *java_home;
    Object **intern_table;
    uint32_t intern_count, intern_size;

    Monitor *monitors;
    uint32_t monitor_count, monitor_cap, monitor_free;

    uint32_t lambda_counter;
    uint32_t gc_count;
    uint64_t start_time_us;
    void    *c_stack_top;
    int      verbose;
} VM;

extern VM vm;

/* ------------------------------------------------------------------ */
/* Module APIs                                                         */
/* ------------------------------------------------------------------ */

/* util.c */
void   vm_fatal(const char *fmt, ...) __attribute__((noreturn));
void   vm_printf(const char *fmt, ...);
void   vm_log(const char *fmt, ...);
static inline u2 rd_u2(const u1 *p) { return (u2)((p[0] << 8) | p[1]); }
static inline u4 rd_u4(const u1 *p) { return ((u4)p[0] << 24) | ((u4)p[1] << 16) | ((u4)p[2] << 8) | p[3]; }
uint32_t hash_bytes(const void *p, size_t n);

/* symbol.c */
void    sym_init(void);
Symbol *sym_intern(const char *s, size_t len);
Symbol *sym_c(const char *cstr);
bool    sym_eq_c(const Symbol *s, const char *cstr);
char   *sym_to_cstr(const Symbol *s, char *buf, size_t n);

/* memory: meta.c */
void   meta_init(void *sram_block, size_t size);
void  *meta_alloc(size_t size);      /* zeroed, permanent (until VM reset) */
char  *meta_strdup(const char *s);
size_t meta_used(void);

/* heap.c */
void    heap_init(void *base, size_t size);
Object *gc_alloc_object(Class *cls);
Object *gc_alloc_array(Class *arr_cls, jint len);
void   *gc_alloc_pinned(size_t size);  /* never freed, not scanned */
void    gc_collect(void);
bool    heap_is_object(const void *p);
size_t  heap_free_bytes(void);
size_t  heap_largest_free(void);
void    vm_dump_where(void (*out)(const char *, size_t));
void   *heap_take_top(size_t *size, size_t min);
void    gc_pinned_shrink(void *p, size_t new_size);
unsigned sym_count(void);
size_t  heap_total_bytes(void);
size_t  object_size(Object *o);
void    gc_add_root(Object **slot);

/* class.c */
void    class_init_system(void);
Class  *class_load(Thread *t, Symbol *name);           /* may set t->exception */
Class  *class_load_c(Thread *t, const char *name);
Class  *class_find_loaded(Symbol *name);
Class  *class_array_of(Thread *t, Class *component);
Class  *class_from_descriptor(Thread *t, const char *desc, size_t len);
Class  *class_define(Thread *t, const u1 *data, uint32_t len, ClassPathEntry *src, const uint32_t *cpoffs, const uint16_t *cpslots);
bool    class_link(Thread *t, Class *c);
Method *class_find_method(Class *c, Symbol *name, Symbol *desc);  /* searches supers & interfaces */
Method *class_find_method_c(Class *c, const char *name, const char *desc);
Method *class_find_declared_method(Class *c, Symbol *name, Symbol *desc);
Method *class_lookup_virtual(Class *c, Symbol *name, Symbol *desc);
Method *class_lookup_interface(Class *c, Symbol *name, Symbol *desc);
Field  *class_find_field(Class *c, Symbol *name, Symbol *desc);
Field  *class_find_field_c(Class *c, const char *name);
bool    class_is_subclass(Class *c, Class *of);           /* assignable */
bool    instance_of(Object *o, Class *c);
Object *class_mirror(Class *c);
Class  *mirror_to_class(Object *mirror);
uint32_t field_offset_c(Class *c, const char *name);
int     desc_arg_slots(const char *desc, size_t len);
Class  *class_make_synthetic(Thread *t, const char *name, Class *super, Class **ifaces, int nif,
                             int extra_field_bytes, uint16_t *ref_offs, int nref);
void    class_add_method(Class *c, Method *m);
void    classpath_add(const char *path);
void    classpath_clear(void);
const u1 *classpath_load_bytes(const char *name, uint32_t *len, ClassPathEntry **src, const uint32_t **cpoffs, const uint16_t **cpslots);

/* rt image (generated) */
extern const u1 rt_image[];
extern const uint32_t rt_image_size;
const u1 *rt_find_class(const char *name, size_t nlen, uint32_t *len, const uint32_t **cpoffs, const uint16_t **cpslots);

/* resolve.c */
Class  *resolve_class(Thread *t, Class *c, u2 idx);
Field  *resolve_field(Thread *t, Class *c, u2 idx, bool is_static);
Method *resolve_method(Thread *t, Class *c, u2 idx);
Object *resolve_string(Thread *t, Class *c, u2 idx);
Symbol *cp_utf8(Class *c, u2 idx);
void    cp_class_name(Class *c, u2 idx, const char **s, size_t *len);
void    cp_name_and_type(Class *c, u2 nat_idx, Symbol **name, Symbol **desc);

/* string.c */
Object *str_new_utf8(Thread *t, const char *s, size_t len);   /* modified UTF-8 / UTF-8 */
Object *str_new_c(Thread *t, const char *s);
Object *str_new_chars(Thread *t, const jchar *c, jint len);
Object *str_intern(Thread *t, Object *s);
Object *str_intern_utf8(Thread *t, const char *s, size_t len);
char   *str_to_cstr(Object *s, char *buf, size_t n);     /* UTF-8 */
char   *str_to_cstr_alloc(Object *s);                    /* malloc'd */
jint    str_length(Object *s);
const jchar *str_chars(Object *s);
bool    str_eq_c(Object *s, const char *c);
size_t  utf8_to_jchars(const char *s, size_t len, jchar *out);  /* returns count */
size_t  jchars_utf8_len(const jchar *c, size_t n);
size_t  jchars_to_utf8(const jchar *c, size_t n, char *out);

/* thread.c */
Thread *thread_new(Object *jthread, size_t stack_slots);
void    thread_free(Thread *t);
bool    monitor_enter(Thread *t, Object *o);    /* false => would block */
int     monitor_exit(Thread *t, Object *o);     /* -1 if not owner */
bool    monitor_owned(Thread *t, Object *o);
Monitor *monitor_get(Object *o, bool create);
void    monitor_free_for(Object *o);
int     obj_wait(Thread *t, Object *o, jlong ms);
int     obj_notify(Thread *t, Object *o, bool all);
Thread *sched_next(void);
void    sched_wake_check(void);
uint64_t vm_time_us(void);

/* interp.c */
int     interp_run(void);                       /* run until all threads finish */
Frame  *push_frame(Thread *t, Method *m, Slot *args);
int     invoke_method(Thread *t, Method *m, Slot *args, Slot *ret); /* from a native */
int     call_java(Thread *t, Method *m, Slot *args, Slot *ret);     /* nested, synchronous */
void    throw_new(Thread *t, const char *cls, const char *msg);
void    throw_newf(Thread *t, const char *cls, const char *fmt, ...);
void    throw_npe(Thread *t);
Object *exception_new(Thread *t, const char *cls, const char *msg);
void    fill_backtrace(Thread *t, Object *throwable, int skip);
int     method_line_number(Method *m, uint32_t pc);
int     ensure_initialized(Thread *t, Class *c);  /* 0 ok, NAT_PUSHED, NAT_EXC, NAT_BLOCK */
void    print_exception_fallback(Thread *t, Object *e);

/* native.c */
NativeFn native_lookup(Class *c, Method *m);
void     natives_init(void);
Object  *box_value(Thread *t, int type, const Slot *v);
bool     unbox_value(Thread *t, Object *o, int type, Slot *out);

/* invokedynamic.c */
int     indy_execute(Thread *t, Class *c, u2 idx, Slot **spp, Frame *f);

/* vm.c */
typedef struct VMOptions {
    void  *heap_base;
    size_t heap_size;
    void  *meta_base;
    size_t meta_size;
    size_t main_stack_slots;
    const char *classpath;
    const char *user_dir;
    int verbose;
} VMOptions;
int  vm_run_main(const VMOptions *opt, const char *main_class, int argc, char **argv);

/* constant pool cache access (lvalue) */
#define CP_CACHE(c, idx) ((c)->cp_cache[(c)->cp_slot[(idx)]])

/* helpers */
static inline jchar *char_array_data(Object *a) { return (jchar *)ARRAY_DATA(a); }

#define LIKELY(x)   __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

#endif
