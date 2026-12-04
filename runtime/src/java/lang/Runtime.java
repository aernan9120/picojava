package java.lang;

public class Runtime {
    private static final Runtime currentRuntime = new Runtime();
    private Runtime() {}
    public static Runtime getRuntime() { return currentRuntime; }
    public void exit(int status) { System.exit(status); }
    public void halt(int status) { System.exit(status); }
    public native int availableProcessors();
    public native long freeMemory();
    public native long totalMemory();
    public native long maxMemory();
    public native void gc();
    public void addShutdownHook(Thread hook) {}
    public boolean removeShutdownHook(Thread hook) { return false; }
    public void runFinalization() {}
}
