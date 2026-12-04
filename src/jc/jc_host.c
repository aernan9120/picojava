/* host command line: jc DIR [PrimaryFile.java]  - compiles all .java files in DIR */
#include "jc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

void host_set_sd_root(const char *p);

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: jc DIR [Primary.java]\n"); return 2; }
    char dir[PATH_MAX];
    if (!realpath(argv[1], dir)) { perror(argv[1]); return 2; }
    host_set_sd_root("");
    size_t kb = 4096;
    const char *e = getenv("JC_MEM_KB");
    if (e) kb = (size_t)atoi(e);
    void *mem = malloc(kb * 1024);
    jm_init(mem, kb * 1024);
    JcOptions o = {0};
    o.dir = dir;
    o.verbose = getenv("JC_VERBOSE") != NULL;
    int rc = jc_compile(&o, argc > 2 ? argv[2] : NULL);
    if (rc) {
        if (jc_err.line) printf("%s:%d:%d: error: %s\n", jc_err.file, jc_err.line, jc_err.col, jc_err.msg);
        else printf("%s: error: %s\n", jc_err.file, jc_err.msg);
        return 1;
    }
    printf("ok: %d classes, main=%s, peak memory %u KB\n", o.classes_written, o.main_class[0] ? o.main_class : "-",
           (unsigned)(jm_peak() / 1024));
    return 0;
}
