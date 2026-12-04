package java.lang.runtime;

import java.lang.invoke.*;

public class ObjectMethods {
    private ObjectMethods() {}
    public static Object bootstrap(MethodHandles.Lookup lookup, String methodName, TypeDescriptor type,
                                   Class<?> recordClass, String names, MethodHandle... getters) throws Throwable {
        throw new UnsupportedOperationException();
    }
}
