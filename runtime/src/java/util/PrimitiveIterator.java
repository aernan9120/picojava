package java.util;

import java.util.function.IntConsumer;

public interface PrimitiveIterator<T, T_CONS> extends Iterator<T> {
    interface OfInt extends PrimitiveIterator<Integer, IntConsumer> {
        int nextInt();
        default Integer next() { return nextInt(); }
    }
}
