---
title: Calling GNOME APIs on Linux
description: Use GTK, libadwaita, GLib, GIO, GStreamer and WebKit from TypeScript through one/linux/*.
---

The GNOME libraries on Linux are importable from `one/linux/<Namespace>`, such as `one/linux/Gio`, `one/linux/Gtk` and `one/linux/Adw`. The bindings are generated from the libraries' GObject Introspection data, so they cover every introspectable class, function, enumeration and constant, with parameter names, nullability and documentation. Calls go to the libraries installed on the user's machine.

```tsx fileName=app/index.linux.tsx
import { File } from 'one/linux/Gio'
import { get_user_name } from 'one/linux/GLib'

const [, contents] = File.new_for_path('/etc/os-release').load_contents(null)
console.log(get_user_name(), new TextDecoder().decode(contents))
```

Included namespaces: Adw, Gtk, Gdk, Gsk, Graphene, Pango, PangoCairo, HarfBuzz, cairo, GdkPixbuf, GLib, GObject, Gio, GioUnix, GLibUnix, GModule, WebKit, JavaScriptCore, Soup, Gst, GstBase, GstApp, GstVideo, GstAudio, GstPbutils and freetype2.

## Values

Names follow the C library without its prefix: `Gtk.Button.new_with_label` for `gtk_button_new_with_label`. Create objects with their constructor functions (`Button.new()`); `new` is not supported. Numbers, booleans and strings become JavaScript values, byte arrays become `Uint8Array`, other arrays and lists become JavaScript arrays, and a hash table becomes an object. Objects are handles whose methods you call directly, and `instanceof` checks a handle against a class or interface. The same GNOME object always returns the same handle.

A function with output parameters returns an array of its result followed by the outputs, as `load_contents` does above. An error the library reports throws a JavaScript `Error` with the GLib error's `domain` and `code`.

Properties read and write as fields in snake case: `button.label = 'Save'`, `settings.gtk_theme_name`.

## Signals and callbacks

`connect` takes a signal name and a function, and returns an id for `disconnect`. The function receives the object first, and its return value goes back to the signal, so returning `true` from `close-request` keeps a window open.

```tsx
import { SimpleAction } from 'one/linux/Gio'

const action = SimpleAction.new('refresh', null)
const id = action.connect('activate', (self) => console.log(self.get_name()))
action.activate(null)
action.disconnect(id)
```

Pass a function where a parameter takes a callback, including the completion of an `_async` method:

```tsx
file.query_info_async('standard::*', FileQueryInfoFlags.NONE, PRIORITY_DEFAULT, null, (source, result) => {
  const info = file.query_info_finish(result)
})
```

Callbacks run on the main thread, where your JavaScript runs.

## D-Bus handlers

Pass functions to `DBusConnection.register_object` or `register_object_with_closures2` to answer calls and read or write properties. Pass `null` for a handler you don't use. This example assumes the interface declares a `Ping` method with no output.

```ts
const id = connection.register_object(
  '/dev/example',
  face,
  (_bus, _sender, _path, _iface, method, _args, invocation) => {
    if (method === 'Ping') invocation.return_value(null)
    else invocation.return_dbus_error('dev.example.UnknownMethod', method)
  },
  null,
  null,
)

// when the service stops
connection.unregister_object(id)
```

Reply exactly once, either immediately or after asynchronous work. Catch errors and call `return_dbus_error` so the caller gets a reply. A property getter returns a `GLib.Variant` or `null` on failure. A setter returns `true` on success. Both run synchronously.

`bus_own_name`, `bus_watch_name` and their `_on_connection` variants also accept functions. The connection can be `null` in a name-lost or name-vanished handler after a disconnect.

## Availability

Classes and functions resolve when you first use them, so a member your user's libraries lack throws only when you reach it, and `Gst.init(null)` can run before you use GStreamer types. Enumerations and constants come from the generated bindings; ask the library for its running version, such as `Gtk.get_minor_version()`. Keep `one/linux/*` imports in `.linux.tsx` files so other platforms never load them.
