---
title: Calling Android APIs
description: Use any public class in the Android SDK from TypeScript through one/android/*.
---

Every public class in the Android SDK is importable from `one/android/<java package>`. The bindings are generated from the SDK platform's sources, so they cover the whole public API, including `java.*` and `javax.*`, with parameter names, nullability and the API level each member arrived in. Nested classes use `Outer_Inner` names.

```tsx fileName=app/index.android.tsx
import { Toast } from 'one/android/android.widget'
import { Build_VERSION } from 'one/android/android.os'
import { activity } from 'one/android-runtime'

if (Build_VERSION.SDK_INT >= 33) {
  Toast.makeText(activity(), 'Saved', Toast.LENGTH_SHORT).show()
}
```

`activity()` returns the running `Activity`, which is also the `Context` most APIs take.

## Values

Calls are synchronous and run on the main thread, where your JavaScript runs. Java numbers, booleans and strings become JavaScript values, and so does a `CharSequence` a method declares as its result. Arrays become JavaScript arrays. Every other object is a handle whose methods and fields you use directly, and `instanceof` checks a handle against a class.

When a method has overloads, the call picks the one whose parameters fit the arguments you pass: a whole number matches `int` before `long` or `double`, and a string matches `String` or `CharSequence`.

A Java exception throws a JavaScript `Error` with the exception's class and message.

## Interfaces and callbacks

Pass a function where a parameter takes an interface with one method, or an object with the methods you implement:

```tsx
import { Handler, Looper } from 'one/android/android.os'

new Handler(Looper.getMainLooper()).postDelayed(() => console.log('later'), 500)

button.setOnClickListener({
  onClick(view) {
    view.setAlpha(0.5)
  },
})
```

A callback that Android calls from another thread runs on the main thread. If it returns a value, the calling thread waits for it.

## Subclassing Java classes

Many Android callbacks are abstract classes rather than interfaces. Create a subclass with `extend` from `one/android-runtime`, passing the methods to override and then any constructor arguments:

```tsx
import { extend } from 'one/android-runtime'
import { CountDownTimer } from 'one/android/android.os'
import { WebViewClient } from 'one/android/android.webkit'

extend(CountDownTimer, {
  onTick(left: number) { console.log(left) },
  onFinish() { console.log('done') },
}, 3000, 1000).start()

webView.setWebViewClient(
  extend(WebViewClient, {
    onPageFinished(view, url) {
      console.log('loaded', url, view.getTitle())
    },
  }),
)
```

Each function overrides the Java methods with its name, and methods you leave out keep the superclass's behavior. Inside a method, `this` is the Java object. A function overrides every Java overload of its name, so an overloaded method's function takes each overload's arguments. The subclass is built when the app runs, so it needs no build step.

## Availability

Each member's TypeScript declaration notes the API level it arrived in. Check `Build_VERSION.SDK_INT` before calling a member newer than your app's minimum. Importing a package never fails on an older device; a class resolves when you first use it. Your app still needs the permissions an API requires, declared under `native.app` in `one.config.ts`.

Keep `one/android/*` imports in `.android.tsx` files so other platforms never load them.
