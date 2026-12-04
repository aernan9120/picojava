package java.util;

import java.util.function.*;
import java.util.stream.Stream;

public final class Optional<T> {
    private static final Optional<?> EMPTY = new Optional<>(null);
    private final T value;
    private Optional(T value) { this.value = value; }
    @SuppressWarnings("unchecked")
    public static <T> Optional<T> empty() { return (Optional<T>) EMPTY; }
    public static <T> Optional<T> of(T value) { return new Optional<>(Objects.requireNonNull(value)); }
    public static <T> Optional<T> ofNullable(T value) { return value == null ? empty() : new Optional<>(value); }
    public T get() { if (value == null) throw new NoSuchElementException("No value present"); return value; }
    public T orElseThrow() { return get(); }
    public boolean isPresent() { return value != null; }
    public boolean isEmpty() { return value == null; }
    public void ifPresent(Consumer<? super T> action) { if (value != null) action.accept(value); }
    public void ifPresentOrElse(Consumer<? super T> action, Runnable emptyAction) { if (value != null) action.accept(value); else emptyAction.run(); }
    public Optional<T> filter(Predicate<? super T> predicate) { return (value == null || predicate.test(value)) ? this : empty(); }
    public <U> Optional<U> map(Function<? super T, ? extends U> mapper) { return value == null ? empty() : Optional.ofNullable(mapper.apply(value)); }
    @SuppressWarnings("unchecked")
    public <U> Optional<U> flatMap(Function<? super T, ? extends Optional<? extends U>> mapper) {
        return value == null ? empty() : Objects.requireNonNull((Optional<U>) mapper.apply(value));
    }
    @SuppressWarnings("unchecked")
    public Optional<T> or(Supplier<? extends Optional<? extends T>> supplier) { return value != null ? this : (Optional<T>) supplier.get(); }
    public Stream<T> stream() { return value == null ? Stream.empty() : Stream.of(value); }
    public T orElse(T other) { return value != null ? value : other; }
    public T orElseGet(Supplier<? extends T> supplier) { return value != null ? value : supplier.get(); }
    public <X extends Throwable> T orElseThrow(Supplier<? extends X> exceptionSupplier) throws X {
        if (value != null) return value;
        throw exceptionSupplier.get();
    }
    public boolean equals(Object obj) { return this == obj || (obj instanceof Optional && Objects.equals(value, ((Optional<?>) obj).value)); }
    public int hashCode() { return Objects.hashCode(value); }
    public String toString() { return value != null ? "Optional[" + value + "]" : "Optional.empty"; }
}
