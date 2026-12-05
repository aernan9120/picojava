#ifndef PJVM_CONFIG_H
#define PJVM_CONFIG_H

#define PJVM_VERSION "0.9.7"

#ifdef PJVM_PICO
  /* The interpreter runs from flash (through the 16KB XIP cache) to leave
   * SRAM for the Java heap. Define PJVM_HOT_RAM to place it in SRAM. */
  #ifdef PJVM_HOT_RAM
  #define HOT __attribute__((section(".time_critical.pjvm")))
  #else
  #define HOT
  #endif
  #define PJVM_MAIN_STACK_SLOTS   (8 * 1024)    /* 32KB */
  #define PJVM_THREAD_STACK_SLOTS (2 * 1024)    /* 8KB */
#else
  #define HOT
  #define PJVM_MAIN_STACK_SLOTS   (64 * 1024)
  #define PJVM_THREAD_STACK_SLOTS (16 * 1024)
#endif

/* instructions executed per scheduling quantum */
#define PJVM_TIME_SLICE 2000
/* max open files */
#define PJVM_MAX_FILES 16

#endif
