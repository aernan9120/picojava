package java.lang;

import java.io.*;
import java.util.Properties;
import picocalc.internal.ConsoleInputStream;
import picocalc.internal.ConsoleOutputStream;

public final class System {
    private System() {}
    public static final InputStream in;
    public static final PrintStream out;
    public static final PrintStream err;
    private static Properties props;

    static {
        in = new ConsoleInputStream();
        out = new PrintStream(new ConsoleOutputStream(), true);
        err = new PrintStream(new ConsoleOutputStream(), true);
    }

    public static void setIn(InputStream in) { setIn0(in); }
    public static void setOut(PrintStream out) { setOut0(out); }
    public static void setErr(PrintStream err) { setErr0(err); }
    private static void setIn0(InputStream v) { InHolder.set(v); }
    private static void setOut0(PrintStream v) { OutHolder.setOut(v); }
    private static void setErr0(PrintStream v) { OutHolder.setErr(v); }

    public static native void arraycopy(Object src, int srcPos, Object dest, int destPos, int length);
    public static native long currentTimeMillis();
    public static native long nanoTime();
    public static native int identityHashCode(Object x);
    private static native void exit0(int status);
    private static native String getProperty0(String key);

    public static void exit(int status) {
        out.flush();
        err.flush();
        exit0(status);
    }
    public static void gc() { Runtime.getRuntime().gc(); }
    public static void runFinalization() {}
    public static String lineSeparator() { return "\n"; }
    public static String getenv(String name) { return null; }
    public static java.util.Map<String, String> getenv() { return new java.util.HashMap<>(); }

    public static synchronized Properties getProperties() {
        if (props == null) {
            props = new Properties();
            String[] keys = {"java.version", "java.vendor", "java.vm.name", "java.vm.version", "os.name", "os.arch",
                "os.version", "file.separator", "path.separator", "line.separator", "user.dir", "user.home",
                "user.name", "java.io.tmpdir", "file.encoding", "java.specification.version", "java.class.version"};
            for (String k : keys) {
                String v = getProperty0(k);
                if (v != null) props.setProperty(k, v);
            }
        }
        return props;
    }
    public static String getProperty(String key) {
        if (key == null) throw new NullPointerException("key can't be null");
        if (props != null) return props.getProperty(key);
        return getProperty0(key);
    }
    public static String getProperty(String key, String def) {
        String v = getProperty(key);
        return v == null ? def : v;
    }
    public static String setProperty(String key, String value) {
        return (String) getProperties().setProperty(key, value);
    }
    public static String clearProperty(String key) {
        return (String) getProperties().remove(key);
    }
    public static SecurityManager getSecurityManager() { return null; }
    public static Console console() { return null; }
}
