package java.lang;

import java.io.*;

public abstract class ClassLoader {
    private static ClassLoader system;
    protected ClassLoader() {}
    public static ClassLoader getSystemClassLoader() {
        if (system == null) system = new ClassLoader() {};
        return system;
    }
    public Class<?> loadClass(String name) throws ClassNotFoundException { return Class.forName(name, false, this); }
    public ClassLoader getParent() { return null; }
    /** Resources are looked up relative to the program's directory (user.dir). */
    public InputStream getResourceAsStream(String name) {
        try {
            File f = new File(System.getProperty("user.dir"), name);
            if (f.isFile()) return new FileInputStream(f);
        } catch (IOException e) {
        }
        return null;
    }
    public static InputStream getSystemResourceAsStream(String name) {
        return getSystemClassLoader().getResourceAsStream(name);
    }
}
