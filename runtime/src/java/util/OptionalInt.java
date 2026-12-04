package java.util;

import java.util.function.*;

public final class OptionalInt {
    private static final OptionalInt EMPTY = new OptionalInt(false, 0);
    private final boolean isPresent;
    private final int value;
    private OptionalInt(boolean p, int value) { this.isPresent = p; this.value = value; }
    public static OptionalInt empty() { return EMPTY; }
    public static OptionalInt of(int value) { return new OptionalInt(true, value); }
    public int getAsInt() { if (!isPresent) throw new NoSuchElementException("No value present"); return value; }
    public boolean isPresent() { return isPresent; }
    public boolean isEmpty() { return !isPresent; }
    public void ifPresent(IntConsumer action) { if (isPresent) action.accept(value); }
    public int orElse(int other) { return isPresent ? value : other; }
    public int orElseGet(IntSupplier supplier) { return isPresent ? value : supplier.getAsInt(); }
    public int orElseThrow() { return getAsInt(); }
    public <X extends Throwable> int orElseThrow(Supplier<? extends X> s) throws X { if (isPresent) return value; throw s.get(); }
    public boolean equals(Object obj) { return obj instanceof OptionalInt && ((OptionalInt) obj).isPresent == isPresent && ((OptionalInt) obj).value == value; }
    public int hashCode() { return isPresent ? value : 0; }
    public String toString() { return isPresent ? "OptionalInt[" + value + "]" : "OptionalInt.empty"; }
}
