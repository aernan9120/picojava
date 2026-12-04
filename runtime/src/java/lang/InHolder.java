package java.lang;

/* System.in/out/err are final fields; setIn/setOut redirect through these holders. */
final class InHolder {
    static void set(java.io.InputStream v) {
        ((picocalc.internal.ConsoleInputStream) System.in).redirect(v);
    }
}
