package java.nio;

/** Minimal placeholder (Readable requires the type). */
public abstract class CharBuffer {
    public abstract int remaining();
    public abstract CharBuffer put(char c);
}
