package java.nio.file;

import java.io.File;

public final class Paths {
    private Paths() {}
    public static Path get(String first, String... more) {
        StringBuilder sb = new StringBuilder(first);
        for (String m : more) sb.append('/').append(m);
        return new SimplePath(new File(sb.toString()));
    }
    static final class SimplePath implements Path {
        final File f;
        SimplePath(File f) { this.f = f; }
        public File toFile() { return f; }
        public Path getFileName() { return new SimplePath(new File(f.getName())); }
        public Path getParent() { File p = f.getParentFile(); return p == null ? null : new SimplePath(p); }
        public Path resolve(String other) { return other.startsWith("/") ? Paths.get(other) : new SimplePath(new File(f, other)); }
        public Path toAbsolutePath() { return new SimplePath(f.getAbsoluteFile()); }
        public boolean isAbsolute() { return f.isAbsolute(); }
        public int compareTo(Path o) { return f.compareTo(o.toFile()); }
        public boolean equals(Object o) { return o instanceof Path && f.equals(((Path) o).toFile()); }
        public int hashCode() { return f.hashCode(); }
        public String toString() { return f.getPath(); }
    }
}
