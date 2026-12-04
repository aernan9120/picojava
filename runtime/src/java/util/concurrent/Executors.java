package java.util.concurrent;

import java.util.*;

public class Executors {
    private Executors() {}
    public static ExecutorService newFixedThreadPool(int nThreads) { return new Pool(nThreads); }
    public static ExecutorService newSingleThreadExecutor() { return new Pool(1); }
    public static ExecutorService newCachedThreadPool() { return new Pool(4); }
    public static ExecutorService newWorkStealingPool() { return new Pool(2); }
    public static ExecutorService newVirtualThreadPerTaskExecutor() { return new Pool(4); }
    public static ScheduledExecutorService newScheduledThreadPool(int n) { return new ScheduledPool(); }
    public static ScheduledExecutorService newSingleThreadScheduledExecutor() { return new ScheduledPool(); }
    public static <T> Callable<T> callable(Runnable task, T result) { return () -> { task.run(); return result; }; }

    static class Pool implements ExecutorService {
        private final LinkedList<Runnable> queue = new LinkedList<>();
        private final List<Thread> workers = new ArrayList<>();
        private boolean shutdown;
        private int active;

        Pool(int n) {
            for (int i = 0; i < n; i++) {
                Thread t = new Thread(this::work, "pool-worker-" + i);
                t.setDaemon(true);
                workers.add(t);
                t.start();
            }
        }
        private void work() {
            for (;;) {
                Runnable r;
                synchronized (this) {
                    while (queue.isEmpty() && !shutdown) {
                        try { wait(); } catch (InterruptedException e) { return; }
                    }
                    if (queue.isEmpty()) { notifyAll(); return; }
                    r = queue.removeFirst();
                    active++;
                }
                try { r.run(); } catch (Throwable t) { t.printStackTrace(); }
                synchronized (this) { active--; notifyAll(); }
            }
        }
        public synchronized void execute(Runnable command) {
            if (shutdown) throw new RejectedExecutionException();
            queue.add(command);
            notifyAll();
        }
        public synchronized void shutdown() { shutdown = true; notifyAll(); }
        public synchronized List<Runnable> shutdownNow() {
            shutdown = true;
            List<Runnable> l = new ArrayList<>(queue);
            queue.clear();
            notifyAll();
            return l;
        }
        public synchronized boolean isShutdown() { return shutdown; }
        public synchronized boolean isTerminated() { return shutdown && queue.isEmpty() && active == 0; }
        public synchronized boolean awaitTermination(long timeout, TimeUnit unit) throws InterruptedException {
            long end = System.currentTimeMillis() + unit.toMillis(timeout);
            while (!isTerminated()) {
                long d = end - System.currentTimeMillis();
                if (d <= 0) return false;
                wait(Math.min(d, 1000));
            }
            return true;
        }
        public <T> Future<T> submit(Callable<T> task) { FutureTask<T> f = new FutureTask<>(task); execute(f); return f; }
        public <T> Future<T> submit(Runnable task, T result) { FutureTask<T> f = new FutureTask<>(task, result); execute(f); return f; }
        public Future<?> submit(Runnable task) { return submit(task, null); }
        public <T> List<Future<T>> invokeAll(Collection<? extends Callable<T>> tasks) throws InterruptedException {
            List<Future<T>> l = new ArrayList<>();
            for (Callable<T> c : tasks) l.add(submit(c));
            for (Future<T> f : l) {
                try { f.get(); } catch (ExecutionException e) {}
            }
            return l;
        }
    }

    static class ScheduledPool extends Pool implements ScheduledExecutorService {
        private final Timer timer = new Timer(true);
        ScheduledPool() { super(1); }
        public ScheduledFuture<?> schedule(Runnable command, long delay, TimeUnit unit) {
            SF f = new SF(Executors.callable(command, null));
            timer.schedule(new TimerTask() { public void run() { execute(f); } }, unit.toMillis(delay));
            return f;
        }
        public <V> ScheduledFuture<V> schedule(Callable<V> callable, long delay, TimeUnit unit) {
            SF<V> f = new SF<>(callable);
            timer.schedule(new TimerTask() { public void run() { execute(f); } }, unit.toMillis(delay));
            return f;
        }
        public ScheduledFuture<?> scheduleAtFixedRate(Runnable command, long initialDelay, long period, TimeUnit unit) {
            TimerTask tt = new TimerTask() { public void run() { execute(command); } };
            timer.scheduleAtFixedRate(tt, unit.toMillis(initialDelay), unit.toMillis(period));
            return new SF<Object>(() -> null) { public boolean cancel(boolean b) { tt.cancel(); return super.cancel(b); } };
        }
        public ScheduledFuture<?> scheduleWithFixedDelay(Runnable command, long initialDelay, long delay, TimeUnit unit) {
            return scheduleAtFixedRate(command, initialDelay, delay, unit);
        }
        public synchronized void shutdown() { timer.cancel(); super.shutdown(); }
        static class SF<V> extends FutureTask<V> implements ScheduledFuture<V> {
            SF(Callable<V> c) { super(c); }
            public long getDelay(TimeUnit unit) { return 0; }
            public int compareTo(Delayed o) { return 0; }
        }
    }
}
