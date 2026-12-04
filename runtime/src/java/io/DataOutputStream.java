package java.io;

public class DataOutputStream extends FilterOutputStream implements DataOutput {
    protected int written;
    public DataOutputStream(OutputStream out) { super(out); }
    private void incCount(int value) { written += value; if (written < 0) written = Integer.MAX_VALUE; }
    public synchronized void write(int b) throws IOException { out.write(b); incCount(1); }
    public synchronized void write(byte[] b, int off, int len) throws IOException { out.write(b, off, len); incCount(len); }
    public void flush() throws IOException { out.flush(); }
    public final void writeBoolean(boolean v) throws IOException { write(v ? 1 : 0); }
    public final void writeByte(int v) throws IOException { write(v); }
    public final void writeShort(int v) throws IOException { write(new byte[] {(byte) (v >>> 8), (byte) v}, 0, 2); }
    public final void writeChar(int v) throws IOException { writeShort(v); }
    public final void writeInt(int v) throws IOException {
        write(new byte[] {(byte) (v >>> 24), (byte) (v >>> 16), (byte) (v >>> 8), (byte) v}, 0, 4);
    }
    public final void writeLong(long v) throws IOException {
        writeInt((int) (v >>> 32));
        writeInt((int) v);
    }
    public final void writeFloat(float v) throws IOException { writeInt(Float.floatToIntBits(v)); }
    public final void writeDouble(double v) throws IOException { writeLong(Double.doubleToLongBits(v)); }
    public final void writeBytes(String s) throws IOException {
        int len = s.length();
        for (int i = 0; i < len; i++) write((byte) s.charAt(i));
    }
    public final void writeChars(String s) throws IOException {
        int len = s.length();
        for (int i = 0; i < len; i++) writeChar(s.charAt(i));
    }
    public final void writeUTF(String str) throws IOException {
        ByteArrayOutputStream bo = new ByteArrayOutputStream();
        for (int i = 0; i < str.length(); i++) {
            char c = str.charAt(i);
            if (c >= 0x0001 && c <= 0x007F) bo.write(c);
            else if (c > 0x07FF) {
                bo.write(0xE0 | ((c >> 12) & 0x0F));
                bo.write(0x80 | ((c >> 6) & 0x3F));
                bo.write(0x80 | (c & 0x3F));
            } else {
                bo.write(0xC0 | ((c >> 6) & 0x1F));
                bo.write(0x80 | (c & 0x3F));
            }
        }
        if (bo.size() > 65535) throw new UTFDataFormatException("encoded string too long");
        writeShort(bo.size());
        write(bo.toByteArray(), 0, bo.size());
    }
    public final int size() { return written; }
}
