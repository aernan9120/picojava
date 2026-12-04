package java.nio.file;

import java.io.File;

public interface Path extends Comparable<Path> {
    File toFile();
    Path getFileName();
    Path getParent();
    Path resolve(String other);
    Path toAbsolutePath();
    boolean isAbsolute();
    static Path of(String first, String... more) { return Paths.get(first, more); }
}
