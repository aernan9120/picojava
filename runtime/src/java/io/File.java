package java.io;

import java.util.ArrayList;
import java.util.List;
import picocalc.internal.NativeIO;

public class File implements Serializable, Comparable<File> {
    public static final char separatorChar = '/';
    public static final String separator = "/";
    public static final char pathSeparatorChar = ':';
    public static final String pathSeparator = ":";
    private final String path;

    private static String normalize(String p) {
        if (p.isEmpty()) return p;
        StringBuilder sb = new StringBuilder();
        char prev = 0;
        for (int i = 0; i < p.length(); i++) {
            char c = p.charAt(i);
            if (c == '\\') c = '/';
            if (c == '/' && prev == '/') continue;
            sb.append(c);
            prev = c;
        }
        if (sb.length() > 1 && sb.charAt(sb.length() - 1) == '/') sb.setLength(sb.length() - 1);
        return sb.toString();
    }
    public File(String pathname) {
        if (pathname == null) throw new NullPointerException();
        this.path = normalize(pathname);
    }
    public File(String parent, String child) {
        if (child == null) throw new NullPointerException();
        if (parent == null) this.path = normalize(child);
        else if (parent.isEmpty()) this.path = normalize("/" + child);
        else this.path = normalize(parent + "/" + child);
    }
    public File(File parent, String child) { this(parent == null ? null : parent.getPath(), child); }

    public String getName() {
        int index = path.lastIndexOf('/');
        return path.substring(index + 1);
    }
    public String getParent() {
        int index = path.lastIndexOf('/');
        if (index < 0) return null;
        if (index == 0) return path.length() > 1 ? "/" : null;
        return path.substring(0, index);
    }
    public File getParentFile() {
        String p = getParent();
        return p == null ? null : new File(p);
    }
    public String getPath() { return path; }
    public boolean isAbsolute() { return path.startsWith("/"); }
    public String getAbsolutePath() {
        if (isAbsolute()) return path;
        String cwd = System.getProperty("user.dir");
        if (cwd.endsWith("/")) return cwd + path;
        return cwd + "/" + path;
    }
    public File getAbsoluteFile() { return new File(getAbsolutePath()); }
    public String getCanonicalPath() throws IOException { return NativeIO.normalize(getAbsolutePath()); }
    public File getCanonicalFile() throws IOException { return new File(getCanonicalPath()); }
    public boolean canRead() { return exists(); }
    public boolean canWrite() { return true; }
    public boolean canExecute() { return false; }
    public boolean exists() { return NativeIO.exists(getAbsolutePath()); }
    public boolean isDirectory() { return NativeIO.isDirectory(getAbsolutePath()); }
    public boolean isFile() { return exists() && !isDirectory(); }
    public boolean isHidden() { return getName().startsWith("."); }
    public long lastModified() { return NativeIO.lastModified(getAbsolutePath()); }
    public long length() { return NativeIO.length(getAbsolutePath()); }
    public boolean createNewFile() throws IOException {
        if (exists()) return false;
        int h = NativeIO.open(getAbsolutePath(), NativeIO.WRITE | NativeIO.CREATE);
        if (h < 0) throw new IOException("Cannot create " + path);
        NativeIO.close(h);
        return true;
    }
    public boolean delete() { return NativeIO.delete(getAbsolutePath()); }
    public void deleteOnExit() {}
    public String[] list() { return NativeIO.list(getAbsolutePath()); }
    public String[] list(FilenameFilter filter) {
        String[] names = list();
        if (names == null || filter == null) return names;
        List<String> v = new ArrayList<>();
        for (String n : names) if (filter.accept(this, n)) v.add(n);
        return v.toArray(new String[0]);
    }
    public File[] listFiles() {
        String[] ss = list();
        if (ss == null) return null;
        File[] fs = new File[ss.length];
        for (int i = 0; i < ss.length; i++) fs[i] = new File(this, ss[i]);
        return fs;
    }
    public File[] listFiles(FilenameFilter filter) {
        String[] ss = list();
        if (ss == null) return null;
        List<File> files = new ArrayList<>();
        for (String s : ss) if (filter == null || filter.accept(this, s)) files.add(new File(this, s));
        return files.toArray(new File[0]);
    }
    public File[] listFiles(FileFilter filter) {
        String[] ss = list();
        if (ss == null) return null;
        List<File> files = new ArrayList<>();
        for (String s : ss) {
            File f = new File(this, s);
            if (filter == null || filter.accept(f)) files.add(f);
        }
        return files.toArray(new File[0]);
    }
    public boolean mkdir() { return NativeIO.mkdir(getAbsolutePath()); }
    public boolean mkdirs() {
        if (exists()) return false;
        if (mkdir()) return true;
        File parent = getCanonicalFileQuiet().getParentFile();
        return parent != null && (parent.mkdirs() || parent.exists()) && mkdir();
    }
    private File getCanonicalFileQuiet() {
        try { return getCanonicalFile(); } catch (IOException e) { return getAbsoluteFile(); }
    }
    public boolean renameTo(File dest) { return NativeIO.rename(getAbsolutePath(), dest.getAbsolutePath()); }
    public boolean setLastModified(long time) { return false; }
    public boolean setReadOnly() { return false; }
    public boolean setWritable(boolean writable) { return true; }
    public boolean setReadable(boolean readable) { return true; }
    public boolean setExecutable(boolean executable) { return false; }
    public static File[] listRoots() { return new File[] {new File("/")}; }
    public long getTotalSpace() { return NativeIO.totalSpace(); }
    public long getFreeSpace() { return NativeIO.freeSpace(); }
    public long getUsableSpace() { return NativeIO.freeSpace(); }
    public static File createTempFile(String prefix, String suffix, File directory) throws IOException {
        if (directory == null) directory = new File(System.getProperty("java.io.tmpdir"));
        directory.mkdirs();
        java.util.Random r = new java.util.Random();
        for (;;) {
            File f = new File(directory, prefix + Integer.toHexString(r.nextInt() & 0xffffff) + (suffix == null ? ".tmp" : suffix));
            if (f.createNewFile()) return f;
        }
    }
    public static File createTempFile(String prefix, String suffix) throws IOException { return createTempFile(prefix, suffix, null); }
    public int compareTo(File pathname) { return path.compareTo(pathname.path); }
    public boolean equals(Object obj) { return obj instanceof File && compareTo((File) obj) == 0; }
    public int hashCode() { return path.hashCode() ^ 1234321; }
    public String toString() { return path; }
    public java.nio.file.Path toPath() { return java.nio.file.Paths.get(path); }
}
