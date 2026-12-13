package dev.peach.core;

import dalvik.system.InMemoryDexClassLoader;
import java.io.ByteArrayOutputStream;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.zip.Adler32;

// Writes a dex class that extends a Java class for JavaScript. Each constructor
// takes the superclass constructor's parameters and then the callback id, and
// each overridden method boxes its arguments into PeachJava.dispatch.
final class PeachSubclass {
  private PeachSubclass() {}

  static final class Generated {
    final Class<?> type;
    final Method[] methods;

    Generated(Class<?> type, Method[] methods) {
      this.type = type;
      this.methods = methods;
    }
  }

  private static final String DISPATCH_OWNER = "Ldev/peach/core/PeachJava;";
  private static final String DISPATCH_PROTO = "(JLjava/lang/Object;I[Ljava/lang/Object;)Ljava/lang/Object;";
  private static int count;

  // the methods a subclass may override: the named ones and every abstract one
  static Method[] overridable(Class<?> base, List<String> names) {
    final TreeMap<String, Method> found = new TreeMap<>();
    for (Class<?> c = base; c != null; c = c.getSuperclass()) {
      for (Method method : c.getDeclaredMethods()) {
        final int modifiers = method.getModifiers();
        if (Modifier.isStatic(modifiers) || Modifier.isFinal(modifiers) || method.isSynthetic()) continue;
        if (!Modifier.isPublic(modifiers) && !Modifier.isProtected(modifiers)) continue;
        if (!Modifier.isAbstract(modifiers) && !names.contains(method.getName())) continue;
        found.putIfAbsent(method.getName() + descriptor(method.getParameterTypes(), method.getReturnType()), method);
      }
    }
    for (Class<?> parent : interfaces(base)) {
      for (Method method : parent.getMethods()) {
        if (Modifier.isStatic(method.getModifiers())) continue;
        if (!method.isDefault() || names.contains(method.getName()))
          found.putIfAbsent(method.getName() + descriptor(method.getParameterTypes(), method.getReturnType()), method);
      }
    }
    // a class's own implementation of an interface method wins over the interface's declaration
    final ArrayList<Method> methods = new ArrayList<>();
    for (Method method : found.values()) {
      if (method.getDeclaringClass().isInterface() && implemented(base, method) && !names.contains(method.getName())) continue;
      methods.add(method);
    }
    return methods.toArray(new Method[0]);
  }

  private static List<Class<?>> interfaces(Class<?> base) {
    final ArrayList<Class<?>> all = new ArrayList<>();
    for (Class<?> c = base; c != null; c = c.getSuperclass()) all.addAll(Arrays.asList(c.getInterfaces()));
    for (int i = 0; i < all.size(); i++)
      for (Class<?> parent : all.get(i).getInterfaces()) if (!all.contains(parent)) all.add(parent);
    return all;
  }

  private static boolean implemented(Class<?> base, Method method) {
    for (Class<?> c = base; c != null; c = c.getSuperclass()) {
      try {
        final Method own = c.getDeclaredMethod(method.getName(), method.getParameterTypes());
        if (!Modifier.isAbstract(own.getModifiers())) return true;
      } catch (NoSuchMethodException ignored) {
        // not declared at this level
      }
    }
    return false;
  }

  static Generated generate(Class<?> base, Method[] methods) throws Exception {
    final String name = "Ldev/peach/core/generated/Subclass" + (++count) + ";";
    final Dex dex = new Dex(name, descriptor(base), methods, constructors(base));
    final InMemoryDexClassLoader loader = new InMemoryDexClassLoader(ByteBuffer.wrap(dex.write()), PeachSubclass.class.getClassLoader());
    final Class<?> type = loader.loadClass(name.substring(1, name.length() - 1).replace('/', '.'));
    return new Generated(type, methods);
  }

  static List<Constructor<?>> constructors(Class<?> base) {
    final ArrayList<Constructor<?>> result = new ArrayList<>();
    for (Constructor<?> constructor : base.getDeclaredConstructors()) {
      final int modifiers = constructor.getModifiers();
      if (Modifier.isPublic(modifiers) || Modifier.isProtected(modifiers)) result.add(constructor);
    }
    return result;
  }

  static String descriptor(Class<?> type) {
    if (type == int.class) return "I";
    if (type == long.class) return "J";
    if (type == boolean.class) return "Z";
    if (type == byte.class) return "B";
    if (type == short.class) return "S";
    if (type == char.class) return "C";
    if (type == float.class) return "F";
    if (type == double.class) return "D";
    if (type == void.class) return "V";
    if (type.isArray()) return type.getName().replace('.', '/');
    return "L" + type.getName().replace('.', '/') + ";";
  }

  static String descriptor(Class<?>[] parameters, Class<?> result) {
    final StringBuilder builder = new StringBuilder("(");
    for (Class<?> parameter : parameters) builder.append(descriptor(parameter));
    return builder.append(')').append(descriptor(result)).toString();
  }

  private static boolean wide(Class<?> type) {
    return type == long.class || type == double.class;
  }

  private static Class<?> boxed(Class<?> type) {
    if (type == int.class) return Integer.class;
    if (type == long.class) return Long.class;
    if (type == boolean.class) return Boolean.class;
    if (type == byte.class) return Byte.class;
    if (type == short.class) return Short.class;
    if (type == char.class) return Character.class;
    if (type == float.class) return Float.class;
    return Double.class;
  }

  // the minimal dex file holding one class
  private static final class Dex {
    final String name;
    final String superName;
    final Method[] methods;
    final List<Constructor<?>> constructors;
    final TreeSet<String> strings = new TreeSet<>();
    final TreeSet<String> types = new TreeSet<>();
    final TreeSet<String> protos = new TreeSet<>();
    final ArrayList<String[]> methodRefs = new ArrayList<>();

    Dex(String name, String superName, Method[] methods, List<Constructor<?>> constructors) {
      this.name = name;
      this.superName = superName;
      this.methods = methods;
      this.constructors = constructors;
      type(name);
      type(superName);
      type("[Ljava/lang/Object;");
      type("J");
      string("peachCallback");
      reference(DISPATCH_OWNER, "dispatch", DISPATCH_PROTO);
      for (Constructor<?> constructor : constructors) {
        final Class<?>[] parameters = constructor.getParameterTypes();
        reference(superName, "<init>", descriptor(parameters, void.class));
        final Class<?>[] own = Arrays.copyOf(parameters, parameters.length + 1);
        own[parameters.length] = long.class;
        reference(name, "<init>", descriptor(own, void.class));
      }
      for (Method method : methods) {
        reference(name, method.getName(), descriptor(method.getParameterTypes(), method.getReturnType()));
        for (Class<?> parameter : method.getParameterTypes())
          if (parameter.isPrimitive())
            reference(descriptor(boxed(parameter)), "valueOf", "(" + descriptor(parameter) + ")" + descriptor(boxed(parameter)));
        final Class<?> result = method.getReturnType();
        if (result.isPrimitive() && result != void.class)
          reference(descriptor(boxed(result)), result.getName() + "Value", "()" + descriptor(result));
        else if (result != void.class) type(descriptor(result));
      }
    }

    void string(String value) {
      strings.add(value);
    }

    void type(String descriptor) {
      types.add(descriptor);
      string(descriptor);
    }

    void proto(String descriptor) {
      protos.add(descriptor);
      string(shorty(descriptor));
      for (String part : parts(descriptor)) type(part);
    }

    void reference(String owner, String method, String descriptor) {
      type(owner);
      string(method);
      proto(descriptor);
      methodRefs.add(new String[] {owner, method, descriptor});
    }

    static List<String> parts(String descriptor) {
      final ArrayList<String> parts = new ArrayList<>();
      int i = 1;
      while (i < descriptor.length()) {
        if (descriptor.charAt(i) == ')') {
          i++;
          continue;
        }
        int start = i;
        while (descriptor.charAt(i) == '[') i++;
        if (descriptor.charAt(i) == 'L') i = descriptor.indexOf(';', i);
        parts.add(descriptor.substring(start, ++i));
      }
      return parts;
    }

    static String shorty(String descriptor) {
      final List<String> parts = parts(descriptor);
      final StringBuilder builder = new StringBuilder();
      final String result = parts.get(parts.size() - 1);
      builder.append(result.length() > 1 ? 'L' : result.charAt(0));
      for (String part : parts.subList(0, parts.size() - 1)) builder.append(part.length() > 1 ? 'L' : part.charAt(0));
      return builder.toString();
    }

    int stringIndex(String value) {
      return strings.headSet(value).size();
    }

    int typeIndex(String descriptor) {
      final ArrayList<String> sorted = sortedTypes();
      return sorted.indexOf(descriptor);
    }

    ArrayList<String> sortedTypes() {
      final ArrayList<String> sorted = new ArrayList<>(types);
      sorted.sort((a, b) -> Integer.compare(stringIndex(a), stringIndex(b)));
      return sorted;
    }

    ArrayList<String> sortedProtos() {
      final ArrayList<String> sorted = new ArrayList<>(protos);
      sorted.sort((a, b) -> {
        final List<String> left = parts(a);
        final List<String> right = parts(b);
        final int result = Integer.compare(typeIndex(left.get(left.size() - 1)), typeIndex(right.get(right.size() - 1)));
        if (result != 0) return result;
        for (int i = 0; i < Math.min(left.size(), right.size()) - 1; i++) {
          final int parameter = Integer.compare(typeIndex(left.get(i)), typeIndex(right.get(i)));
          if (parameter != 0) return parameter;
        }
        return Integer.compare(left.size(), right.size());
      });
      return sorted;
    }

    ArrayList<String[]> sortedMethods() {
      final TreeMap<String, String[]> unique = new TreeMap<>();
      for (String[] ref : methodRefs) unique.put(ref[0] + " " + ref[1] + " " + ref[2], ref);
      final ArrayList<String> protoOrder = sortedProtos();
      final ArrayList<String[]> sorted = new ArrayList<>(unique.values());
      sorted.sort((a, b) -> {
        int result = Integer.compare(typeIndex(a[0]), typeIndex(b[0]));
        if (result == 0) result = Integer.compare(stringIndex(a[1]), stringIndex(b[1]));
        if (result == 0) result = Integer.compare(protoOrder.indexOf(a[2]), protoOrder.indexOf(b[2]));
        return result;
      });
      return sorted;
    }

    int methodIndex(List<String[]> sorted, String owner, String method, String descriptor) {
      for (int i = 0; i < sorted.size(); i++) {
        final String[] ref = sorted.get(i);
        if (ref[0].equals(owner) && ref[1].equals(method) && ref[2].equals(descriptor)) return i;
      }
      throw new IllegalStateException(owner + "." + method + descriptor);
    }

    byte[] write() throws Exception {
      final ArrayList<String> stringList = new ArrayList<>(strings);
      final ArrayList<String> typeList = sortedTypes();
      final ArrayList<String> protoList = sortedProtos();
      final ArrayList<String[]> methodList = sortedMethods();
      final int fieldIndex = 0;

      final int stringIdsOff = 0x70;
      final int typeIdsOff = stringIdsOff + stringList.size() * 4;
      final int protoIdsOff = typeIdsOff + typeList.size() * 4;
      final int fieldIdsOff = protoIdsOff + protoList.size() * 12;
      final int methodIdsOff = fieldIdsOff + 8;
      final int classDefsOff = methodIdsOff + methodList.size() * 8;
      final int dataOff = classDefsOff + 32;

      final Buffer data = new Buffer();
      // code items
      final ArrayList<Integer> constructorCode = new ArrayList<>();
      for (Constructor<?> constructor : constructors) {
        data.align(4);
        constructorCode.add(dataOff + data.size());
        constructorCode(data, constructor, methodList);
      }
      final ArrayList<Integer> methodCode = new ArrayList<>();
      for (int i = 0; i < methods.length; i++) {
        data.align(4);
        methodCode.add(dataOff + data.size());
        methodCode(data, methods[i], i, methodList);
      }
      final int codeCount = constructors.size() + methods.length;
      final int codeOff = codeCount > 0 ? constructorCode.isEmpty() ? methodCode.get(0) : constructorCode.get(0) : 0;
      // type lists for proto parameters
      data.align(4);
      final int typeListsOff = dataOff + data.size();
      final HashMap<String, Integer> parameterLists = new HashMap<>();
      int typeListCount = 0;
      for (String proto : protoList) {
        final List<String> parts = parts(proto);
        if (parts.size() == 1) continue;
        data.align(4);
        parameterLists.put(proto, dataOff + data.size());
        data.u4(parts.size() - 1);
        for (String part : parts.subList(0, parts.size() - 1)) data.u2(typeIndex(part));
        typeListCount++;
      }
      // string data
      final int stringDataOff = dataOff + data.size();
      final int[] stringOffsets = new int[stringList.size()];
      for (int i = 0; i < stringList.size(); i++) {
        stringOffsets[i] = dataOff + data.size();
        final String value = stringList.get(i);
        data.uleb(value.length());
        data.bytes(value.getBytes("UTF-8"));
        data.u1(0);
      }
      // class data
      final int classDataOff = dataOff + data.size();
      data.uleb(0);
      data.uleb(1);
      data.uleb(constructors.size());
      data.uleb(methods.length);
      data.uleb(fieldIndex);
      data.uleb(Modifier.PUBLIC);
      final ArrayList<int[]> direct = new ArrayList<>();
      for (int i = 0; i < constructors.size(); i++) {
        final Class<?>[] parameters = constructors.get(i).getParameterTypes();
        final Class<?>[] own = Arrays.copyOf(parameters, parameters.length + 1);
        own[parameters.length] = long.class;
        direct.add(new int[] {methodIndex(methodList, name, "<init>", descriptor(own, void.class)), constructorCode.get(i)});
      }
      direct.sort((a, b) -> Integer.compare(a[0], b[0]));
      int previous = 0;
      for (int[] entry : direct) {
        data.uleb(entry[0] - previous);
        previous = entry[0];
        data.uleb(Modifier.PUBLIC | 0x10000);
        data.uleb(entry[1]);
      }
      final ArrayList<int[]> virtual = new ArrayList<>();
      for (int i = 0; i < methods.length; i++)
        virtual.add(new int[] {methodIndex(methodList, name, methods[i].getName(), descriptor(methods[i].getParameterTypes(), methods[i].getReturnType())), methodCode.get(i)});
      virtual.sort((a, b) -> Integer.compare(a[0], b[0]));
      previous = 0;
      for (int[] entry : virtual) {
        data.uleb(entry[0] - previous);
        previous = entry[0];
        data.uleb(Modifier.PUBLIC);
        data.uleb(entry[1]);
      }
      // map list
      data.align(4);
      final int mapOff = dataOff + data.size();
      final ArrayList<int[]> map = new ArrayList<>();
      map.add(new int[] {0x0000, 1, 0});
      map.add(new int[] {0x0001, stringList.size(), stringIdsOff});
      map.add(new int[] {0x0002, typeList.size(), typeIdsOff});
      map.add(new int[] {0x0003, protoList.size(), protoIdsOff});
      map.add(new int[] {0x0004, 1, fieldIdsOff});
      map.add(new int[] {0x0005, methodList.size(), methodIdsOff});
      map.add(new int[] {0x0006, 1, classDefsOff});
      if (codeCount > 0) map.add(new int[] {0x2001, codeCount, codeOff});
      if (typeListCount > 0) map.add(new int[] {0x1001, typeListCount, parameterLists.values().stream().min(Integer::compare).get()});
      map.add(new int[] {0x2002, stringList.size(), stringDataOff});
      map.add(new int[] {0x2000, 1, classDataOff});
      map.add(new int[] {0x1000, 1, mapOff});
      data.u4(map.size());
      for (int[] item : map) {
        data.u2(item[0]);
        data.u2(0);
        data.u4(item[1]);
        data.u4(item[2]);
      }

      final Buffer file = new Buffer();
      file.bytes("dex\n035\0".getBytes("US-ASCII"));
      file.u4(0);
      file.bytes(new byte[20]);
      file.u4(dataOff + data.size());
      file.u4(0x70);
      file.u4(0x12345678);
      file.u4(0);
      file.u4(0);
      file.u4(mapOff);
      file.u4(stringList.size());
      file.u4(stringIdsOff);
      file.u4(typeList.size());
      file.u4(typeIdsOff);
      file.u4(protoList.size());
      file.u4(protoIdsOff);
      file.u4(1);
      file.u4(fieldIdsOff);
      file.u4(methodList.size());
      file.u4(methodIdsOff);
      file.u4(1);
      file.u4(classDefsOff);
      file.u4(data.size());
      file.u4(dataOff);
      for (int offset : stringOffsets) file.u4(offset);
      for (String type : typeList) file.u4(stringIndex(type));
      for (String proto : protoList) {
        file.u4(stringIndex(shorty(proto)));
        final List<String> parts = parts(proto);
        file.u4(typeIndex(parts.get(parts.size() - 1)));
        file.u4(parameterLists.getOrDefault(proto, 0));
      }
      file.u2(typeIndex(name));
      file.u2(typeIndex("J"));
      file.u4(stringIndex("peachCallback"));
      for (String[] ref : methodList) {
        file.u2(typeIndex(ref[0]));
        file.u2(protoList.indexOf(ref[2]));
        file.u4(stringIndex(ref[1]));
      }
      file.u4(typeIndex(name));
      file.u4(Modifier.PUBLIC);
      file.u4(typeIndex(superName));
      file.u4(0);
      file.u4(0xffffffff);
      file.u4(0);
      file.u4(classDataOff);
      file.u4(0);
      file.bytes(data.toByteArray());

      final byte[] bytes = file.toByteArray();
      final MessageDigest sha1 = MessageDigest.getInstance("SHA-1");
      sha1.update(bytes, 32, bytes.length - 32);
      System.arraycopy(sha1.digest(), 0, bytes, 12, 20);
      final Adler32 adler = new Adler32();
      adler.update(bytes, 12, bytes.length - 12);
      ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN).putInt(8, (int) adler.getValue());
      return bytes;
    }

    // locals v0-v1 hold the id; ins: this, the superclass parameters, then the id
    void constructorCode(Buffer out, Constructor<?> constructor, List<String[]> methodList) {
      final Class<?>[] parameters = constructor.getParameterTypes();
      int width = 1;
      for (Class<?> parameter : parameters) width += wide(parameter) ? 2 : 1;
      final int ins = width + 2;
      out.u2(2 + ins);
      out.u2(ins);
      out.u2(width);
      out.u2(0);
      out.u4(0);
      final Buffer code = new Buffer();
      code.u2(0x05); // move-wide/from16 v0, vId
      code.u2(2 + width);
      // iput-wide v0, vThis, peachCallback before the superclass runs any override
      code.u2(0x5a | (0 << 8) | (2 << 12));
      code.u2(0);
      code.u2(0x76 | (width << 8)); // invoke-direct/range {vThis ..}, super.<init>
      code.u2(methodIndex(methodList, superName, "<init>", descriptor(parameters, void.class)));
      code.u2(2);
      code.u2(0x0e);
      out.u4(code.size() / 2);
      out.bytes(code.toByteArray());
    }

    // locals v0..v6: v0-v1 id, v2 this, v3 index, v4 arguments, v5 value, v6 scratch
    void methodCode(Buffer out, Method method, int index, List<String[]> methodList) {
      final Class<?>[] parameters = method.getParameterTypes();
      int width = 1;
      for (Class<?> parameter : parameters) width += wide(parameter) ? 2 : 1;
      final int locals = 7;
      final int self = locals;
      out.u2(locals + width);
      out.u2(width);
      out.u2(5);
      out.u2(0);
      out.u4(0);
      final Buffer code = new Buffer();
      code.u2(0x53 | (0 << 8) | (self << 12)); // iget-wide v0, vThis
      code.u2(0);
      code.u2(0x08 | (2 << 8)); // move-object/from16 v2, vThis
      code.u2(self);
      code.u2(0x13 | (3 << 8)); // const/16 v3, index
      code.u2(index);
      code.u2(0x13 | (6 << 8)); // const/16 v6, count
      code.u2(parameters.length);
      code.u2(0x23 | (4 << 8) | (6 << 12)); // new-array v4, v6
      code.u2(typeIndex("[Ljava/lang/Object;"));
      int register = self + 1;
      for (int i = 0; i < parameters.length; i++) {
        final Class<?> parameter = parameters[i];
        if (parameter.isPrimitive()) {
          code.u2(0x77 | ((wide(parameter) ? 2 : 1) << 8)); // invoke-static/range valueOf
          code.u2(methodIndex(methodList, descriptor(boxed(parameter)), "valueOf", "(" + descriptor(parameter) + ")" + descriptor(boxed(parameter))));
          code.u2(register);
          code.u2(0x0c | (5 << 8)); // move-result-object v5
        } else {
          code.u2(0x08 | (5 << 8)); // move-object/from16 v5
          code.u2(register);
        }
        code.u2(0x13 | (6 << 8)); // const/16 v6, i
        code.u2(i);
        code.u2(0x4d | (5 << 8)); // aput-object v5, v4, v6
        code.u2(4 | (6 << 8));
        register += wide(parameter) ? 2 : 1;
      }
      code.u2(0x77 | (5 << 8)); // invoke-static/range {v0..v4}, dispatch
      code.u2(methodIndex(methodList, DISPATCH_OWNER, "dispatch", DISPATCH_PROTO));
      code.u2(0);
      final Class<?> result = method.getReturnType();
      if (result == void.class) {
        code.u2(0x0e);
      } else {
        code.u2(0x0c | (5 << 8)); // move-result-object v5
        if (result.isPrimitive()) {
          code.u2(0x1f | (5 << 8)); // check-cast v5, boxed
          code.u2(typeIndex(descriptor(boxed(result))));
          code.u2(0x6e | (1 << 12)); // invoke-virtual {v5}, xxxValue
          code.u2(methodIndex(methodList, descriptor(boxed(result)), result.getName() + "Value", "()" + descriptor(result)));
          code.u2(5);
          code.u2((wide(result) ? 0x0b : 0x0a) | (5 << 8)); // move-result(-wide) v5
          code.u2((wide(result) ? 0x10 : 0x0f) | (5 << 8)); // return(-wide) v5
        } else {
          code.u2(0x1f | (5 << 8)); // check-cast v5, result
          code.u2(typeIndex(descriptor(result)));
          code.u2(0x11 | (5 << 8)); // return-object v5
        }
      }
      out.u4(code.size() / 2);
      out.bytes(code.toByteArray());
    }
  }

  private static final class Buffer extends ByteArrayOutputStream {
    void u1(int value) {
      write(value);
    }

    void u2(int value) {
      write(value);
      write(value >> 8);
    }

    void u4(int value) {
      u2(value);
      u2(value >>> 16);
    }

    void uleb(int value) {
      do {
        int b = value & 0x7f;
        value >>>= 7;
        write(value != 0 ? b | 0x80 : b);
      } while (value != 0);
    }

    void bytes(byte[] value) {
      write(value, 0, value.length);
    }

    void align(int to) {
      while (size() % to != 0) write(0);
    }
  }
}
