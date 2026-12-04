package java.util.concurrent;

import java.util.*;

public class LinkedBlockingQueue<E> extends AbstractQueue<E> implements BlockingQueue<E> {
    private final LinkedList<E> list = new LinkedList<>();
    private final int capacity;
    public LinkedBlockingQueue() { this(Integer.MAX_VALUE); }
    public LinkedBlockingQueue(int capacity) { this.capacity = capacity; }
    public synchronized boolean offer(E e) {
        if (list.size() >= capacity) return false;
        list.add(e);
        notifyAll();
        return true;
    }
    public synchronized void put(E e) throws InterruptedException {
        while (list.size() >= capacity) wait();
        list.add(e);
        notifyAll();
    }
    public synchronized boolean offer(E e, long timeout, TimeUnit unit) throws InterruptedException {
        long end = System.currentTimeMillis() + unit.toMillis(timeout);
        while (list.size() >= capacity) {
            long d = end - System.currentTimeMillis();
            if (d <= 0) return false;
            wait(d);
        }
        list.add(e);
        notifyAll();
        return true;
    }
    public synchronized E take() throws InterruptedException {
        while (list.isEmpty()) wait();
        E e = list.removeFirst();
        notifyAll();
        return e;
    }
    public synchronized E poll(long timeout, TimeUnit unit) throws InterruptedException {
        long end = System.currentTimeMillis() + unit.toMillis(timeout);
        while (list.isEmpty()) {
            long d = end - System.currentTimeMillis();
            if (d <= 0) return null;
            wait(d);
        }
        E e = list.removeFirst();
        notifyAll();
        return e;
    }
    public synchronized E poll() {
        E e = list.pollFirst();
        if (e != null) notifyAll();
        return e;
    }
    public synchronized E peek() { return list.peekFirst(); }
    public synchronized int size() { return list.size(); }
    public synchronized Iterator<E> iterator() { return new ArrayList<>(list).iterator(); }
}
