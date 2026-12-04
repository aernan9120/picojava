package java.nio.file;

import java.io.*;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.stream.Stream;

public final class Files {
    private Files() {}
    public static boolean exists(Path p, LinkOption... o) { return p.toFile().exists(); }
    public static boolean notExists(Path p, LinkOption... o) { return !p.toFile().exists(); }
    public static boolean isDirectory(Path p, LinkOption... o) { return p.toFile().isDirectory(); }
    public static boolean isRegularFile(Path p, LinkOption... o) { return p.toFile().isFile(); }
    public static long size(Path p) throws IOException { return p.toFile().length(); }
    public static void delete(Path p) throws IOException {
        if (!p.toFile().delete()) throw new IOException("cannot delete " + p);
    }
    public static boolean deleteIfExists(Path p) throws IOException { return p.toFile().delete(); }
    public static Path createDirectory(Path p, Object... attrs) throws IOException {
        if (!p.toFile().mkdir()) throw new IOException("cannot create " + p);
        return p;
    }
    public static Path createDirectories(Path p, Object... attrs) throws IOException { p.toFile().mkdirs(); return p; }
    public static byte[] readAllBytes(Path p) throws IOException {
        try (FileInputStream in = new FileInputStream(p.toFile())) { return in.readAllBytes(); }
    }
    public static String readString(Path p) throws IOException { return new String(readAllBytes(p), StandardCharsets.UTF_8); }
    public static String readString(Path p, Charset cs) throws IOException { return new String(readAllBytes(p), cs); }
    public static List<String> readAllLines(Path p) throws IOException { return readAllLines(p, StandardCharsets.UTF_8); }
    public static List<String> readAllLines(Path p, Charset cs) throws IOException {
        List<String> l = new ArrayList<>();
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(p.toFile()), cs))) {
            String s;
            while ((s = r.readLine()) != null) l.add(s);
        }
        return l;
    }
    public static Stream<String> lines(Path p) throws IOException { return readAllLines(p).stream(); }
    public static Path write(Path p, byte[] bytes, OpenOption... options) throws IOException {
        boolean append = false;
        for (OpenOption o : options) if (o == StandardOpenOption.APPEND) append = true;
        try (FileOutputStream out = new FileOutputStream(p.toFile(), append)) { out.write(bytes); }
        return p;
    }
    public static Path writeString(Path p, CharSequence s, OpenOption... options) throws IOException {
        return write(p, s.toString().getBytes(StandardCharsets.UTF_8), options);
    }
    public static Path write(Path p, Iterable<? extends CharSequence> lines, OpenOption... options) throws IOException {
        StringBuilder sb = new StringBuilder();
        for (CharSequence l : lines) sb.append(l).append('\n');
        return writeString(p, sb, options);
    }
    public static BufferedReader newBufferedReader(Path p) throws IOException { return new BufferedReader(new FileReader(p.toFile())); }
    public static BufferedWriter newBufferedWriter(Path p, OpenOption... options) throws IOException {
        boolean append = false;
        for (OpenOption o : options) if (o == StandardOpenOption.APPEND) append = true;
        return new BufferedWriter(new FileWriter(p.toFile(), append));
    }
    public static InputStream newInputStream(Path p, OpenOption... options) throws IOException { return new FileInputStream(p.toFile()); }
    public static OutputStream newOutputStream(Path p, OpenOption... options) throws IOException { return new FileOutputStream(p.toFile()); }
    public static Stream<Path> list(Path dir) throws IOException {
        String[] names = dir.toFile().list();
        if (names == null) throw new IOException("not a directory: " + dir);
        List<Path> l = new ArrayList<>();
        for (String n : names) l.add(dir.resolve(n));
        return l.stream();
    }
    public static Path copy(Path source, Path target, CopyOption... options) throws IOException {
        write(target, readAllBytes(source));
        return target;
    }
    public static Path move(Path source, Path target, CopyOption... options) throws IOException {
        if (!source.toFile().renameTo(target.toFile())) throw new IOException("cannot move " + source);
        return target;
    }
}
