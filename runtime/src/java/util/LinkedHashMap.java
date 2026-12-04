package java.util;

public class LinkedHashMap<K, V> extends HashMap<K, V> implements Map<K, V> {
    final boolean accessOrder;

    public LinkedHashMap(int initialCapacity, float loadFactor) { super(initialCapacity, loadFactor); accessOrder = false; }
    public LinkedHashMap(int initialCapacity) { super(initialCapacity); accessOrder = false; }
    public LinkedHashMap() { super(); accessOrder = false; }
    public LinkedHashMap(Map<? extends K, ? extends V> m) { super(); accessOrder = false; putAll(m); }
    public LinkedHashMap(int initialCapacity, float loadFactor, boolean accessOrder) {
        super(initialCapacity, loadFactor);
        this.accessOrder = accessOrder;
    }
    void afterNodeAccess(Node<K, V> e) {
        if (accessOrder) {
            moveToEnd(e);
            modCount++;
        }
    }
    void afterNodeInsertion() {
        Node<K, V> first = head;
        if (first != null && removeEldestEntry(first)) removeNode(first.key);
    }
    protected boolean removeEldestEntry(Map.Entry<K, V> eldest) { return false; }
    public Map.Entry<K, V> firstEntry() { return head; }
    public Map.Entry<K, V> lastEntry() { return tail; }
}
