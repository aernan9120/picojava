# PicoJVM — Java for the ClockworkPi PicoCalc (RP2350B)

A Java Virtual Machine written in C for the PicoCalc fitted with a
**Waveshare RP2350B-Plus-W** (16 MB flash). It includes an on-device IDE and
Java compiler, and runs `.class` / `.jar` files straight from the SD card, from
the root or any subfolder. The firmware is a normal UF2 and works with **uf2loader**: it never
writes to flash.

## Quick start

1. Copy `build/sdcard/pico2-apps/picojvm.uf2` to `/pico2-apps/` on the SD card
   (for uf2loader), or flash it directly in BOOTSEL mode.
2. Copy the `build/sdcard/java/` folder to the SD card.
3. Boot PicoJVM. It starts in the **IDE** (a Java editor with a built-in
   compiler). Shift+F5 (F10) switches to the **app launcher** and back.

## The IDE

Write Java on the PicoCalc and run it. The bar at the bottom shows the main
function keys; F9 lists them all (F6-F10 are Shift+F1-F5):

| Key | Action |
|---|---|
| F1 | open a `.java` file (browse folders; in the browser F2 makes a new folder and F3 a new class there) |
| F2 / Ctrl+S | save |
| F3 | new class: `Name` creates `Name.java` with a `main` method next to the open file; `folder/Name` also creates the folder |
| F4 / Ctrl+F | find (F4 again: next match) |
| **F5** / Ctrl+R | **save, compile and run** |
| F6 / Ctrl+G | go to line |
| F7 | compile only |
| F8 / Ctrl+Z | undo |
| F9 | help |
| F10 | app launcher |
| arrows, Home, End, PgUp, PgDn | move the cursor (Home: first non-blank, then column 1) |
| Ctrl+arrows (Shift+arrows over USB) | select |
| Ctrl+C / Ctrl+X / Ctrl+V | copy / cut / paste (no selection: the whole line) |
| Ctrl+A | select all |
| Tab | 4 spaces; Enter keeps the indentation (one level more after `{`) |

Syntax colours match Code.org's Java Lab (dark theme): `class`, `new`,
`import`, `void` and control keywords purple; modifiers (`public`, `static`...),
primitive types and class names yellow; variables and declared names coral;
method calls blue; operators and `.member` cyan; strings green; numbers and
`true`/`false`/`null` orange; comments grey.

Compiling builds **every `.java` file in the file's folder**, so a class in
`Util.java` can be used from `Main.java` in the same folder without any import.
The `.class` files are written next to the sources (the launcher can run them
too). You can also put `.java` files on the card from a computer and open them
with F1. Compile errors show the message and put the cursor on the offending
line (opening the other file if the error is there).

The compiler (`src/jc`) supports the Java language up to records, `var`,
switch expressions, text blocks and `instanceof` patterns: classes, interfaces
with default methods, abstract classes, enums, records, inner / nested / local /
anonymous classes, generics (with inference), lambdas, method references,
varargs, autoboxing, enhanced for, labeled break/continue, try/catch/finally,
try-with-resources, `synchronized`, string/enum switches. Not supported:
enum constants with bodies, annotation processing, `assert` (ignored, as on a
standard JVM). It runs in the RAM that Java programs use when they run, so the
editor saves your file before running and reopens it afterwards (undo history
does not survive a run). If a big project does not fit in the spare RAM, the
build retries using the editor's buffers as well and then reopens the file,
which clears undo. The 116-check `Torture.java` builds on the device this way
(about 300 KB).

## The app launcher

Shows folders, `.class` and `.jar` files:

| Key | Action |
|---|---|
| ↑ ↓ PgUp PgDn Home End | move |
| Enter / → | open folder / run program |
| Backspace / ← / Esc | parent folder |
| A | toggle showing all files |
| R | re-mount SD card (after swapping cards) |
| F10 | back to the IDE |
| Ctrl+C or Break | stop the running program |

A `.class` file in a package (e.g. `/apps/com/me/Main.class` with `package com.me`)
is run with `/apps` as its classpath automatically. A `.jar` needs a `Main-Class`
in its manifest. The working directory (`user.dir`) is the program's folder.
Output also goes to USB serial, and USB serial input acts as keyboard input.

## Writing programs

Compile against the PicoCalc runtime (`build/picocalc-rt.jar`) so you only use
APIs that exist on the device:

```bash
javac -source 8 -target 8 -bootclasspath build/picocalc-rt.jar -d out MyApp.java
```

Newer syntax (records, `var`, switch expressions, text blocks) also works if
you compile with `javac --release 17 -cp build/picocalc-rt.jar ...`. In that
mode javac checks `java.*` calls against the desktop JDK, so make sure what
you call exists in this runtime (see the list below).

Make a jar: `jar cfe MyApp.jar MyApp -C out .`

### What's supported

* **Language/VM:** the full JVM instruction set, class versions up to 69 (Java 25),
  interfaces with default/static methods, inner/anonymous classes, enums,
  records, lambdas and method references (`invokedynamic` via LambdaMetafactory),
  Java 9+ string concatenation, exceptions with stack traces and line numbers,
  `synchronized`/`wait`/`notify`, threads (green threads, preemptive time slicing),
  static initialisers, arrays incl. multi-dimensional, `instanceof`/casts,
  a mark & sweep GC with weak references, and `Class.forName`/`newInstance`.
* **java.lang:** Object, String, StringBuilder/Buffer, all wrappers, Math,
  System, Runtime, Thread, ThreadLocal, Enum, Record, Throwable plus the usual exceptions.
* **java.util:** ArrayList, LinkedList, Vector, Stack, HashMap, LinkedHashMap,
  TreeMap, Hashtable, Properties, HashSet, LinkedHashSet, TreeSet, ArrayDeque,
  PriorityQueue, EnumSet/EnumMap, IdentityHashMap, Collections, Arrays, Objects,
  Optional*, Random, Scanner, Formatter (`String.format`/`printf`), StringJoiner,
  StringTokenizer, BitSet, UUID, Date, Timer, Iterator/Comparator and friends.
* **java.util.function / stream:** all functional interfaces; Stream, IntStream,
  LongStream, DoubleStream, Collectors (groupingBy, partitioningBy, toMap,
  joining, …). Streams are lazy and sequential.
* **java.util.regex:** Pattern/Matcher (classes, groups, named groups,
  backreferences, lazy/possessive quantifiers, look-around, flags). Also used by
  `String.split/matches/replaceAll`.
* **java.util.concurrent:** atomics, ConcurrentHashMap, CopyOnWriteArrayList,
  blocking queues, ExecutorService/Executors, Future, CountDownLatch, Semaphore,
  ReentrantLock, TimeUnit.
* **java.io / java.nio.file:** File, FileInput/OutputStream, FileReader/Writer,
  RandomAccessFile, Buffered*, Data*, PrintStream/PrintWriter, InputStreamReader,
  ByteArray*/String*/CharArray* streams; `Files`/`Paths` basics. UTF-8 by default.
* **java.math:** BigInteger, BigDecimal.
* **picocalc.\*** (device API):
  * `Display`: fillRect, lines, circles, triangles, text (2 fonts), RGB565 blit, backlight
  * `Canvas`: off-screen image for flicker-free graphics
  * `Keyboard`: raw key events, key state
  * `Terminal`: clear, cursor, colours (System.out also understands ANSI escapes)
  * `Sound`: tones and 8-bit PCM on the speakers
  * `GPIO`: spare header pins and ADC
  * `Sys`: battery, PSRAM size, uptime, reboot
  * `PSRAM`: the PicoCalc's 8 MB PSRAM chip as bulk storage (see below)

**Not supported:** reflection of methods and fields (`getMethod`, `Field`), custom
ClassLoaders, serialization, AWT/Swing, networking (Wi-Fi is not used), JNI,
and `java.time`/`java.text`. `TreeMap.subMap`-style views return copies.

## RP2040 (untested)

There is also an **untested** build for a PicoCalc with an original Raspberry
Pi Pico (RP2040): [`firmware/picojvm-rp2040.uf2`](firmware/picojvm-rp2040.uf2)
(for uf2loader: `/pico1-apps` on the SD card). It has no PSRAM and only about
120 KB of Java heap, so it is meant for small programs: the IDE works with a
24 KB text buffer, and big projects (like `Torture`) will not fit. It has not
been tried on real hardware yet. Build it with:

```bash
mkdir -p build-rp2040 && cd build-rp2040
cmake .. -DPICO_SDK_PATH=~/pico-sdk -DPICO_BOARD=pico -DPICO_PLATFORM=rp2040 && make -j
```

## Hardware notes

| Function | Pins |
|---|---|
| LCD (ST7365P/ILI9488, 320×320, SPI1) | SCK 10, MOSI 11, MISO 12, CS 13, DC 14, RST 15 |
| Keyboard / battery / backlight (STM32, I2C1 @ 0x1F) | SDA 6, SCL 7 |
| SD card (SPI0) | MISO 16, CS 17, SCK 18, MOSI 19 |
| Audio PWM | 40 (L), 41 (R) on the Waveshare board (its header pins 31/32; 26/27 on a Pico) |
| PSRAM on the Waveshare board itself (not fitted on most) | QMI chip select 47 |
| PicoCalc mainboard PSRAM (PIO SPI) | CS 20, SCK 21, SIO0-3 on 2-5 |

The VM and launcher run on core 1 with a 48 KB stack. Core 0 polls the
keyboard and USB and redraws the text console at up to 30 fps. The Java heap
is the RP2350's own SRAM (about 370 KB), unless PSRAM is fitted on the
Waveshare board's flash bus (chip select GPIO47), in which case the heap
moves there (8 MB). The built-in class library (~850 KB) runs directly from
flash.

The PicoCalc mainboard's own 8 MB PSRAM is on ordinary GPIO pins, so it can't
hold the heap. Programs use it through `picocalc.PSRAM` instead: copy data in
and out by byte address, at about 3 MB/s writing and 2 MB/s reading.

```java
import picocalc.PSRAM;

int[] row = new int[320];
PSRAM.write(0, row);          // store at byte address 0
PSRAM.read(0, row);           // and read it back
PSRAM.writeInt(1000, 42);     // single values: readInt/writeInt, readByte/writeByte
PSRAM.size();                 // 8388608, or 0 if no PSRAM was found
```

`read`/`write` take `byte[]`, `short[]` and `int[]` (stored as little-endian
bytes), with optional offset and length in elements. `fill(addr, len, value)`
clears a range. The example `/java/psram/PsramTest.java` checks the chip.

If keys get dropped or garbled, raise `KBD_READ_DELAY_US` in
`src/platform/pico/keyboard.c` (the reference driver uses 16000).

## Building

```bash
# host VM for testing on Linux (the "SD card" is a directory)
make                      # -> build/pjvm, build/picocalc-rt.jar
./build/pjvm --sd build/sdcard -cp /java/tests Torture
./build/pjvm --sd build/sdcard --ide   # the IDE in a terminal (53x26)
./build/jc tests/jc/basic               # the compiler alone

# firmware
mkdir -p build-pico && cd build-pico
cmake .. -DPICO_SDK_PATH=~/pico-sdk && make -j
cd .. && ./tools/build_sdcard.sh   # -> build/sdcard (uf2 + examples)
```

Requires a JDK (javac), Python 3, `arm-none-eabi-gcc` and Pico SDK 2.x.

## Layout

```
src/vm/            the JVM: class loader, interpreter, GC, threads, natives
src/platform/      platform API; host/ (Linux) and pico/ (PicoCalc drivers)
src/launcher/      class-file helpers for the launcher
src/jc/            the Java compiler used by the IDE (host build: build/jc DIR)
src/ide/           the editor
runtime/src/       the Java class library (compiled into the firmware)
examples/          sample programs;  tests/java: VM test suite; tests/jc: compiler tests
third_party/fatfs  ChaN FatFs R0.15a (BSD-1-clause)
boards/            Pico SDK board file for the Waveshare RP2350B-Plus-W
```

Fonts are Terminus (SIL OFL 1.1).
