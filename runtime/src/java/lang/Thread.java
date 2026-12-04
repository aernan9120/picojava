package java.lang;

import java.util.HashMap;
import java.util.Map;

public class Thread implements Runnable {
    public static final int MIN_PRIORITY = 1;
    public static final int NORM_PRIORITY = 5;
    public static final int MAX_PRIORITY = 10;

    private long vmref;
    private volatile String name;
    private int priority = NORM_PRIORITY;
    private boolean daemon;
    private Runnable target;
    private boolean started;
    private volatile boolean terminated;
    private UncaughtExceptionHandler uncaughtHandler;
    private static UncaughtExceptionHandler defaultHandler;
    private static int threadNum;
    private final long tid;
    private static long nextTid = 2;
    Map<ThreadLocal<?>, Object> threadLocals;

    public enum State { NEW, RUNNABLE, BLOCKED, WAITING, TIMED_WAITING, TERMINATED }

    @FunctionalInterface
    public interface UncaughtExceptionHandler {
        void uncaughtException(Thread t, Throwable e);
    }

    public Thread() { this((Runnable) null, (String) null); }
    public Thread(Runnable target) { this(target, null); }
    public Thread(String name) { this((Runnable) null, name); }
    public Thread(Runnable target, String name) {
        this.target = target;
        synchronized (Thread.class) {
            this.name = name != null ? name : "Thread-" + threadNum++;
            this.tid = nextTid++;
        }
        Thread parent = currentThread();
        if (parent != null) {
            this.daemon = parent.daemon;
            this.priority = parent.priority;
        }
    }
    public Thread(ThreadGroup group, Runnable target) { this(target, null); }
    public Thread(ThreadGroup group, Runnable target, String name) { this(target, name); }
    public Thread(ThreadGroup group, Runnable target, String name, long stackSize) { this(target, name); }
    public Thread(ThreadGroup group, String name) { this((Runnable) null, name); }

    public static native Thread currentThread();
    private native void start0();
    private static native void sleep0(long millis) throws InterruptedException;
    private static native void yield0();
    private native void interrupt0();
    private native boolean isInterrupted0(boolean clear);
    private native void setDaemon0(boolean on);
    public static native boolean holdsLock(Object obj);

    public synchronized void start() {
        if (started) throw new IllegalThreadStateException();
        started = true;
        start0();
    }
    public void run() {
        if (target != null) target.run();
    }
    private void run0() {
        try {
            run();
        } catch (Throwable e) {
            dispatchUncaughtException(e);
        } finally {
            synchronized (this) {
                terminated = true;
                notifyAll();
            }
        }
    }
    private void dispatchUncaughtException(Throwable e) {
        UncaughtExceptionHandler h = uncaughtHandler != null ? uncaughtHandler : defaultHandler;
        if (h != null) {
            h.uncaughtException(this, e);
        } else if (!(e instanceof ThreadDeath)) {
            System.err.print("Exception in thread \"" + getName() + "\" ");
            e.printStackTrace(System.err);
        }
    }

    public static void sleep(long millis) throws InterruptedException {
        if (millis < 0) throw new IllegalArgumentException("timeout value is negative");
        sleep0(millis);
    }
    public static void sleep(long millis, int nanos) throws InterruptedException {
        sleep(millis + (nanos >= 500000 ? 1 : 0));
    }
    public static void yield() { yield0(); }
    public static void onSpinWait() { yield0(); }
    public void interrupt() { interrupt0(); }
    public static boolean interrupted() { return currentThread().isInterrupted0(true); }
    public boolean isInterrupted() { return isInterrupted0(false); }
    public final boolean isAlive() { return vmref != 0 && !terminated; }
    public final synchronized void join(long millis) throws InterruptedException {
        if (millis < 0) throw new IllegalArgumentException("timeout value is negative");
        if (millis == 0) {
            while (isAlive()) wait(0);
        } else {
            long end = System.currentTimeMillis() + millis;
            while (isAlive()) {
                long d = end - System.currentTimeMillis();
                if (d <= 0) break;
                wait(d);
            }
        }
    }
    public final void join(long millis, int nanos) throws InterruptedException { join(millis); }
    public final void join() throws InterruptedException { join(0); }
    public final void setPriority(int newPriority) {
        if (newPriority > MAX_PRIORITY || newPriority < MIN_PRIORITY) throw new IllegalArgumentException();
        priority = newPriority;
    }
    public final int getPriority() { return priority; }
    public final synchronized void setName(String name) {
        if (name == null) throw new NullPointerException("name cannot be null");
        this.name = name;
    }
    public final String getName() { return name; }
    public final void setDaemon(boolean on) {
        if (isAlive()) throw new IllegalThreadStateException();
        daemon = on;
        setDaemon0(on);
    }
    public final boolean isDaemon() { return daemon; }
    public long getId() { return tid; }
    public final long threadId() { return tid; }
    public State getState() {
        if (!started && vmref == 0) return State.NEW;
        if (!isAlive()) return State.TERMINATED;
        return State.RUNNABLE;
    }
    public String toString() { return "Thread[#" + tid + "," + name + "," + priority + "]"; }
    public StackTraceElement[] getStackTrace() { return new StackTraceElement[0]; }
    public ClassLoader getContextClassLoader() { return ClassLoader.getSystemClassLoader(); }
    public void setContextClassLoader(ClassLoader cl) {}
    public ThreadGroup getThreadGroup() { return null; }
    public void setUncaughtExceptionHandler(UncaughtExceptionHandler eh) { uncaughtHandler = eh; }
    public UncaughtExceptionHandler getUncaughtExceptionHandler() { return uncaughtHandler; }
    public static void setDefaultUncaughtExceptionHandler(UncaughtExceptionHandler eh) { defaultHandler = eh; }
    public static UncaughtExceptionHandler getDefaultUncaughtExceptionHandler() { return defaultHandler; }
    public static int activeCount() { return 1; }
    public final void checkAccess() {}

    Map<ThreadLocal<?>, Object> locals() {
        if (threadLocals == null) threadLocals = new HashMap<>();
        return threadLocals;
    }
}
