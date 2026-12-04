package java.lang;

import java.io.PrintStream;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.List;

public class Throwable implements java.io.Serializable {
    private String detailMessage;
    private Throwable cause;
    private boolean causeSet;
    private transient long[] backtrace;
    private StackTraceElement[] stackTrace;
    private List<Throwable> suppressed;
    private boolean writableStackTrace = true;

    public Throwable() { fillInStackTrace(); }
    public Throwable(String message) { fillInStackTrace(); detailMessage = message; }
    public Throwable(String message, Throwable cause) {
        fillInStackTrace();
        detailMessage = message;
        this.cause = cause;
        causeSet = true;
    }
    public Throwable(Throwable cause) {
        fillInStackTrace();
        detailMessage = cause == null ? null : cause.toString();
        this.cause = cause;
        causeSet = true;
    }
    protected Throwable(String message, Throwable cause, boolean enableSuppression, boolean writableStackTrace) {
        this.writableStackTrace = writableStackTrace;
        if (writableStackTrace) fillInStackTrace();
        detailMessage = message;
        this.cause = cause;
        causeSet = true;
    }

    public String getMessage() { return detailMessage; }
    public String getLocalizedMessage() { return getMessage(); }
    public synchronized Throwable getCause() { return cause; }
    public synchronized Throwable initCause(Throwable cause) {
        if (causeSet) throw new IllegalStateException("Can't overwrite cause", this);
        if (cause == this) throw new IllegalArgumentException("Self-causation not permitted", this);
        this.cause = cause;
        causeSet = true;
        return this;
    }
    public String toString() {
        String s = getClass().getName();
        String message = getLocalizedMessage();
        return (message != null) ? (s + ": " + message) : s;
    }

    public synchronized Throwable fillInStackTrace() {
        if (writableStackTrace) {
            fillInStackTrace0();
            stackTrace = null;
        }
        return this;
    }
    private native void fillInStackTrace0();
    private native int getStackTraceDepth();
    private native StackTraceElement getStackTraceElement(int index);

    public StackTraceElement[] getStackTrace() { return getOurStackTrace().clone(); }
    private synchronized StackTraceElement[] getOurStackTrace() {
        if (stackTrace == null) {
            int n = backtrace == null ? 0 : getStackTraceDepth();
            StackTraceElement[] st = new StackTraceElement[n];
            for (int i = 0; i < n; i++) st[i] = getStackTraceElement(i);
            stackTrace = st;
        }
        return stackTrace;
    }
    public void setStackTrace(StackTraceElement[] stackTrace) {
        this.stackTrace = stackTrace.clone();
    }

    public final synchronized void addSuppressed(Throwable exception) {
        if (exception == this) throw new IllegalArgumentException("Self-suppression not permitted", exception);
        if (exception == null) throw new NullPointerException("Cannot suppress a null exception.");
        if (suppressed == null) suppressed = new ArrayList<>();
        suppressed.add(exception);
    }
    public final synchronized Throwable[] getSuppressed() {
        if (suppressed == null) return new Throwable[0];
        return suppressed.toArray(new Throwable[0]);
    }

    public void printStackTrace() { printStackTrace(System.err); }

    public void printStackTrace(PrintStream s) {
        StringBuilder sb = new StringBuilder();
        buildTrace(sb, null, "", "");
        s.print(sb.toString());
        s.flush();
    }
    public void printStackTrace(PrintWriter s) {
        StringBuilder sb = new StringBuilder();
        buildTrace(sb, null, "", "");
        s.print(sb.toString());
        s.flush();
    }

    private void buildTrace(StringBuilder sb, StackTraceElement[] enclosing, String caption, String prefix) {
        StackTraceElement[] trace = getOurStackTrace();
        int m = trace.length - 1;
        int framesInCommon = 0;
        if (enclosing != null) {
            int n = enclosing.length - 1;
            while (m >= 0 && n >= 0 && trace[m].equals(enclosing[n])) { m--; n--; }
            framesInCommon = trace.length - 1 - m;
        }
        sb.append(prefix).append(caption).append(this).append('\n');
        for (int i = 0; i <= m; i++) sb.append(prefix).append("\tat ").append(trace[i]).append('\n');
        if (framesInCommon != 0) sb.append(prefix).append("\t... ").append(framesInCommon).append(" more\n");
        if (suppressed != null)
            for (Throwable se : suppressed) se.buildTrace(sb, trace, "Suppressed: ", prefix + "\t");
        Throwable c = getCause();
        if (c != null && c != this) c.buildTrace(sb, trace, "Caused by: ", prefix);
    }
}
