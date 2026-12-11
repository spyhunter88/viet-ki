# CLAUDE.md

Orientation for agents working in this repo. `docs/README.md` covers layout and
builds; this file only carries things that are expensive to rediscover.

## Do not "simplify" these without re-measuring

**`windows/src/injector.cpp` and `injectMode()` in `windows/src/hook.cpp`.**
Read `docs/WINDOWS_INPUT_QUIRKS.md` first — always, including when the change
looks like a one-line tidy-up.

How a deletion must be expressed to another process is a property of the *target
control*, and it is not derivable from our own source. Three shapes in there look
redundant and are not; each replaced a simpler form that shipped and was silently
broken:

- Chord keys (`pushChordKey`) carry real scan codes and `KEYEVENTF_EXTENDEDKEY`.
  Sending a bare `VK_SHIFT` + `VK_LEFT` pair selects **nothing at all** in the
  Chromium omnibox — measured by harness. The bare pair does select on another
  machine, so "it selects fine here" is not grounds to revert. Note the reported
  `oô` bug did **not** come through this path at all (quirks §5.1); do not use
  that bug's absence as evidence about the chord either way.
- The Chromium address bar uses `InjectMode::DismissAutocomplete` (Delete first,
  then plain Backspace), not selection-replace. Chrome keeps its inline
  suggestion *inside* the field as selected text after the caret, so a bare
  Backspace eats the suggestion instead of the character.
- The address-bar path is deliberately **not** gated on
  `config.autocompleteProcesses`. UIA has already confirmed the focused control
  is the omnibox; a second, hand-editable list only adds a way for the fix to die
  silently, which is exactly what an empty `[Autocomplete]` section did.

If you believe one of these is wrong, re-run the experiment described in
`docs/WINDOWS_INPUT_QUIRKS.md` §Reproducing and put the new numbers in that file.
Do not revert on the grounds that the code looks over-specified.

## Spell check and the vowel-less buffer

`isSyllableViable()` in `core/src/syllable.cpp` deliberately does **not** judge a
buffer that has no nucleus yet. That is what makes `MĐ`, `HĐND`, `đc`, `đk`
typeable with spell check on. It is safe because `dd→đ` is the only transform
that can fire before a vowel exists. Foreign words are still caught the moment
their first vowel arrives (`string` locks at `stri`, `address` at `ad`).

Covered by `tests/engine_tests.cpp` — run the suite before touching it.

## Conventions

- One shared C++17 engine in `core/`, thin OS shells in `windows/`, `macos/`,
  `linux/`. Logic that can live in `core/` does, so it stays unit-testable on a
  machine that cannot compile the other shells.
- Comments explain *why*, and cite the measurement or guide section behind a
  non-obvious choice. Match the surrounding density.
- Version lives in `project(VietKi VERSION ...)` in `CMakeLists.txt`, with four
  copies elsewhere; the list is in the comment right above that line. Bump all
  five together and add a `CHANGELOG.md` entry.
- Tests: `cmake --build build --config Release` then `build/Release/vietki_tests.exe`.
