#ifndef PJVM_CLASSINFO_H
#define PJVM_CLASSINFO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Read the internal class name (e.g. "com/foo/Main") from a class file on disk. */
bool classinfo_name_of_file(const char *path, char *out, size_t n);
/* Given /dir/com/foo/Main.class and com/foo/Main, compute classpath root "/dir". */
void classinfo_root_for(const char *path, const char *cls, char *out, size_t n);

#endif
