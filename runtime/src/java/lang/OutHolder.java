package java.lang;

final class OutHolder {
    static void setOut(java.io.PrintStream v) { System.out.redirect(v); }
    static void setErr(java.io.PrintStream v) { System.err.redirect(v); }
}
