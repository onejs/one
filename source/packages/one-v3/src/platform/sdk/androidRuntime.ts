import type { Activity } from 'one/android/android.app'

interface JavaBridge {
  type<T>(name: string): T
  activity(): Activity | null
  extend<T>(type: unknown, methods: object, names: string[], args: unknown[]): T
}

function bridge(): JavaBridge {
  const java: JavaBridge | undefined = Reflect.get(globalThis, '__oneJava')
  if (!java) throw new Error('one/android-runtime runs only in an Android app')
  return java
}

// the generated one/android/<package> modules name each class by its binary name
export function javaClass<T>(name: string): T {
  return bridge().type<T>(name)
}

export function activity(): Activity {
  const current = bridge().activity()
  if (!current) throw new Error('the Android activity has not started')
  return current
}

// a Java subclass whose methods of the same names run the given functions; this
// is the Java object, and the arguments after methods go to the superclass constructor
export function extend<T extends object>(
  type: { prototype: T },
  methods: Partial<T> & ThisType<T>,
  ...args: unknown[]
): T {
  const names = Object.keys(methods).filter(
    (name) => typeof Reflect.get(methods, name) === 'function',
  )
  return bridge().extend<T>(type, methods, names, args)
}
