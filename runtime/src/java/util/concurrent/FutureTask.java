package java.util.concurrent;

public class FutureTask<V> implements Future<V>, Runnable {
    private Callable<V> callable;
    private V result;
    private Throwable failure;
    private boolean done, cancelled;

    public FutureTask(Callable<V> callable) { this.callable = callable; }
    public FutureTask(Runnable runnable, V result) { this.callable = () -> { runnable.run(); return result; }; }
    public void run() {
        Callable<V> c;
        synchronized (this) {
            if (done) return;
            c = callable;
        }
        V r = null;
        Throwable t = null;
        try { r = c.call(); } catch (Throwable e) { t = e; }
        synchronized (this) {
            if (!done) {
                result = r;
                failure = t;
                done = true;
                notifyAll();
            }
        }
    }
    public synchronized boolean cancel(boolean mayInterruptIfRunning) {
        if (done) return false;
        cancelled = done = true;
        notifyAll();
        return true;
    }
    public synchronized boolean isCancelled() { return cancelled; }
    public synchronized boolean isDone() { return done; }
    public synchronized V get() throws InterruptedException, ExecutionException {
        while (!done) wait();
        return report();
    }
    public synchronized V get(long timeout, TimeUnit unit) throws InterruptedException, ExecutionException, TimeoutException {
        long end = System.currentTimeMillis() + unit.toMillis(timeout);
        while (!done) {
            long d = end - System.currentTimeMillis();
            if (d <= 0) throw new TimeoutException();
            wait(d);
        }
        return report();
    }
    private V report() throws ExecutionException {
        if (cancelled) throw new CancellationException();
        if (failure != null) throw new ExecutionException(failure);
        return result;
    }
}
