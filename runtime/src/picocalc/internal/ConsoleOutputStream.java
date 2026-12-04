package picocalc.internal;

import java.io.OutputStream;

public final class ConsoleOutputStream extends OutputStream {
    public void write(int b) { NativeIO.consoleWrite(new byte[] {(byte) b}, 0, 1); }
    public void write(byte[] b, int off, int len) { NativeIO.consoleWrite(b, off, len); }
    public void flush() { NativeIO.consoleFlush(); }
}
