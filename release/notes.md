## What's changed

### Features

- Link a package's Kotlin modules only when the app imports it #1394
- Fire the web's onPaste on native Input and TextArea on macOS and Android #1385

### Fixes

- Run the enabled command handler and repeat a held chord on web
- Log caught HTTP 500 dev server errors to stderr
- Run "use background" functions on native workers on macOS #1396
- Hold the system launch background for apps without a storyboard
- Ship WebKit's SDK bindings in the prebuilt iOS and macOS runtimes #1393
- Type portable clipboardData so React DOM props still accept it
- Dispatch native paste as a bubbling ClipboardEvent
- Keep a pasted Android file's own name

### Performance

- Register sheet insets outside the dialog lifecycle
- Include pending store readers in default renders

### Docs

- Point agents at native components for native-looking apps

**Full changelog**: https://github.com/onejs/one/compare/v3.6.0...v3.7.0
