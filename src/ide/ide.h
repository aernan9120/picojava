/* PicoJVM IDE: Java editor + on-device compiler front end */
#ifndef PJVM_IDE_H
#define PJVM_IDE_H

typedef struct IdeHooks {
    /* run main_class with classpath dir; returns when the program ended
     * (after the user acknowledged the exit message) */
    void (*run)(const char *dir, const char *main_class);
} IdeHooks;

/* Runs the editor. Returns when the user asks for the app launcher (F10). */
void ide_main(const IdeHooks *hooks);

#endif
