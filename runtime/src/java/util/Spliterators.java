package java.util;

import java.util.function.Consumer;

public final class Spliterators {
    private Spliterators() {}
    public static <T> Spliterator<T> spliteratorUnknownSize(Iterator<? extends T> it, int characteristics) {
        return new Spliterator<T>() {
            public boolean tryAdvance(Consumer<? super T> action) {
                if (!it.hasNext()) return false;
                action.accept(it.next());
                return true;
            }
        };
    }
    public static <T> Iterator<T> iterator(Spliterator<? extends T> sp) {
        List<T> l = new ArrayList<>();
        sp.forEachRemaining(l::add);
        return l.iterator();
    }
}
