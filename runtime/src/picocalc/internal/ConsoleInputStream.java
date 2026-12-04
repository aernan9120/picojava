package picocalc.internal;

import java.io.IOException;
import java.io.InputStream;

/** Line-buffered keyboard input with echo (System.in). */
public final class ConsoleInputStream extends InputStream {
    private InputStream redirect;
    public void redirect(InputStream in) { this.redirect = in == this ? null : in; }
    public int read() throws IOException {
        if (redirect != null) return redirect.read();
        byte[] b = new byte[1];
        int n = read(b, 0, 1);
        return n <= 0 ? -1 : b[0] & 0xff;
    }
    public int read(byte[] b, int off, int len) throws IOException {
        if (redirect != null) return redirect.read(b, off, len);
        if (len == 0) return 0;
        System.out.flush();
        return NativeIO.consoleRead(b, off, len);
    }
    public int available() throws IOException {
        if (redirect != null) return redirect.available();
        return NativeIO.consoleAvailable();
    }
}
