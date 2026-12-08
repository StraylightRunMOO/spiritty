# OFFWORLD / Charade showcase

An original fictional archive interface inspired by Blade Runner. The records
are synthetic, not canonical film data, and no film images, logos, audio,
scripts, or biometric data are bundled.

## Browser modes

- `playground.html?mode=demo` (default): OFFWORLD.
- `playground.html?mode=shell`: ordinary Alpine shell (Zsh in Dream).
- `playground.html?mode=lab`: previous interactive laboratory.
- `mode=components`, `motion`, `dashboard`, `layout`, `editor`, `counter`:
  original specimens. Unknown values fall back to OFFWORLD.

Switching modes replaces the PTY, not the Linux VM, and updates the URL with
history.replaceState. Restart uses the current mode. No arbitrary executable
or shell command comes from the query string. State in the OFFWORLD process
survives tab switching, not process replacement or VM restart.

## Application

The source is [tools/guest/charade_offworld.c](../tools/guest/charade_offworld.c).
It is a downstream consumer of the pinned Charade headers, uses the compact
screen and message-driven runtime, and requires a 100x40 terminal. It exercises
all fourteen documented components (cursor via the focused editors).
The current implementation repaints the back canvas at each update and uses
Charade's retained ANSI presenter; fine-grained scene invalidation is future
optimization. The guest does not negotiate CHARADE-X.

Tab or click the terminal tab strip to change workspace. Operations uses
Left/Right for pagination, Up/Down for selection, Enter for a linked dossier.
Registry uses a fuzzy search field, arrow selection and Enter to toggle
search focus. Case notes are editable in memory; Ctrl-S changes the review
status, not filesystem contents. Archive opens synthetic documents with Enter.
Telemetry is scrollable, with R resetting the replay timer. Ctrl-Q or Escape
returns to the shell. No network or actual filesystem browsing is needed.

## Test

With a checkout of Charade at the pin in build_playground.sh:

```sh
cc -std=c11 -pedantic -Wall -Wextra -Werror -O1 -g \
  -fsanitize=address,undefined -D_POSIX_C_SOURCE=200809L \
  -I/path/to/charade/include tools/guest/charade_offworld.c -lm -o offworld
./offworld --self-test
./offworld
```

The headless test paints each workspace and exercises model transitions.
The browser test opens the demo deep link, changes pages, filters records,
edits notes, opens a document, scrolls logs, switches to the shell and verifies
a direct shell deep link on a new boot. It captures real ESCapade output for
all five workspaces. Native strict builds and browser tests gate promotion.
This branch is separate from the initial Pages consolidation.
