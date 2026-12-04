package java.util.concurrent;

public class Semaphore {
    private int permits;
    public Semaphore(int permits) { this.permits = permits; }
    public Semaphore(int permits, boolean fair) { this.permits = permits; }
    public synchronized void acquire() throws InterruptedException { acquire(1); }
    public synchronized void acquire(int n) throws InterruptedException {
        while (permits < n) wait();
        permits -= n;
    }
    public synchronized boolean tryAcquire() { if (permits <= 0) return false; permits--; return true; }
    public synchronized boolean tryAcquire(long timeout, TimeUnit unit) throws InterruptedException {
        long end = System.currentTimeMillis() + unit.toMillis(timeout);
        while (permits <= 0) {
            long d = end - System.currentTimeMillis();
            if (d <= 0) return false;
            wait(d);
        }
        permits--;
        return true;
    }
    public synchronized void release() { permits++; notifyAll(); }
    public synchronized void release(int n) { permits += n; notifyAll(); }
    public synchronized int availablePermits() { return permits; }
}
