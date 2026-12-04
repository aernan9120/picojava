package java.io;

import picocalc.internal.NativeIO;

public class RandomAccessFile implements DataOutput, DataInput, Closeable {
    private final int handle;
    private boolean closed;
    private final DataInputStream din;
    private final DataOutputStream dout;

    public RandomAccessFile(String name, String mode) throws FileNotFoundException { this(new File(name), mode); }
    public RandomAccessFile(File file, String mode) throws FileNotFoundException {
        boolean rw = mode.contains("w");
        handle = NativeIO.open(file.getAbsolutePath(), rw ? (NativeIO.READ | NativeIO.WRITE | NativeIO.CREATE) : NativeIO.READ);
        if (handle < 0) throw new FileNotFoundException(file.getPath());
        din = new DataInputStream(new InputStream() {
            public int read() throws IOException { return RandomAccessFile.this.read(); }
            public int read(byte[] b, int off, int len) throws IOException { return RandomAccessFile.this.read(b, off, len); }
        });
        dout = new DataOutputStream(new OutputStream() {
            public void write(int b) throws IOException { RandomAccessFile.this.write(b); }
            public void write(byte[] b, int off, int len) throws IOException { RandomAccessFile.this.write(b, off, len); }
        });
    }
    public int read() throws IOException {
        byte[] b = new byte[1];
        return read(b, 0, 1) <= 0 ? -1 : b[0] & 0xff;
    }
    public int read(byte[] b, int off, int len) throws IOException { return NativeIO.read(handle, b, off, len); }
    public int read(byte[] b) throws IOException { return read(b, 0, b.length); }
    public void readFully(byte[] b) throws IOException { din.readFully(b); }
    public void readFully(byte[] b, int off, int len) throws IOException { din.readFully(b, off, len); }
    public int skipBytes(int n) throws IOException {
        long pos = getFilePointer(), len = length();
        long np = Math.min(len, pos + n);
        seek(np);
        return (int) (np - pos);
    }
    public void write(int b) throws IOException { write(new byte[] {(byte) b}, 0, 1); }
    public void write(byte[] b) throws IOException { write(b, 0, b.length); }
    public void write(byte[] b, int off, int len) throws IOException { NativeIO.write(handle, b, off, len); }
    public long getFilePointer() throws IOException { return NativeIO.tell(handle); }
    public void seek(long pos) throws IOException { NativeIO.seek(handle, pos); }
    public long length() throws IOException { return NativeIO.size(handle); }
    public void setLength(long newLength) throws IOException { throw new IOException("setLength not supported"); }
    public void close() throws IOException {
        if (closed) return;
        closed = true;
        NativeIO.close(handle);
    }
    public boolean readBoolean() throws IOException { return din.readBoolean(); }
    public byte readByte() throws IOException { return din.readByte(); }
    public int readUnsignedByte() throws IOException { return din.readUnsignedByte(); }
    public short readShort() throws IOException { return din.readShort(); }
    public int readUnsignedShort() throws IOException { return din.readUnsignedShort(); }
    public char readChar() throws IOException { return din.readChar(); }
    public int readInt() throws IOException { return din.readInt(); }
    public long readLong() throws IOException { return din.readLong(); }
    public float readFloat() throws IOException { return din.readFloat(); }
    public double readDouble() throws IOException { return din.readDouble(); }
    @Deprecated
    public String readLine() throws IOException { return din.readLine(); }
    public String readUTF() throws IOException { return din.readUTF(); }
    public void writeBoolean(boolean v) throws IOException { dout.writeBoolean(v); }
    public void writeByte(int v) throws IOException { dout.writeByte(v); }
    public void writeShort(int v) throws IOException { dout.writeShort(v); }
    public void writeChar(int v) throws IOException { dout.writeChar(v); }
    public void writeInt(int v) throws IOException { dout.writeInt(v); }
    public void writeLong(long v) throws IOException { dout.writeLong(v); }
    public void writeFloat(float v) throws IOException { dout.writeFloat(v); }
    public void writeDouble(double v) throws IOException { dout.writeDouble(v); }
    public void writeBytes(String s) throws IOException { dout.writeBytes(s); }
    public void writeChars(String s) throws IOException { dout.writeChars(s); }
    public void writeUTF(String str) throws IOException { dout.writeUTF(str); }
}
