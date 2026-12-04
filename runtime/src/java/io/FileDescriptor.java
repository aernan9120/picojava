package java.io;

public final class FileDescriptor {
    int handle = -1;
    public FileDescriptor() {}
    public boolean valid() { return handle >= 0; }
    public void sync() throws SyncFailedException {}
    public static final FileDescriptor in = new FileDescriptor();
    public static final FileDescriptor out = new FileDescriptor();
    public static final FileDescriptor err = new FileDescriptor();
}
