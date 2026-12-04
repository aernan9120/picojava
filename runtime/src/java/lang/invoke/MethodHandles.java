package java.lang.invoke;

/* Stubs so javac can compile lambdas against this runtime; the VM links
 * invokedynamic call sites natively and never calls these. */
public class MethodHandles {
    private MethodHandles() {}
    public static Lookup lookup() { return new Lookup(); }
    public static final class Lookup {
        Lookup() {}
    }
}
