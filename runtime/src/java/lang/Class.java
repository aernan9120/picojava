package java.lang;

import java.io.InputStream;

public final class Class<T> implements java.io.Serializable, java.lang.reflect.Type {
    private long vmref;
    private transient String name;
    private transient T[] enumConstants;

    private Class() {}

    public String getName() {
        String n = name;
        if (n == null) name = n = getName0();
        return n;
    }
    private native String getName0();

    public String getSimpleName() {
        if (isArray()) return getComponentType().getSimpleName() + "[]";
        String n = getName();
        int i = Math.max(n.lastIndexOf('.'), n.lastIndexOf('$'));
        String s = n.substring(i + 1);
        if (s.length() > 0 && Character.isDigit(s.charAt(0))) return "";
        return s;
    }
    public String getTypeName() {
        if (isArray()) return getComponentType().getTypeName() + "[]";
        return getName();
    }
    public String getCanonicalName() {
        if (isArray()) return getComponentType().getCanonicalName() + "[]";
        return getName().replace('$', '.');
    }
    public String getPackageName() {
        Class<?> c = this;
        while (c.isArray()) c = c.getComponentType();
        if (c.isPrimitive()) return "java.lang";
        String n = c.getName();
        int i = n.lastIndexOf('.');
        return i < 0 ? "" : n.substring(0, i);
    }
    public String toString() {
        return (isInterface() ? "interface " : (isPrimitive() ? "" : "class ")) + getName();
    }

    public static Class<?> forName(String className) throws ClassNotFoundException {
        return forName0(className, true);
    }
    public static Class<?> forName(String name, boolean initialize, ClassLoader loader) throws ClassNotFoundException {
        return forName0(name, initialize);
    }
    private static native Class<?> forName0(String name, boolean initialize) throws ClassNotFoundException;

    public native boolean isInstance(Object obj);
    public native boolean isAssignableFrom(Class<?> cls);
    public native boolean isInterface();
    public native boolean isArray();
    public native boolean isPrimitive();
    public native int getModifiers();
    public native Class<? super T> getSuperclass();
    public native Class<?> getComponentType();
    private native Class<?>[] getInterfaces0();
    public Class<?>[] getInterfaces() { return getInterfaces0(); }
    public boolean isAnnotation() { return (getModifiers() & 0x2000) != 0; }
    public boolean isSynthetic() { return (getModifiers() & 0x1000) != 0; }
    public boolean isEnum() { return isEnum0(); }
    private native boolean isEnum0();
    public boolean isRecord() { return getSuperclass() == Record.class; }
    public boolean isAnonymousClass() { return getSimpleName().isEmpty() && !isArray(); }
    public boolean isMemberClass() { return getDeclaringClass() != null; }
    public Class<?> getDeclaringClass() { return getDeclaringClass0(); }
    public Class<?> getEnclosingClass() { return getDeclaringClass0(); }
    private native Class<?> getDeclaringClass0();
    public Class<?> arrayType() { return java.lang.reflect.Array.newInstance(this, 0).getClass(); }
    public Class<?> componentType() { return getComponentType(); }

    @SuppressWarnings("unchecked")
    @Deprecated
    public T newInstance() throws InstantiationException, IllegalAccessException {
        return (T) newInstance0();
    }
    private native Object newInstance0() throws InstantiationException;

    @SuppressWarnings("unchecked")
    public T[] getEnumConstants() {
        T[] v = getEnumConstantsShared();
        return v == null ? null : (T[]) v.clone();
    }
    @SuppressWarnings("unchecked")
    T[] getEnumConstantsShared() {
        if (enumConstants == null) enumConstants = (T[]) getEnumConstants0();
        return enumConstants;
    }
    private native Object[] getEnumConstants0();

    public native boolean desiredAssertionStatus();

    @SuppressWarnings("unchecked")
    public T cast(Object obj) {
        if (obj != null && !isInstance(obj))
            throw new ClassCastException("Cannot cast " + obj.getClass().getName() + " to " + getName());
        return (T) obj;
    }
    @SuppressWarnings("unchecked")
    public <U> Class<? extends U> asSubclass(Class<U> clazz) {
        if (clazz.isAssignableFrom(this)) return (Class<? extends U>) this;
        throw new ClassCastException(this.toString());
    }

    static native Class<?> getPrimitiveClass(String name);

    public ClassLoader getClassLoader() { return ClassLoader.getSystemClassLoader(); }

    public InputStream getResourceAsStream(String name) {
        return ClassLoader.getSystemClassLoader().getResourceAsStream(resolveName(name));
    }
    private String resolveName(String name) {
        if (name.startsWith("/")) return name.substring(1);
        String pkg = getPackageName();
        return pkg.isEmpty() ? name : pkg.replace('.', '/') + "/" + name;
    }
    public int hashCode() { return super.hashCode(); }
}
