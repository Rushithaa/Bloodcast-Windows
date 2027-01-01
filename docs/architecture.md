# Architecture

## Files

The Blood code is in `src`, the code that talks to each system in `native`, and the tests of `src/NAME` in `tests/unit/NAME`.

| Folder | Holds |
|---|---|
| `src/app` | Starting, the event loop, the system below, and the user's own files |
| `src/search` | The search: what is in it, in which order, and how it looks |
| `src/answers` | What is worked out from the typed words |
| `src/views` | The lists and views that open inside the search |
| `src/commands` | The user's commands, scripts and snippets, and what the system does |
| `src/settings` | Settings, its editor, and the setup |
| `src/drawing` | Glass, icons and letters |
| `native/mac`, `native/linux` | What `src` asks of each system. What both share is beside them |
| `extensions` | A package of its own: `kit`, what every extension needs, and `recipe`, the small program beside Bloodcast that follows [recipes](recipes.md) |
| `languages` | A file for each translation |
| `scripts` | Building, packing, installing, and writing the generated files |

### src/app

| File | Holds |
|---|---|
| `main.blood` | The search window, and how Bloodcast starts and ends |
| `main_turn.blood` | One turn of the main loop, in its parts |
| `actions.blood` | Carrying out actions, the clipboard, the shortcut |
| `platform.blood` | Which system this is, and the words that differ |
| `updates.blood` | Asking GitHub for the latest version, and telling of a newer one |
| `links.blood` | `bloodcast://` links, and the same words after `bloodcast` in a terminal on Linux |
| `kept_copies.blood` | Copies that outlive Bloodcast, for those who want that: when they are read, written and deleted |
| `rest.blood` | Starting anew without a window once hidden for a minute, to give memory back |
| `files.blood` | Reading and writing the user's own folder without ever losing a file |
| `outside.blood` | Noticing files in it that an editor, a backup or another computer changed while Bloodcast runs |
| `prefs.blood` | `settings.txt` and hotkey parsing |
| `tongue.blood` | The user’s language: finding the translation of a text where it is shown |
| `native.blood`, `native/mac/bloodcast_mac.m` | Glass, menus, right clicks, opening, running commands, pasting, clipboard marks, login item, screen lock |
| `native/mac/front.m` | Which app is meant: the one in front, or the one behind Bloodcast or behind a message of macOS; and which one a copy is from |
| `hand.blood`, `native/mac/drag.m` | Moving the window with the pointer, and dragging something out of it into another app |
| `guides.blood`, `native/mac/guides.m` | The guides, see [below](#guides). In no download |
| `lookups.blood` | Asking, turn by turn, whether what was looked for in the background is there |
| `selfcheck.blood`, `selfcheck_views.blood`, `selfcheck_more.blood`, `selfcheck_bar.blood`, `selfcheck_apps.blood`, `selfcheck_trash.blood`, `selfcheck_filter.blood`, `selfcheck_ending.blood`, `selfcheck_extension.blood`, `selfcheck_account.blood`, `selfcheck_abilities.blood`, `selfcheck_handing.blood`, `selfcheck_events.blood`, `selfcheck_sounds.blood`, `selfcheck_looks.blood`, `selfcheck_market.blood`, `selfcheck_setup.blood`, `selfcheck_way.blood`, `selfcheck_align.blood` | The live self-check. The last one fails when words stand beside the lines of the [guides](#guides). New steps go into `selfcheck_more.blood` |

### src/search

| File | Holds |
|---|---|
| `palette.blood` | `State`, `Msg` and the pure `update` function |
| `layout.blood` | The sizes that hold in every view, where the rows are, and scrolling |
| `choosing.blood` | What happens when a result is chosen, before anything is carried out |
| `row_actions.blood`, `row_menu.blood` | What can be done with a result, and in which words; the menu that lists it, and the questions |
| `modes.blood` | The views of the palette: what they are called, and how Tab goes through them |
| `results.blood` | What matches a query, in which order |
| `called.blood` | How well a name fits, and the other names of a thing |
| `handing.blood` | “Use In”: what of a row can be handed on, who can take it, and the way back through the steps |
| `view.blood` | Drawing the palette: the window, the field, the open menu and the footer |
| `view_rows.blood` | Drawing its rows and tiles, the light under the selected one, and the sheet beside a list |
| `shape.blood` | The search as a bar, and how it unfolds to the window |
| `own_pages.blood` | Single settings of Bloodcast in the search, and what a question such as “how do I change the shortcut” is after |
| `drop.blood` | The list of the views that comes out of the bar |
| `bubbles.blood` | The views as bubbles beside the bar, and how they melt into it |
| `menus.blood` | The rows of the menus macOS draws |
| `sources.blood` | Commands and snippets, and what the system has to open |
| `sources_mac.blood`, `sources_linux.blood` | Apps, settings panes and system actions of each |
| `pasted.blood` | What is typed or pasted into the search field, and how much of a long text is used |
| `far_apps.blood`, `native/mac/found_apps.inc` | Apps outside the folders for apps, as Spotlight knows them |
| `places.blood`, `native/mac/places.m` | The single settings that macOS lists for each of its pages |
| `order.blood` | The order of favorites and pinned copies, and what is hidden from the search |
| `bindings.blood` | Aliases, and global shortcuts for what the search finds |
| `past.blood` | The searches before, which Up brings back |
| `filter.blood` | Narrowing the search or a view to one kind: the button in the field and its menu |
| `ending.blood` | What the empty search field says, and the rest of the selected name behind what is typed |
| `held.blood` | Which number runs which result, while ⌘ or Ctrl is held |
| `vacant.blood` | What a view says while it has nothing to show: something is still to come, there is nothing, or it failed |
| `trial.blood` | Looks to try out, off unless `settings.txt` names them: `trial = letters, place, last, columns` |
| `learned.blood` | Words that found the wrong thing, and what they meant. Off unless `settings.txt` says `trial = learned` |
| `habits.blood` | Learned ranking and favorites |
| `search.blood` | Fuzzy matching |
| `phrases.blood` | Small sentences such as `quit safari` or `volume 30` |
| `states.blood` | What is to be on or off, such as `wifi off` |
| `pinyin.blood` | Chinese names by how they are read |
| `romaji.blood` | Japanese names by how they are read |

### src/answers

| File | Holds |
|---|---|
| `meaning.blood` | What a word means, from the entries of macOS or WordNet |
| `recast.blood` | Paste As: other letters, lines, JSON, encodings and colours |
| `made.blood` | What is made up on request: passwords, identifiers, random numbers, dice and coins |
| `units.blood` | Converting units, and which part of the calculator answers a query |
| `unit_list.blood`, `unit_sums.blood` | The units with their names; reckoning with amounts: `3 m x 4 m x 20 cm`, `12 m2 / 3 m` |
| `numbers.blood` | Numbers as countries write them: `1.500`, `1'200` |
| `kitchen.blood` | Cups of flour and the like in grams |
| `calc.blood`, `tips.blood`, `bases.blood` | Arithmetic; percentages, tips and bills; hex, binary and the like |
| `drawing_scales.blood` | Lengths on a drawing and in reality, and angles in degrees |
| `mixed.blood` | Mixed numbers: `3 1/2` and `3½` |
| `paper.blood`, `ratios.blood` | Sheets of paper and pixels at the resolution of a print; the shape of a picture and how steep a slope is |
| `money_sums.blood` | Sums of amounts whose currency is a code or a word |
| `dates.blood`, `day_words.blood`, `moments.blood`, `clock_words.blood`, `weeks.blood`, `day_counts.blood`, `ages.blood`, `easter.blood`, `feasts.blood`, `zones.blood`, `zone_words.blood`, `zone_rules.blood` | Days and times; reading a day; the moments that a timer can mean; the time of day in words; weeks by their number; how many days, weeks and Mondays there are; ages; both Easters; holidays by the moon; time zones; places and hours in more words; their rules, which `scripts/make-zones.py` writes |
| `currency.blood`, `money_words.blood` | Currencies: reading a question, getting the rates once a day, keeping them; the words of amounts and exchanges |
| `words.blood` | Reading a question word by word, for these |
| `chinese.blood`, `romanian.blood` | Questions typed in Chinese or Romanian, turned into the English ones that these answer |
| `romanian_words.blood` | The Romanian words for all of it, each behind its English |
| `romanian_times.blood`, `romanian_days.blood`, `romanian_sums.blood`, `romanian_doing.blood` | How Romanian says timers and alarms; days and places; sums, units and money; what to do and to find |
| `spoken.blood`, `spoken_times.blood`, `spoken_sums.blood` | Questions typed in German, French and Spanish: the sentences of a language and what stands in their gaps; numbers, times and days; sums, units and money |
| `german.blood`, `french.blood`, `spanish.blood` | The words and sentences of each, behind the English ones. Another language is another such file |
| `wording.blood` | Texts turned into others while they are typed: `uppercase hello` |
| `digits.blood` | Sums and dates typed with the digits of other keyboards |
| `seasons.blood` | When the seasons begin |
| `machine.blood` | What it tells about this computer: address, battery, storage, memory |
| `sites.blood` | Searching one website: `youtube cats` |

### src/views

| File | Holds |
|---|---|
| `windows.blood` | Where each window command puts a window, and the list of open windows |
| `grid.blood` | The views with tiles instead of rows: how many to a line, and how large |
| `apps.blood` | All Apps: every app as a large icon, the favorites first |
| `clips.blood` | Clipboard history |
| `saved_copies.blood` | Copies as text, for the next Bloodcast |
| `loads.blood` | What of the results can be dragged, and as what |
| `bookmarks.blood` | Reading the bookmark files of web browsers, Firefox's packed ones too |
| `events.blood`, `native/mac/events.m`, `native/linux/events.c` | Upcoming Events and "next event": reading the calendar, once it is allowed |
| `projects.blood` | What the code editors on this computer had open last, from their own files |
| `examples.blood` | What You Can Type: the examples, and which ones this computer can do |
| `filing.blood` | Renaming, moving and copying files |
| `trash.blood` | What can go to the Trash and what is asked about first. Finder moves the apps |
| `notes.blood` | Quick Notes: what asks for one, its file, and the boxes in it |
| `processes.blood` | What runs, grouped by app, with what each takes, and stopping it |
| `sounds.blood`, `native/mac/system.m`, `native/linux/sounds.c` | Sound Output and Sound Input: the sound devices, and choosing one |
| `look.blood` | Files and screenshots: what is asked for, what came back, the grid |
| `asked_kind.blood` | Words that ask for a kind of file: `kind:pdf`, `folder taxes` |
| `peek.blood` | The large look at a file, for a system without Quick Look |
| `walk.blood` | Going through folders by typing a path |
| `emoji.blood`, `emoji_data.blood` | Emoji and symbols: the grid, the search, skin tones, and the list that `scripts/fetch-emoji.py` writes |
| `menusearch.blood`, `native/mac/menusearch.m` | The menus of the app in front: reading them, finding an item, choosing it |
| `changelog.blood`, `logpage.blood` | What’s New: the notes from GitHub or the app, taken apart into plain lines; the view that lays them out and shows them |
| `timers.blood`, `alarm_words.blood`, `repeats.blood`, `watch.blood` | Timers: reading a question, what its words leave open, their rows, ringing, handing them over; alarms that come again; the stopwatch |

### src/commands

| File | Holds |
|---|---|
| `system.blood`, `system_linux.blood` | Volume, media keys and all apps at once; what does the rest on each Linux desktop |
| `placeholders.blood` | What `{date}` and the like stand for, and filling them in |
| `asking.blood` | The questions that a snippet, link or command asks before it is used |
| `ssh.blood` | The servers named in `~/.ssh/config` |
| `shell.blood`, `printed.blood` | Commands typed after a `>`; what a command prints, line by line, while it runs |
| `apple.blood` | Shortcuts of the Shortcuts app on a Mac: listing and running them |
| `scripts.blood` | The user's scripts: the comments at their top, asking, running them |
| `extensions.blood` | Extensions: what they say of themselves, what they print, and their rows. How they talk with Bloodcast: [extensions.md](extensions.md) |
| `account.blood`, `sign_in.blood` | An account of an extension: what `about.txt` says of it, what a service is sent and answers, and the way through the browser |
| `wants.blood` | What an extension wanted on its way: tokens are renewed and a request is made again |
| `altered.blood` | Pictures that an extension looks at or has copied smaller or of another kind |
| `lines.blood` | Extensions that speak with a device or a service that is no website: with whom, and what is told and heard |
| `series.blood` | Several things after one Return, in their order, until one fails |
| `uploads.blood` | Files that an extension sends, which ones it may, and how one is chosen |
| `refusals.blood` | Why a site refuses and the headers that were named, without anything secret |
| `permits.blood` | An address that the user typed, and a device with a certificate of its own: each is asked about once |
| `further.blood` | The next page of a list, put behind what is there |
| `openers.blood` | The app or browser that the user chose for a link |
| `long.blood` | A question for a long text, on a sheet with the lines of the editor |
| `every.blood` | What an extension does by itself, once the user turned that on. An update that would do more of it is asked about |
| `arriving.blood` | An extension that is being installed: the ring that closes, then a check mark |
| `bounds.blood` | What an extension may have, which site each secret belongs to, and what an update may keep |
| `extension_setup.blood` | Filling in what an extension needs to know, and asking it again after an update |
| `extension_views.blood` | What stays on screen between two answers of an extension |
| `market.blood` | The marketplace list and the programs it offers |
| `saving.blood` | Files that go into a folder that the user chose, and what a tool in the lock may read |
| `used.blood` | How often an extension used what it may use, and what it was refused. Counted in memory, written while Bloodcast rests |
| `offered.blood` | The extensions from the marketplace’s list that are offered where a search finds little |
| `extension_reading.blood` | Reads those that are installed, a few at every turn once the first picture is there |
| `talk.blood` | What an extension is told, what it wants first, what it may have, and when it is asked again |
| `imports.blood` | Importing snippets, quicklinks, notes and commands: reading a file, and what becomes of each entry |
| `import_page.blood` | The preview of an import in Settings, and the rows that start one or an export |
| `undo.blood` | Writing an import, and undoing it |
| `locked.blood` | Opening a file that is locked with a passphrase, and locking one |
| `backups.blood` | Files that hold the whole setup of another launcher |
| `exports.blood` | Files that another launcher can import |

### src/settings

| File | Holds |
|---|---|
| `settings.blood` | The settings window's state, its update function and its text for the Mac |
| `settings_pages.blood` | What each page holds |
| `trail.blood` | The way from the search through Settings to What’s New, one step back, and the list of it |
| `stage.blood` | The page Appearance, and what is in the pictures |
| `changes.blood` | The one way in which a setting changes, how a change is taken back, and `settings.txt` edited by hand |
| `settings_window.blood` | Opening that window on both systems, and hearing what was done in it |
| `settings_linux.blood`, `settings_view.blood` | That window on Linux, where Bloodcast draws it itself |
| `editor.blood`, `editor_view.blood` | Editing a text file in Settings on Linux, and how that looks |
| `opening.blood` | What the opening types into the search, the first time |
| `setup.blood`, `setup_view.blood` | The three steps that follow it, and how they look |

### src/drawing

| File | Holds |
|---|---|
| `type.blood`, `native/type.inc`, `native/mac/type.m` | The letters: what there are words for, what each looks like, and handing the system’s font to Blood and AppKit |
| `art.blood`, `native/mac/sign.inc`, `native/mac/file_icons.inc` | Which icons a frame needs, and keeping them ready; drawing our own signs, and having macOS make those of files ahead |
| `fit.blood` | Words that have to fit into a room or beside larger ones |
| `glass.blood` | The glass and the controls on Linux, which has none of its own |
| `ring.blood` | The ring that says that something is on its way, and becomes a check mark |
| `letters.blood` | The letters of a field, and marking them with the pointer |
| `turn.blood` | Turning the window round for a language written from right to left |

### native and tests

| File | Holds |
|---|---|
| `native/mac/windows.m`, `native/mac/system.m` | Windows of other apps, through Accessibility; volume, media keys, hiding and quitting |
| `native/linux/gpu.c` and its `_letters`, `_glass` | Drawing a frame on Linux with OpenGL ES; its letters; its glass. `gpu_parts.h` says what they share |
| `native/linux/text.c`, `native/linux/text_order.c` | Fonts, and the letters drawn with them; what kind of letter each one is, and the order of a line with words that run from right to left |
| `native/linux/x11.c` and its `_keyboard`, `_displays` | Our windows and the pointer on X11; the keyboard there; which display a window is on. `x11.h` says what they share |
| `native/linux/wayland.c`, `native/linux/wayland_server.c` | Our windows, the keys and the pointer on Wayland; the connection to the desktop and its displays. `wayland.h` says what they share |
| `native/linux/windows.c` and its `_x11`, `_ipc`, `_kwin`, `_wlr` | The same on X11, on Sway, i3 and Hyprland, on KDE, and on labwc, Wayfire and the like |
| `native/mac/files_mac.m`, `native/mac/file_kinds.inc` | Spotlight, the text in screenshots, copied images, thumbnails, Quick Look; what kind of file something is |
| `native/mac/own_list.inc` | The names of all files without Spotlight: listed side by side, kept in a file, and only folders that changed are read again |
| `native/links.inc`, `native/mac/own_links.inc` | Which links to folders that list goes into, as when Documents was moved to another disk, and for Linux too |
| `native/mac/own_inside.inc`, `native/inside.inc` | Words inside files without Spotlight. A second Bloodcast reads PDFs and documents, and what they say is kept in a file; Linux shares the second |
| `native/names.inc` | How well a name fits what was typed, whatever its accents and signs, for that list and for Linux |
| `native/mac/clipboard.m`, `native/mac/selected.m` | What was copied, and the text or files selected in another app. On Linux no file manager tells its files |
| `native/mac/facts.m` | What a file is, which apps open it, and whether its disk answers |
| `native/mac/fetch.m`, `native/linux/fetch.c` | Requests to the web, each with a limit. On Linux a short-lived process reads the request from a private file and sends back the body and HTTP status |
| `native/mac/talk.m` | The lock that the program of an extension runs in, and what is done for it: the web, tools, AppleScript |
| `native/signin.h`, `native/mac/signin.m`, `native/linux/signin.c` | Hears one answer of the browser on 127.0.0.1, with the right `state`, and says nothing to anyone else |
| `native/sent.h`, `native/mac/upload.m` | Files on their way to a site, read piece by piece and never through a link |
| `native/converse.h` | A line to a device or a service that stays open between two sentences: TCP, UDP, WebSocket, and with the system’s libcurl TLS |
| `native/new_file.h` | A file that is always a new one, whole or not at all |
| `native/altered.h`, `native/mac/altered.m`, `native/linux/altered.c` | What a picture says about itself, and a changed copy of it, always as a new file |
| `native/wallpaper.h`, `native/mac/wallpaper.m`, `native/linux/wallpaper.c` | A picture of an extension on the desktop. On a Mac also the text that is very large across the screen, on Linux `say.c` shows it |
| `native/charset.h` | Which letters a site writes with, when that is not UTF-8 |
| `native/linux/talk.c`, `native/linux/launch.c` | An extension's answers in the order it asked, files in `kept/` and command line tools. A request for AppleScript fails on Linux |
| `native/linux/locked.c` | The files an extension may open, the system calls it may make and the one program it may start |
| `native/linux/copied_look.inc` | How a copied text looks, kept beside it. On a Mac `clipboard.m` does that |
| `native/kept_copies.h`, `native/sealed.h` | The file with kept copies, and its encryption (ChaCha20-Poly1305) |
| `native/mac/kept_copies.m`, `native/linux/kept_copies.c` | Its key in the keychain or the keyring. On a Mac the system's `security` tool gets it, or macOS would ask for the password after each update |
| `native/mac/kept_copy.m`, `native/kept_picture.inc` | A picture that an extension keeps, on the clipboard |
| `native/mac/kept.m` | The finished icons and names of apps from before, in a file; having those that are missing made by a second Bloodcast that ends then |
| `native/mac/emoji.m` | Drawing emoji, and which ones this macOS has |
| `native/mac/settings_mac.m`, `native/mac/settings_page.m` | The settings window, in AppKit; what stands on its pages |
| `native/mac/settings_flow.m` | How the search turns into that window, and back |
| `native/mac/settings_way.inc` | Holding the arrow for Back in it, which lists the way |
| `native/mac/settings_parts.m`, `native/mac/settings_editor.m` | Its buttons, fields and menus; its editor. `settings.h` says what they share |
| `native/mac/stage.m`, `native/mac/mark.m` | The pictures in Settings, and the choices side by side; the bolt in About |
| `native/mac/films.m` | The videos in What’s New |
| `native/mac/look.m` | The look the user chose in System Settings: color, icons and glass, and the tiles in Settings that have the color |
| `native/mac/allow.m`, `native/mac/allow_scene.m`, `native/mac/allow_place.h` | The guide that floats at System Settings while you allow something; its moving pictures; where it goes and which step it shows |
| `native/mac/rest.m`, `native/mac/menus.m` | Bloodcast without a window, and handing over to the one started anew; the icon and the rows in the menu bar |
| `native/mac/one.m` | One Bloodcast at a time: a newer one, or one from Applications, takes the place of the one that runs |
| `native/mac/switches.m` | The switches of macOS in the setup |
| `native/mac/glass.m` | The glass of the search: its controls, the edge where rows fade, its size as a bar or a window, and the list and the bubbles that melt into a bar |
| `native/mac/liquid.m` | The glass of the search and of Settings: its shade, and how it bends and swings |
| `native/liquid.inc` | The numbers of that shade, bend and swing, the same on both systems |
| `native/linux/glass.c`, `native/linux/liquid.c` | How each kind of glass looks on Linux; how that of a window swings |
| `native/mac/photograph.m` | Pictures of Bloodcast’s own windows, for the self-check |
| `tests/unit`, `tests/native`, `tests/ui` | Tests of each file above, of the native code and of the whole app |

`native.blood` lists everything Bloodcast asks of the system. `native/mac` answers it on a Mac, and
`native/linux` on Linux, for X11 and Wayland. Shared code never says "Mac": where words differ it uses `s.os.pick`.

On Linux, Bloodcast opens the extension, `kept/` and `run` without following links. It asks the kernel which Landlock
rules it knows. A folder grant that includes `secrets/` or lies inside it is left out in full. Landlock can grant a tree
but cannot take part of it back. Name a narrower folder when the extension needs one.

Before `run` starts, the child sets `no_new_privs`, applies Landlock and limits its system calls with seccomp. Bloodcast
allows the first `execveat` on the open program and closes the listener. No further launch can go through. If the lock
is unavailable the child reports it and exits. The tools Bloodcast runs for an extension have the user's rights.
`tests/native/talk_linux.c` checks the conversation on a Mac. After a Linux build, `tests/native/locked.sh` runs
`naughty.c` in a temporary home and checks what happens when Landlock is missing too.

Another app, a disk or a server may never answer. So whatever asks one does that beside the main thread and gives up after a
while, and an answer that comes late is thrown away: `ask.inc` does that for Accessibility. What was chosen meanwhile waits in
`next_action` in `actions.blood`, or in `go_on_arranging` in `windows.blood` for the windows of other apps.

`update` has no side effects. It records what should happen in `State`, and the loop in `main_turn.blood`
has it done. That is what makes nearly everything testable without a window.

The window is layered, bottom to top: panel `NSGlassEffectView`, dark scrim, the Metal view with the
rows, one `NSGlassEffectView` for each control and the open menu, then Blood's overlay Metal view with
their labels. That order lets rows slide under real glass. The panel is clear glass: the
scrim is solid behind the upper rows and thins out over the last 200 points, the same as in Settings. The rows run
down to the edge, or to the controls while there are any (`foot_h`). They fade
along one rounded edge that follows the window's (`sync_fade`).

The selection follows the pointer, so no row has a hover colour. What acts on a row sits on that row, and
everything around the controls swallows clicks, so that a near miss opens nothing.

Colour alphas in `view.blood` look tiny because Blood blends in linear light. Judge them on screen, not
by their numbers.

## Guides

One system of lines holds in every view, and `layout.blood` and `view.blood` name them: `EDGE`, `INSET`, `ROW_PAD`, `TITLE_X`.
The guides show whether it does. They measure what is drawn: letters by their font, pictures by their pixels. Quiet lines join what
stands at one place. What only nearly does is loud, with the distance in points.

```sh
scripts/guides.sh                # every state of the self-check and every page of Settings, without a window
scripts/guides.sh de ar light    # the same in German, in Arabic and in the light look
scripts/guides.sh app            # an app that has them: dist/guides/Bloodcast.app
```

The first two leave pictures and `list.txt` in `dist/guides`, the worst first. In the app, Control and Option with G turn them on
and off, with 1 to 6 the layers (starts, ends, middles, baselines, gaps, containers), with N go through the near misses one by one,
and with A show all again. What the pointer is on says its name, place and size.

What is meant to be so stands with its reason in `native/mac/guides_meant.inc`. The script builds them in a copy of the source. Any
other build has nothing of them, and `GUIDES` in `guides.blood` stays `false`.

## Releasing

Raise `version` in `package.blood`, add that version to `CHANGELOG.md`, and start
`.github/workflows/release.yml` on `main`. It tests, builds and runs the app on macOS and Linux, records which
commit each download came from, and drafts a release. Nothing is public until you publish the draft.
It stops when `README.md` or the guide shows an older look, and leaves new pictures to put into `docs/`, made by
`scripts/make-pictures.sh`. Before you publish, add the videos that `CHANGELOG.md` links to, each also as `.webm` for Linux and
with its first frame as `.jpg`. They live only on GitHub, and What’s New gets them from there.
Another run makes a new draft, which needs them again. The
[Homebrew tap](https://github.com/ChloeVPin/homebrew-tap) follows within about an hour.

Now and then, run `scripts/make-zones.py` on a system with current time zone data: countries change their rules.

Actions are pinned to commits, and Blood to a checksum in `scripts/get-blood.sh`.

## Icons

Interface icons come from [iconmcp.com](https://iconmcp.com) and are bundled in `native/icons.inc`. To
use another one, add its name to `scripts/fetch-icons.py` and run it. `folder`, `image`, `book` and `smile` are our own.

`native/mac/sign.inc` and `native/mac/file_icons.inc` make every icon at its exact pixel size, and `art.blood` uploads it as an
image. Keep icons on whole points: on a 1x display anything else blurs. Don't use Blood's `v.icon`; it
scales app icons from 64 pixels in one rough step.

`native/mac/sharp.m` makes an app's icon a whole number of pixels wide, or it has a gray line around it. `soften` in `art.blood`
then darkens its half-covered pixels, on Linux too, because the glass would show them twice too bright.

What came out of that is kept in `~/Library/Caches/io.github.chloevpin.bloodcast/icons.kept`, so that neither a start nor a search
waits for macOS to draw an icon. After a change to how icons look nothing has to be deleted: another build begins the file anew.

The app icon is `assets/Bloodcast.icon`, an Icon Composer document. After changing it, run
`scripts/make-icon.sh`, which needs [Macbuild](https://github.com/ChloeVPin/Macbuild) but not an installed
Xcode. The results are kept in `assets`, so building the app needs neither.
