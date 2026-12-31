package dev.peach.core;

import android.os.Handler;
import android.os.Looper;
import java.lang.ref.PhantomReference;
import java.lang.ref.ReferenceQueue;
import java.lang.reflect.Array;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;

// JavaScript calls into public Java APIs by name. JavaScript numbers arrive as
// Double, strings as String, arrays as Object[], and functions or plain objects
// as a Callback that becomes a Proxy for the interface a parameter names.
@SuppressWarnings("unused") // called by the native runtime and generated subclasses
public final class PeachJava {
  private PeachJava() {}

  // self is the Java object when a generated subclass calls its JavaScript methods
  static native Object invokeCallback(long callback, Object self, String method, Object[] arguments);

  static native void releaseCallback(long callback);

  static final class Callback {
    final long id;

    Callback(long id) {
      this.id = id;
    }

    @Override
    protected void finalize() {
      releaseCallback(id);
    }
  }

  // the functions a subclass calls, held for as long as its object lives
  private static final class Held extends PhantomReference<Object> {
    static final ReferenceQueue<Object> dead = new ReferenceQueue<>();
    static final Set<Held> live = ConcurrentHashMap.newKeySet();
    final Callback callback;

    Held(Object object, Callback callback) {
      super(object, dead);
      this.callback = callback;
      for (Object held = dead.poll(); held != null; held = dead.poll()) live.remove(held);
      live.add(this);
    }
  }

  private static final HashMap<Class<?>, HashMap<String, Object>> members = new HashMap<>();
  private static final HashMap<String, PeachSubclass.Generated> subclasses = new HashMap<>();
  private static final HashMap<Class<?>, Method[]> overrides = new HashMap<>();
  private static final Handler main = new Handler(Looper.getMainLooper());

  static Class<?> type(String name) throws ClassNotFoundException {
    return Class.forName(name, false, PeachJava.class.getClassLoader());
  }

  // 1 when the name is a method, 2 when it is a field, 0 when it is neither
  static int kind(Class<?> type, Object target, String name) {
    final Object member = member(target == null ? type : target.getClass(), name, target == null);
    return member == null ? 0 : member instanceof Field ? 2 : 1;
  }

  static Object call(Class<?> type, Object target, String name, Object[] arguments) throws Throwable {
    final Class<?> owner = target == null ? type : target.getClass();
    final Object member = member(owner, name, target == null);
    if (!(member instanceof Method[])) throw new NoSuchMethodException(owner.getName() + "." + name);
    final Method method = (Method) choose((Method[]) member, arguments, owner.getName() + "." + name);
    try {
      return export(method.invoke(target, convert(method.getParameterTypes(), method.isVarArgs(), arguments)), method.getReturnType());
    } catch (InvocationTargetException error) {
      throw error.getCause();
    }
  }

  static Object construct(Class<?> type, Object[] arguments) throws Throwable {
    if (Modifier.isAbstract(type.getModifiers()))
      throw new InstantiationException(type.getName() + " is abstract");
    final Constructor<?> constructor = (Constructor<?>) choose(type.getConstructors(), arguments, "new " + type.getName());
    try {
      return constructor.newInstance(convert(constructor.getParameterTypes(), constructor.isVarArgs(), arguments));
    } catch (InvocationTargetException error) {
      throw error.getCause();
    }
  }

  static Object extend(Class<?> base, Callback callback, Object[] names, Object[] arguments) throws Throwable {
    if (base.isInterface()) return implement(base, callback);
    if (Modifier.isFinal(base.getModifiers())) throw new IllegalArgumentException(base.getName() + " is final");
    final ArrayList<String> methodNames = new ArrayList<>();
    for (Object name : names) methodNames.add((String) name);
    final String key = base.getName() + " " + methodNames;
    PeachSubclass.Generated generated = subclasses.get(key);
    if (generated == null) {
      generated = PeachSubclass.generate(base, PeachSubclass.overridable(base, methodNames));
      subclasses.put(key, generated);
      overrides.put(generated.type, generated.methods);
    }
    final List<Constructor<?>> constructors = PeachSubclass.constructors(base);
    final Constructor<?> parent = (Constructor<?>) choose(constructors.toArray(), arguments, "new " + base.getName());
    final Class<?>[] parameters = parent.getParameterTypes();
    final Class<?>[] own = Arrays.copyOf(parameters, parameters.length + 1);
    own[parameters.length] = long.class;
    final Object[] values = Arrays.copyOf(convert(parameters, parent.isVarArgs(), arguments), parameters.length + 1);
    values[parameters.length] = callback.id;
    try {
      final Object object = generated.type.getConstructor(own).newInstance(values);
      new Held(object, callback);
      return object;
    } catch (InvocationTargetException error) {
      throw error.getCause();
    }
  }

  // a generated subclass's override: the JavaScript method with its name, or the default result
  public static Object dispatch(long callback, Object self, int index, Object[] arguments) throws InterruptedException {
    final Method method = overrides.get(self.getClass())[index];
    return call(callback, self, method, arguments);
  }

  static Object get(Class<?> type, Object target, String name) throws IllegalAccessException {
    final Field field = (Field) member(target == null ? type : target.getClass(), name, target == null);
    return export(field.get(target), field.getType());
  }

  static void set(Class<?> type, Object target, String name, Object value) throws IllegalAccessException {
    final Field field = (Field) member(target == null ? type : target.getClass(), name, target == null);
    if (score(field.getType(), value) < 0)
      throw new IllegalArgumentException(field.getName() + " takes " + field.getType().getName());
    field.set(target, convert(field.getType(), value));
  }

  private static Object member(Class<?> owner, String name, boolean isStatic) {
    HashMap<String, Object> byName = members.get(owner);
    if (byName == null) members.put(owner, byName = new HashMap<>());
    final String key = (isStatic ? "+" : "-") + name;
    if (byName.containsKey(key)) return byName.get(key);
    final ArrayList<Method> methods = new ArrayList<>();
    for (Method method : owner.getMethods()) {
      if (!method.getName().equals(name) || method.isBridge() || method.isSynthetic()) continue;
      if (Modifier.isStatic(method.getModifiers()) != isStatic) continue;
      final Method visible = visible(method);
      if (visible != null && !overridden(methods, visible)) methods.add(visible);
    }
    Object member = methods.isEmpty() ? null : methods.toArray(new Method[0]);
    if (member == null) {
      try {
        final Field field = owner.getField(name);
        if (Modifier.isStatic(field.getModifiers()) == isStatic && visible(field.getDeclaringClass())) member = field;
      } catch (NoSuchFieldException ignored) {
        // neither a method nor a field
      }
    }
    byName.put(key, member);
    return member;
  }

  private static boolean overridden(List<Method> methods, Method method) {
    for (Method other : methods)
      if (Arrays.equals(other.getParameterTypes(), method.getParameterTypes())) return true;
    return false;
  }

  private static boolean visible(Class<?> type) {
    for (Class<?> c = type; c != null; c = c.getEnclosingClass())
      if (!Modifier.isPublic(c.getModifiers())) return false;
    return true;
  }

  // a public method declared by a hidden class is reachable through the public
  // supertype that declares it, as compiled Java calls it
  private static Method visible(Method method) {
    if (visible(method.getDeclaringClass())) return method;
    final ArrayList<Class<?>> types = new ArrayList<>();
    for (Class<?> c = method.getDeclaringClass(); c != null; c = c.getSuperclass()) types.add(c);
    for (int i = 0; i < types.size(); i++) {
      final Class<?> type = types.get(i);
      for (Class<?> parent : type.getInterfaces()) if (!types.contains(parent)) types.add(parent);
      if (!visible(type)) continue;
      try {
        return type.getMethod(method.getName(), method.getParameterTypes());
      } catch (NoSuchMethodException ignored) {
        // declared further up
      }
    }
    return null;
  }

  private static Object choose(Object[] candidates, Object[] arguments, String name) {
    Object best = null;
    int bestScore = -1;
    for (Object candidate : candidates) {
      final boolean isMethod = candidate instanceof Method;
      final Class<?>[] parameters = isMethod
          ? ((Method) candidate).getParameterTypes()
          : ((Constructor<?>) candidate).getParameterTypes();
      final boolean varArgs = isMethod ? ((Method) candidate).isVarArgs() : ((Constructor<?>) candidate).isVarArgs();
      final int score = score(parameters, varArgs, arguments);
      if (score > bestScore) {
        best = candidate;
        bestScore = score;
      }
    }
    if (best == null) {
      final StringBuilder kinds = new StringBuilder();
      for (Object argument : arguments)
        kinds.append(kinds.length() == 0 ? "" : ", ").append(argument == null ? "null" : argument.getClass().getSimpleName());
      throw new IllegalArgumentException(name + " takes no (" + kinds + ")");
    }
    return best;
  }

  private static int score(Class<?>[] parameters, boolean varArgs, Object[] arguments) {
    if (varArgs && !(arguments.length == parameters.length && arguments[parameters.length - 1] instanceof Object[])) {
      if (arguments.length < parameters.length - 1) return -1;
      int total = 0;
      for (int i = 0; i < parameters.length - 1; i++) {
        final int score = score(parameters[i], arguments[i]);
        if (score < 0) return -1;
        total += score;
      }
      final Class<?> element = parameters[parameters.length - 1].getComponentType();
      for (int i = parameters.length - 1; i < arguments.length; i++) {
        final int score = score(element, arguments[i]);
        if (score < 0) return -1;
        total += score;
      }
      return total;
    }
    if (parameters.length != arguments.length) return -1;
    int total = 1;
    for (int i = 0; i < parameters.length; i++) {
      final int score = score(parameters[i], arguments[i]);
      if (score < 0) return -1;
      total += score;
    }
    return total;
  }

  // how well a JavaScript value fits a parameter: -1 for not at all, higher for closer
  private static int score(Class<?> type, Object value) {
    if (value == null) return type.isPrimitive() ? -1 : 1;
    if (value instanceof Double) {
      final double number = (Double) value;
      final boolean integral = number == Math.rint(number) && !Double.isInfinite(number);
      if (type == double.class) return integral ? 3 : 5;
      if (type == Double.class) return integral ? 2 : 4;
      if (type == float.class) return integral ? 2 : 4;
      if (type == Float.class) return integral ? 1 : 3;
      if (!integral) return type.isAssignableFrom(Double.class) ? 1 : -1;
      if (type == int.class) return fits(number, Integer.MIN_VALUE, Integer.MAX_VALUE) ? 5 : -1;
      if (type == Integer.class) return fits(number, Integer.MIN_VALUE, Integer.MAX_VALUE) ? 4 : -1;
      if (type == long.class) return 4;
      if (type == Long.class) return 3;
      if (type == short.class || type == Short.class) return fits(number, Short.MIN_VALUE, Short.MAX_VALUE) ? 2 : -1;
      if (type == byte.class || type == Byte.class) return fits(number, Byte.MIN_VALUE, Byte.MAX_VALUE) ? 2 : -1;
      return type.isAssignableFrom(Double.class) ? 1 : -1;
    }
    if (value instanceof String) {
      if (type == String.class) return 5;
      if (type == CharSequence.class) return 4;
      if (type == char.class || type == Character.class) return ((String) value).length() == 1 ? 3 : -1;
      return type.isAssignableFrom(String.class) ? 1 : -1;
    }
    if (value instanceof Boolean) {
      if (type == boolean.class) return 5;
      if (type == Boolean.class) return 4;
      return type.isAssignableFrom(Boolean.class) ? 1 : -1;
    }
    if (value instanceof Callback) return type.isInterface() ? 3 : -1;
    if (value instanceof Object[] && type.isArray()) {
      int total = 2;
      for (Object item : (Object[]) value) {
        final int score = score(type.getComponentType(), item);
        if (score < 0) return -1;
        total = Math.min(total, score);
      }
      return total;
    }
    if (type.isPrimitive()) return -1;
    if (type == value.getClass()) return 5;
    return type.isInstance(value) ? 4 : -1;
  }

  private static boolean fits(double number, long min, long max) {
    return number >= min && number <= max;
  }

  private static Object[] convert(Class<?>[] parameters, boolean varArgs, Object[] arguments) {
    final Object[] values = new Object[parameters.length];
    final boolean packed = varArgs && !(arguments.length == parameters.length && arguments[parameters.length - 1] instanceof Object[]);
    final int direct = packed ? parameters.length - 1 : parameters.length;
    for (int i = 0; i < direct; i++) values[i] = convert(parameters[i], arguments[i]);
    if (packed) {
      final Class<?> element = parameters[direct].getComponentType();
      final Object array = Array.newInstance(element, arguments.length - direct);
      for (int i = direct; i < arguments.length; i++) Array.set(array, i - direct, convert(element, arguments[i]));
      values[direct] = array;
    }
    return values;
  }

  private static Object convert(Class<?> type, Object value) {
    if (value instanceof Double) {
      final double number = (Double) value;
      if (type == int.class || type == Integer.class) return (int) number;
      if (type == long.class || type == Long.class) return (long) number;
      if (type == float.class || type == Float.class) return (float) number;
      if (type == short.class || type == Short.class) return (short) number;
      if (type == byte.class || type == Byte.class) return (byte) number;
      return value;
    }
    if (value instanceof String && (type == char.class || type == Character.class)) return ((String) value).charAt(0);
    if (value instanceof Callback) return implement(type, (Callback) value);
    if (value instanceof Object[] && type.isArray()) {
      final Object[] items = (Object[]) value;
      final Object array = Array.newInstance(type.getComponentType(), items.length);
      for (int i = 0; i < items.length; i++) Array.set(array, i, convert(type.getComponentType(), items[i]));
      return array;
    }
    return value;
  }

  // what JavaScript receives: strings for text, Object[] for every array
  private static Object export(Object value, Class<?> type) {
    if (value instanceof CharSequence && !(value instanceof String) && type == CharSequence.class) return value.toString();
    if (value == null || !value.getClass().isArray() || value instanceof Object[]) return value;
    final Object[] items = new Object[Array.getLength(value)];
    for (int i = 0; i < items.length; i++) items[i] = Array.get(value, i);
    return items;
  }

  private static Object implement(Class<?> type, Callback callback) {
    final InvocationHandler handler = (proxy, method, arguments) -> {
      if (method.getDeclaringClass() == Object.class) {
        switch (method.getName()) {
          case "equals":
            return proxy == arguments[0];
          case "hashCode":
            return System.identityHashCode(proxy);
          default:
            return "JavaScript " + type.getName();
        }
      }
      return call(callback.id, null, method, arguments == null ? new Object[0] : arguments);
    };
    return Proxy.newProxyInstance(type.getClassLoader(), new Class<?>[] {type}, handler);
  }

  private static Object call(long callback, Object self, Method method, Object[] values) throws InterruptedException {
    for (int i = 0; i < values.length; i++) values[i] = export(values[i], method.getParameterTypes()[i]);
    final Class<?> result = method.getReturnType();
    if (Looper.myLooper() == Looper.getMainLooper())
      return returned(result, invokeCallback(callback, self, method.getName(), values));
    if (result == void.class) {
      main.post(() -> invokeCallback(callback, self, method.getName(), values));
      return null;
    }
    final Object[] box = new Object[1];
    final CountDownLatch done = new CountDownLatch(1);
    main.post(() -> {
      try {
        box[0] = invokeCallback(callback, self, method.getName(), values);
      } finally {
        done.countDown();
      }
    });
    done.await();
    return returned(result, box[0]);
  }

  private static Object returned(Class<?> type, Object value) {
    if (type == void.class) return null;
    if (value == null && type.isPrimitive()) {
      if (type == boolean.class) return false;
      if (type == char.class) return '\0';
      return convert(type, 0.0);
    }
    return convert(type, value);
  }
}
