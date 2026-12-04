package java.util.concurrent;

import java.util.*;

public class ConcurrentLinkedQueue<E> extends LinkedList<E> implements Queue<E> {
    public ConcurrentLinkedQueue() { super(); }
    public ConcurrentLinkedQueue(Collection<? extends E> c) { super(c); }
    public synchronized boolean offer(E e) { return super.offer(e); }
    public synchronized E poll() { return super.poll(); }
    public synchronized E peek() { return super.peek(); }
    public synchronized boolean add(E e) { return super.add(e); }
}
