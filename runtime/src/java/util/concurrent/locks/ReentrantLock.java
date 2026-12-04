package java.util.concurrent.locks;

import java.util.concurrent.TimeUnit;

public class ReentrantLock implements Lock, java.io.Serializable {
    private Thread owner;
    private int holds;
    public ReentrantLock() {}
    public ReentrantLock(boolean fair) {}
    public synchronized void lock() {
        Thread me = Thread.currentThread();
        while (owner != null && owner != me) {
            try { wait(); } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
        }
        owner = me;
        holds++;
    }
    public synchronized void lockInterruptibly() throws InterruptedException {
        Thread me = Thread.currentThread();
        while (owner != null && owner != me) wait();
        owner = me;
        holds++;
    }
    public synchronized boolean tryLock() {
        Thread me = Thread.currentThread();
        if (owner != null && owner != me) return false;
        owner = me;
        holds++;
        return true;
    }
    public synchronized boolean tryLock(long time, TimeUnit unit) throws InterruptedException {
        long end = System.currentTimeMillis() + unit.toMillis(time);
        Thread me = Thread.currentThread();
        while (owner != null && owner != me) {
            long d = end - System.currentTimeMillis();
            if (d <= 0) return false;
            wait(d);
        }
        owner = me;
        holds++;
        return true;
    }
    public synchronized void unlock() {
        if (owner != Thread.currentThread()) throw new IllegalMonitorStateException();
        if (--holds == 0) {
            owner = null;
            notifyAll();
        }
    }
    public synchronized boolean isLocked() { return owner != null; }
    public synchronized boolean isHeldByCurrentThread() { return owner == Thread.currentThread(); }
    public synchronized int getHoldCount() { return owner == Thread.currentThread() ? holds : 0; }
    public Condition newCondition() {
        final ReentrantLock lock = this;
        final Object cond = new Object();
        return new Condition() {
            public void await() throws InterruptedException {
                int saved;
                synchronized (cond) {
                    synchronized (lock) {
                        saved = lock.holds;
                        lock.holds = 0;
                        lock.owner = null;
                        lock.notifyAll();
                    }
                    cond.wait();
                }
                lock.lock();
                synchronized (lock) { lock.holds = saved; }
            }
            public boolean await(long time, TimeUnit unit) throws InterruptedException {
                int saved;
                synchronized (cond) {
                    synchronized (lock) {
                        saved = lock.holds;
                        lock.holds = 0;
                        lock.owner = null;
                        lock.notifyAll();
                    }
                    cond.wait(Math.max(1, unit.toMillis(time)));
                }
                lock.lock();
                synchronized (lock) { lock.holds = saved; }
                return true;
            }
            public void signal() { synchronized (cond) { cond.notify(); } }
            public void signalAll() { synchronized (cond) { cond.notifyAll(); } }
        };
    }
}
