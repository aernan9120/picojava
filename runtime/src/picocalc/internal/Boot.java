package picocalc.internal;

/** VM entry point: initialises the system and runs the program's main(). */
public final class Boot {
    private Boot() {}

    static void main(String className, String[] args) {
        try {
            Class<?> c = Class.forName(className);
            invokeMain(c, args);
        } catch (ClassNotFoundException e) {
            System.err.println("Error: Could not find or load main class " + className);
            System.exit(1);
        } catch (Throwable t) {
            System.err.print("Exception in thread \"main\" ");
            t.printStackTrace();
            System.exit(1);
        } finally {
            System.out.flush();
        }
    }

    private static native void invokeMain(Class<?> c, String[] args) throws Throwable;
}
