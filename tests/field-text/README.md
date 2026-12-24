# Field text check

Run `tests/field-text/run.sh` with Bun installed.

The core keeps the text of each field, and answers every command with the field as it then stands. The check runs real commits of a text field over a core that answers so and counts what is asked of it:

- a commit that changes a field's text asks the core twice, and one that leaves it asks once;
- a text comes back unit for unit whatever its length, unmatched surrogates and those at the edge of a buffer included;
- the selection's revision moves with the text alone, through a change of the field's type too.

It cannot measure what a commit costs. Type into a textarea of some thousand characters on a device for that.
