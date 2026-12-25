# System buttons check

Run `bun install` in `source/`, then `tests/system-buttons/run.sh`.

On a phone a `<button>` the page leaves unstyled is the system's own, and any other is the page's. Only the core can tell them apart, once it has the element's style. The check asks what a phone's host hears of a button element:

- its node alone, on iOS and on Android alike, so the host asks the core and makes a native control of it only while the system draws it;
- no native container, which would keep the element, its content and every box around it mounted however far out of sight.

It cannot see what is mounted. Show a list of 1,000 rows with a styled button in each on a device for that.
