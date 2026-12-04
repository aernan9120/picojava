package java.util;

public abstract class TimerTask implements Runnable {
    Timer timer;
    long nextTime, period;
    boolean fixedRate;
    protected TimerTask() {}
    public abstract void run();
    public boolean cancel() {
        if (timer == null) return false;
        timer.remove(this);
        timer = null;
        return true;
    }
    public long scheduledExecutionTime() { return nextTime; }
}
