# Fields that change together check

Run `tests/fields-that-change-together/run.sh` with Bun installed.

It commits real inputs over a core that counts its layouts. As the native core does, it lays the page out for each state set outside a transaction, and once for all of those set within one:

- 80 text fields whose placeholders come or go in one commit cost one layout, and each matches `:placeholder-shown` only while it is empty;
- 80 checkboxes checked in one commit cost one layout before any of them is configured, so each is configured from the style `:checked` gives it;
- a field that changes alone, a commit within a commit, a field released on the way and a commit that throws leave every live field in its own state.

It cannot measure what a layout costs. Fill a form of 80 fields on a device for that.
