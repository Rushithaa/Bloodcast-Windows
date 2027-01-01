# Contributing

Bug reports and pull requests are welcome, one change for each. For a new feature, please open an issue first. Leave out
lines that credit a tool, in the commits too.

## While working

`make verify` runs the checks, the tests and the palette without opening a window, so you can keep typing
elsewhere. `make test-ui` runs the palette alone. Its pictures go to `dist/`. `make test-mac` checks the native code on a Mac,
with what it needs made up.

Settings, Quick Look, the menus and the glass need real windows: `make test-native` runs the live
self-check below.

To take pictures of the palette, start it so that it stays open when you click elsewhere. Esc and the
shortcut still close it. Quit Bloodcast first:

```sh
open --env BLOODCAST_PINNED=1 dist/Bloodcast.app
```

## Before you send a change

```sh
blood pkg fetch
blood check
blood lint --dead
python3 scripts/sizes.py
blood test
./scripts/make-app.sh
mkdir -p /tmp/bc && BLOODCAST_VERIFY_DIR=/tmp/bc dist/Bloodcast.app/Contents/MacOS/bloodcast
```

The last line is the live self-check. It opens the real windows, posts its own key, click, wheel, hotkey
and focus events, prints PASS or FAIL for each, and exits 1 when one fails or it is cut short. It works on
made-up data: it opens none of your apps, runs none of your commands, never goes online, and leaves your
files, clipboard and shortcut alone. Don't type during the half minute it takes.
The files ending in `-window.png` show the windows with their glass.

On Linux, `.github/workflows/portable.yml` names what the build needs, and `./scripts/make-linux.sh` takes the place of
`make-app.sh`. The self-check runs without windows there: put `BLOODCAST_HEADLESS=1` and `BLOODCAST_VERIFY_DIR`
as above before it.

`blood lint --dead` also names what nothing uses any more, and `sizes.py` what has grown too long: a file may have 1000
lines and a function 120. The few that are longer are in `scripts/sizes.txt` and may only shrink.

New behaviour needs a test. Those of `src/answers/calc.blood` are in `tests/unit/answers/calc_tests.blood`, and so on. `tests/native` checks the
native code for a Mac, and `tests/ui` runs the whole app. Anything that ends a session or destroys data must ask first, with Cancel
selected.

## Translations

Every language is a file in `languages/`, which any editor for `.po` files opens. Most of the texts were translated by a
computer. Correct what reads wrong, and take the word `fuzzy` away from each text you checked. The notes in the file say
where a text stands, and `python3 scripts/texts.py check de` finds what is missing or too much.

## Clean-room rule

Do not copy code, text or assets from other launchers into Bloodcast.

How the code fits together, and how to add an icon, is in [the architecture notes](docs/architecture.md).
