package java.util.concurrent.locks;

/** Simplified: both views share one reentrant lock. */
public class ReentrantReadWriteLock implements ReadWriteLock, java.io.Serializable {
    private final ReentrantLock lock = new ReentrantLock();
    public ReentrantReadWriteLock() {}
    public ReentrantReadWriteLock(boolean fair) {}
    public Lock readLock() { return lock; }
    public Lock writeLock() { return lock; }
}
