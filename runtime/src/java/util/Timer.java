package java.util;

public class Timer {
    private final List<TimerTask> tasks = new ArrayList<>();
    private final Thread thread;
    private boolean cancelled;

    public Timer() { this(false); }
    public Timer(boolean isDaemon) { this("Timer", isDaemon); }
    public Timer(String name) { this(name, false); }
    public Timer(String name, boolean isDaemon) {
        thread = new Thread(this::loop, name);
        thread.setDaemon(isDaemon);
        thread.start();
    }
    private void loop() {
        synchronized (this) {
            while (!cancelled) {
                long now = System.currentTimeMillis();
                TimerTask next = null;
                for (TimerTask t : tasks) if (next == null || t.nextTime < next.nextTime) next = t;
                try {
                    if (next == null) { wait(); continue; }
                    if (next.nextTime > now) { wait(next.nextTime - now); continue; }
                } catch (InterruptedException e) { return; }
                if (next.period > 0) next.nextTime = (next.fixedRate ? next.nextTime : now) + next.period;
                else tasks.remove(next);
                try { next.run(); } catch (Throwable t) { t.printStackTrace(); }
            }
        }
    }
    private synchronized void add(TimerTask task, long delay, long period, boolean fixedRate) {
        if (cancelled) throw new IllegalStateException("Timer already cancelled.");
        task.timer = this;
        task.nextTime = System.currentTimeMillis() + delay;
        task.period = period;
        task.fixedRate = fixedRate;
        tasks.add(task);
        notifyAll();
    }
    synchronized void remove(TimerTask task) { tasks.remove(task); }
    public void schedule(TimerTask task, long delay) { add(task, delay, 0, false); }
    public void schedule(TimerTask task, long delay, long period) { add(task, delay, period, false); }
    public void scheduleAtFixedRate(TimerTask task, long delay, long period) { add(task, delay, period, true); }
    public void schedule(TimerTask task, Date time) { add(task, Math.max(0, time.getTime() - System.currentTimeMillis()), 0, false); }
    public synchronized void cancel() { cancelled = true; tasks.clear(); notifyAll(); }
    public synchronized int purge() { return 0; }
}
