#!/bin/sh
# Build the example programs into an SD-card staging folder (build/sdcard).
# Copy the *contents* of build/sdcard to the root of your PicoCalc SD card.
set -e
cd "$(dirname "$0")/.."
RT=build/picocalc-rt.jar
[ -f "$RT" ] || make build/picocalc-rt.jar
OUT=build/sdcard
rm -rf "$OUT"
mkdir -p "$OUT/java"

# programs are compiled against the PicoCalc runtime (not the desktop JDK)
JC="javac -nowarn -Xlint:-options -source 8 -target 8 -encoding UTF-8 -bootclasspath $RT"

for d in hello graphics keys files psram; do
    mkdir -p "$OUT/java/$d"
    $JC -d "$OUT/java/$d" examples/$d/*.java
    cp examples/$d/*.java "$OUT/java/$d/"     # sources: open them in the IDE
done
mkdir -p "$OUT/java/snake"
cp examples/snake/*.java "$OUT/java/snake/"

# Snake uses a record (Java 16+ syntax): compile with a modern language level.
# java.* resolves against the JDK's API signatures, picocalc.* against our runtime.
# (Only use APIs that the PicoCalc runtime implements - see README.)
TMP=build/snake_classes
rm -rf "$TMP"; mkdir -p "$TMP"
javac -nowarn --release 17 -cp "$RT" -d "$TMP" examples/snake/Snake.java
(cd "$TMP" && printf 'Main-Class: Snake\n' > manifest.txt && jar cfm ../sdcard/java/Snake.jar manifest.txt *.class)

# test suite
mkdir -p "$OUT/java/tests"
$JC -d "$OUT/java/tests" tests/java/*.java
cp tests/java/*.java "$OUT/java/tests/"
# compiler tests (sources only: build them on the device with F7/F5)
mkdir -p "$OUT/java/jctest" "$OUT/java/multi"
cp tests/jc/basic/*.java "$OUT/java/jctest/"
cp tests/jc/multi/*.java "$OUT/java/multi/"

mkdir -p "$OUT/pico2-apps"
cp build-pico/picojvm.uf2 "$OUT/pico2-apps/" 2>/dev/null || true
if [ -f build-rp2040/picojvm-rp2040.uf2 ]; then
    mkdir -p "$OUT/pico1-apps"
    cp build-rp2040/picojvm-rp2040.uf2 "$OUT/pico1-apps/"
fi
echo "SD card files in $OUT:"
find "$OUT" -type f | sort
