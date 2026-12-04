package java.util;

import java.util.function.Consumer;

public interface Spliterator<T> {
    int ORDERED = 0x10, DISTINCT = 0x1, SORTED = 0x4, SIZED = 0x40, NONNULL = 0x100, IMMUTABLE = 0x400,
        CONCURRENT = 0x1000, SUBSIZED = 0x4000;
    boolean tryAdvance(Consumer<? super T> action);
    default void forEachRemaining(Consumer<? super T> action) { while (tryAdvance(action)) {} }
    default Spliterator<T> trySplit() { return null; }
    default long estimateSize() { return Long.MAX_VALUE; }
    default int characteristics() { return ORDERED; }
}
