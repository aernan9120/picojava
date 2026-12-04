#!/usr/bin/env python3
"""Generate boilerplate runtime classes (exceptions, functional interfaces).

Usage: gen_runtime_boilerplate.py OUTDIR
"""
import os
import sys

# (fully qualified name, superclass, extra body)
EXCEPTIONS = [
    ("java.lang.Exception", "Throwable", True),
    ("java.lang.RuntimeException", "Exception", True),
    ("java.lang.Error", "Throwable", True),
    ("java.lang.ArithmeticException", "RuntimeException", False),
    ("java.lang.ArrayStoreException", "RuntimeException", False),
    ("java.lang.ClassCastException", "RuntimeException", False),
    ("java.lang.CloneNotSupportedException", "Exception", False),
    ("java.lang.IllegalArgumentException", "RuntimeException", True),
    ("java.lang.IllegalMonitorStateException", "RuntimeException", False),
    ("java.lang.IllegalStateException", "RuntimeException", True),
    ("java.lang.IllegalThreadStateException", "IllegalArgumentException", False),
    ("java.lang.IndexOutOfBoundsException", "RuntimeException", False),
    ("java.lang.InterruptedException", "Exception", False),
    ("java.lang.NegativeArraySizeException", "RuntimeException", False),
    ("java.lang.NullPointerException", "RuntimeException", False),
    ("java.lang.SecurityException", "RuntimeException", True),
    ("java.lang.UnsupportedOperationException", "RuntimeException", True),
    ("java.lang.ReflectiveOperationException", "Exception", True),
    ("java.lang.ClassNotFoundException", "ReflectiveOperationException", True),
    ("java.lang.IllegalAccessException", "ReflectiveOperationException", False),
    ("java.lang.InstantiationException", "ReflectiveOperationException", False),
    ("java.lang.NoSuchFieldException", "ReflectiveOperationException", False),
    ("java.lang.NoSuchMethodException", "ReflectiveOperationException", False),
    ("java.lang.IllegalCallerException", "RuntimeException", True),
    ("java.lang.LinkageError", "Error", True),
    ("java.lang.NoClassDefFoundError", "LinkageError", False),
    ("java.lang.ClassFormatError", "LinkageError", False),
    ("java.lang.UnsupportedClassVersionError", "ClassFormatError", False),
    ("java.lang.VerifyError", "LinkageError", False),
    ("java.lang.ClassCircularityError", "LinkageError", False),
    ("java.lang.UnsatisfiedLinkError", "LinkageError", False),
    ("java.lang.BootstrapMethodError", "LinkageError", True),
    ("java.lang.IncompatibleClassChangeError", "LinkageError", False),
    ("java.lang.AbstractMethodError", "IncompatibleClassChangeError", False),
    ("java.lang.NoSuchFieldError", "IncompatibleClassChangeError", False),
    ("java.lang.NoSuchMethodError", "IncompatibleClassChangeError", False),
    ("java.lang.IllegalAccessError", "IncompatibleClassChangeError", False),
    ("java.lang.InstantiationError", "IncompatibleClassChangeError", False),
    ("java.lang.VirtualMachineError", "Error", True),
    ("java.lang.OutOfMemoryError", "VirtualMachineError", False),
    ("java.lang.StackOverflowError", "VirtualMachineError", False),
    ("java.lang.InternalError", "VirtualMachineError", True),
    ("java.lang.UnknownError", "VirtualMachineError", False),
    ("java.io.IOException", "Exception", True),
    ("java.io.FileNotFoundException", "IOException", False),
    ("java.io.EOFException", "IOException", False),
    ("java.io.UnsupportedEncodingException", "IOException", False),
    ("java.io.InterruptedIOException", "IOException", False),
    ("java.io.CharConversionException", "IOException", False),
    ("java.io.ObjectStreamException", "IOException", False),
    ("java.io.NotSerializableException", "ObjectStreamException", False),
    ("java.io.SyncFailedException", "IOException", False),
    ("java.util.NoSuchElementException", "RuntimeException", True),
    ("java.util.ConcurrentModificationException", "RuntimeException", True),
    ("java.util.EmptyStackException", "RuntimeException", False),
    ("java.util.InputMismatchException", "NoSuchElementException", False),
    ("java.util.MissingResourceException", "RuntimeException", False),
    ("java.util.IllegalFormatException", "IllegalArgumentException", False),
    ("java.util.UnknownFormatConversionException", "IllegalFormatException", False),
    ("java.util.MissingFormatArgumentException", "IllegalFormatException", False),
    ("java.util.IllegalFormatConversionException", "IllegalFormatException", False),
    ("java.util.concurrent.ExecutionException", "Exception", True),
    ("java.util.concurrent.TimeoutException", "Exception", False),
    ("java.util.concurrent.CancellationException", "IllegalStateException", False),
    ("java.util.concurrent.RejectedExecutionException", "RuntimeException", True),
    ("java.util.concurrent.BrokenBarrierException", "Exception", False),
    ("java.util.regex.PatternSyntaxException", "IllegalArgumentException", False),
    ("java.lang.TypeNotPresentException", "RuntimeException", True),
    ("java.lang.EnumConstantNotPresentException", "RuntimeException", False),
    ("java.lang.ArrayIndexOutOfBoundsException", "IndexOutOfBoundsException", False),
    ("java.lang.StringIndexOutOfBoundsException", "IndexOutOfBoundsException", False),
]

EXTRA = {
    "java.lang.NumberFormatException": """package java.lang;

public class NumberFormatException extends IllegalArgumentException {
    public NumberFormatException() { super(); }
    public NumberFormatException(String s) { super(s); }
    static NumberFormatException forInputString(String s, int radix) {
        return new NumberFormatException("For input string: \\"" + s + "\\"" + (radix == 10 ? "" : " under radix " + radix));
    }
}
""",
    "java.lang.AssertionError": """package java.lang;

public class AssertionError extends Error {
    public AssertionError() {}
    public AssertionError(Object detailMessage) {
        super(String.valueOf(detailMessage));
        if (detailMessage instanceof Throwable) initCause((Throwable) detailMessage);
    }
    public AssertionError(boolean detailMessage) { this(String.valueOf(detailMessage)); }
    public AssertionError(char detailMessage) { this(String.valueOf(detailMessage)); }
    public AssertionError(int detailMessage) { this(String.valueOf(detailMessage)); }
    public AssertionError(long detailMessage) { this(String.valueOf(detailMessage)); }
    public AssertionError(float detailMessage) { this(String.valueOf(detailMessage)); }
    public AssertionError(double detailMessage) { this(String.valueOf(detailMessage)); }
    public AssertionError(String message, Throwable cause) { super(message, cause); }
}
""",
    "java.lang.ExceptionInInitializerError": """package java.lang;

public class ExceptionInInitializerError extends LinkageError {
    public ExceptionInInitializerError() {}
    public ExceptionInInitializerError(Throwable thrown) { super(null, thrown); }
    public ExceptionInInitializerError(String s) { super(s); }
    public Throwable getException() { return getCause(); }
}
""",
    "java.io.UncheckedIOException": """package java.io;

public class UncheckedIOException extends RuntimeException {
    public UncheckedIOException(String message, IOException cause) { super(message, cause); }
    public UncheckedIOException(IOException cause) { super(cause); }
    public IOException getCause() { return (IOException) super.getCause(); }
}
""",
}

FUNCTIONAL = [
    # name, type params, method signature, extra default/static members
    ("Function", "<T, R>", "R apply(T t);", """
    default <V> Function<V, R> compose(Function<? super V, ? extends T> before) { return (V v) -> apply(before.apply(v)); }
    default <V> Function<T, V> andThen(Function<? super R, ? extends V> after) { return (T t) -> after.apply(apply(t)); }
    static <T> Function<T, T> identity() { return t -> t; }"""),
    ("BiFunction", "<T, U, R>", "R apply(T t, U u);", """
    default <V> BiFunction<T, U, V> andThen(Function<? super R, ? extends V> after) { return (T t, U u) -> after.apply(apply(t, u)); }"""),
    ("Supplier", "<T>", "T get();", ""),
    ("Consumer", "<T>", "void accept(T t);", """
    default Consumer<T> andThen(Consumer<? super T> after) { return (T t) -> { accept(t); after.accept(t); }; }"""),
    ("BiConsumer", "<T, U>", "void accept(T t, U u);", """
    default BiConsumer<T, U> andThen(BiConsumer<? super T, ? super U> after) { return (l, r) -> { accept(l, r); after.accept(l, r); }; }"""),
    ("Predicate", "<T>", "boolean test(T t);", """
    default Predicate<T> and(Predicate<? super T> other) { return (t) -> test(t) && other.test(t); }
    default Predicate<T> negate() { return (t) -> !test(t); }
    default Predicate<T> or(Predicate<? super T> other) { return (t) -> test(t) || other.test(t); }
    static <T> Predicate<T> isEqual(Object targetRef) { return (null == targetRef) ? (t -> t == null) : object -> targetRef.equals(object); }
    @SuppressWarnings("unchecked")
    static <T> Predicate<T> not(Predicate<? super T> target) { return (Predicate<T>) target.negate(); }"""),
    ("BiPredicate", "<T, U>", "boolean test(T t, U u);", """
    default BiPredicate<T, U> and(BiPredicate<? super T, ? super U> other) { return (T t, U u) -> test(t, u) && other.test(t, u); }
    default BiPredicate<T, U> negate() { return (T t, U u) -> !test(t, u); }
    default BiPredicate<T, U> or(BiPredicate<? super T, ? super U> other) { return (T t, U u) -> test(t, u) || other.test(t, u); }"""),
    ("UnaryOperator", "<T> extends Function<T, T>", None, """
    static <T> UnaryOperator<T> identity() { return t -> t; }"""),
    ("BinaryOperator", "<T> extends BiFunction<T, T, T>", None, """
    static <T> BinaryOperator<T> minBy(java.util.Comparator<? super T> comparator) { return (a, b) -> comparator.compare(a, b) <= 0 ? a : b; }
    static <T> BinaryOperator<T> maxBy(java.util.Comparator<? super T> comparator) { return (a, b) -> comparator.compare(a, b) >= 0 ? a : b; }"""),
    ("IntFunction", "<R>", "R apply(int value);", ""),
    ("LongFunction", "<R>", "R apply(long value);", ""),
    ("DoubleFunction", "<R>", "R apply(double value);", ""),
    ("IntPredicate", "", "boolean test(int value);", """
    default IntPredicate and(IntPredicate other) { return (value) -> test(value) && other.test(value); }
    default IntPredicate negate() { return (value) -> !test(value); }
    default IntPredicate or(IntPredicate other) { return (value) -> test(value) || other.test(value); }"""),
    ("LongPredicate", "", "boolean test(long value);", ""),
    ("DoublePredicate", "", "boolean test(double value);", ""),
    ("IntUnaryOperator", "", "int applyAsInt(int operand);", """
    default IntUnaryOperator andThen(IntUnaryOperator after) { return (int t) -> after.applyAsInt(applyAsInt(t)); }
    static IntUnaryOperator identity() { return t -> t; }"""),
    ("LongUnaryOperator", "", "long applyAsLong(long operand);", ""),
    ("DoubleUnaryOperator", "", "double applyAsDouble(double operand);", """
    static DoubleUnaryOperator identity() { return t -> t; }"""),
    ("IntBinaryOperator", "", "int applyAsInt(int left, int right);", ""),
    ("LongBinaryOperator", "", "long applyAsLong(long left, long right);", ""),
    ("DoubleBinaryOperator", "", "double applyAsDouble(double left, double right);", ""),
    ("ToIntFunction", "<T>", "int applyAsInt(T value);", ""),
    ("ToLongFunction", "<T>", "long applyAsLong(T value);", ""),
    ("ToDoubleFunction", "<T>", "double applyAsDouble(T value);", ""),
    ("ToIntBiFunction", "<T, U>", "int applyAsInt(T t, U u);", ""),
    ("ToLongBiFunction", "<T, U>", "long applyAsLong(T t, U u);", ""),
    ("ToDoubleBiFunction", "<T, U>", "double applyAsDouble(T t, U u);", ""),
    ("IntToLongFunction", "", "long applyAsLong(int value);", ""),
    ("IntToDoubleFunction", "", "double applyAsDouble(int value);", ""),
    ("LongToIntFunction", "", "int applyAsInt(long value);", ""),
    ("LongToDoubleFunction", "", "double applyAsDouble(long value);", ""),
    ("DoubleToIntFunction", "", "int applyAsInt(double value);", ""),
    ("DoubleToLongFunction", "", "long applyAsLong(double value);", ""),
    ("IntConsumer", "", "void accept(int value);", """
    default IntConsumer andThen(IntConsumer after) { return (int t) -> { accept(t); after.accept(t); }; }"""),
    ("LongConsumer", "", "void accept(long value);", ""),
    ("DoubleConsumer", "", "void accept(double value);", ""),
    ("ObjIntConsumer", "<T>", "void accept(T t, int value);", ""),
    ("ObjLongConsumer", "<T>", "void accept(T t, long value);", ""),
    ("ObjDoubleConsumer", "<T>", "void accept(T t, double value);", ""),
    ("IntSupplier", "", "int getAsInt();", ""),
    ("LongSupplier", "", "long getAsLong();", ""),
    ("DoubleSupplier", "", "double getAsDouble();", ""),
    ("BooleanSupplier", "", "boolean getAsBoolean();", ""),
]


def write(outdir, fqcn, text):
    path = os.path.join(outdir, fqcn.replace(".", "/") + ".java")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


def main():
    outdir = sys.argv[1]
    n = 0
    for fqcn, sup, cause_ctors in EXCEPTIONS:
        pkg, name = fqcn.rsplit(".", 1)
        body = [f"package {pkg};", "", f"public class {name} extends {sup} {{",
                f"    public {name}() {{ super(); }}",
                f"    public {name}(String message) {{ super(message); }}"]
        if cause_ctors:
            body.append(f"    public {name}(String message, Throwable cause) {{ super(message, cause); }}")
            body.append(f"    public {name}(Throwable cause) {{ super(cause); }}")
        if name == "ArrayIndexOutOfBoundsException" or name == "StringIndexOutOfBoundsException":
            body.append(f"    public {name}(int index) {{ super(\"Index out of range: \" + index); }}")
        if name == "IndexOutOfBoundsException":
            body.append(f"    public {name}(int index) {{ super(\"Index out of range: \" + index); }}")
            body.append(f"    public {name}(long index) {{ super(\"Index out of range: \" + index); }}")
        if name == "ClassNotFoundException":
            body.append("    public Throwable getException() { return getCause(); }")
        body.append("}")
        write(outdir, fqcn, "\n".join(body) + "\n")
        n += 1
    for fqcn, text in EXTRA.items():
        write(outdir, fqcn, text)
        n += 1
    for name, tparams, method, extra in FUNCTIONAL:
        lines = ["package java.util.function;", "", "@FunctionalInterface",
                 f"public interface {name}{tparams} {{"]
        if method:
            lines.append(f"    {method}")
        if extra:
            lines.append(extra.strip("\n"))
        lines.append("}")
        write(outdir, "java.util.function." + name, "\n".join(lines) + "\n")
        n += 1
    print(f"generated {n} boilerplate classes")


if __name__ == "__main__":
    main()
