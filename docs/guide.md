# Guide

## Keys

| Key | Does |
|---|---|
| Option+Space | Show or hide, from any app |
| Return | Open, run or paste the selected item |
| Cmd+Return | The next most useful thing: show an app in Finder, copy without pasting |
| Cmd+1 to Cmd+9 | Run that result. Hold Cmd for a moment to see which is which |
| Page Up, Page Down | A page up or down. Cmd+Up and Cmd+Down go to the first and the last result |
| Up, right after opening | What you searched for before, and again for the one before that. It is never written to disk |
| Right, at the end of what you typed | Take the rest of the name, which stands there in gray. Among tiles, go to the next one |
| Cmd+K | What else you can do with the item. Type to pick a line of the menu |
| Cmd+U | Use the selected item in something else: a command, an extension, a link. Shift+Tab goes back |
| Cmd+F | Add to or remove from favorites, or pin a copy |
| Cmd+Option+Up, Down | Move a favorite or a pinned copy up or down among the others. On Linux, Ctrl+Shift+Up and Down |
| Tab, Shift+Tab | Search, Clipboard History, Files, Screenshots, Snippets, Emoji & Symbols, or the rows of an open menu |
| Cmd+P | Narrow what you found, the clipboard history, the files or the emoji to one kind, sort the running processes, or choose the version in What’s New |
| Cmd+. | Stop the command whose output you see. Press it again to force it |
| Cmd+Y | Quick Look at a file or a screenshot |
| Esc | One step back: the menu, the text, the question, the view, then hide |
| Cmd+, | Settings |
| Cmd+R, Cmd+Q | Reload your files, or quit |

On Linux, Cmd is Ctrl, Option is Alt and Return is Enter. More about it is [below](#on-linux).

With a mouse, the highlight follows the pointer. Click to open. The button at the end of the row, or a right click on a row or a tile, opens the same menu as Cmd+K. Drag any empty place to move Bloodcast. It opens there from then on, and a double click on an empty place puts it back.

Back in Settings and in What’s New leads to where you came from. Hold the arrow, or right-click it, to go straight to any place on the way.

On a Mac, drag a file, an app or a copy out of the list into another app, a folder or the Dock. It is copied or linked, never moved. Esc lets go of it.

## What you can type

Bloodcast shows examples itself: type `?`, or `help timer` for those about something. Return tries the selected one, and Esc goes back to the list.

- **An app name.** Favorites and what you use most come first. A dot marks what is running.
  Hide from Search in Cmd+K leaves out what you never want to see, until you choose Show Again in Settings, Search.
- **An alias.** A short name of your own, such as `dc` for Discord. It puts that result first.
- **A sum.** `1,000 x 3`, `100 + 10%`, `100 eur + 19%`, `sqrt(81)`, `atan(0.05) in degrees`, `255 in hex`, `XIV to number`. Start with `=` when it could be something else, as in `=24/7`.
- **A conversion.** `500 km to mi`, `5'11" in cm`, `3 1/2 in to cm`, `100 c to f`, `100 Mbps to MB/s`. An amount alone, such as `10 km` or `72 f`, is shown in the unit that others use for it. Amounts can be reckoned with: `3.5 m * 2`, `10 cm + 5%`, and `3.5 m x 4.2 m` for an area. `3.5 m at 1:50` is its length on a drawing, and `7 cm at 1:50 to real` the way back.
- **A size or a shape.** `a4 size` and `letter size` for paper, `210 mm in px at 300 dpi` for a print, `1920x1080 to 1280` and `16:9 of 1920` for a picture, `slope 1:20` for a ramp.
- **A currency.** `100 usd to eur`, `$20 + 15% in pounds`, once you turn it on in Settings, Search. `100 usd in` lists what you can convert to. The rates are for information: a bank or a card uses its own.
- **A date or a time.** `days until march 3`, `3 weeks from today`, `9am to 5:30pm`, `week 12 2027`, `orthodox easter`, `time in tokyo`, `3pm london in new york`.
- **A bill.** `20% tip on $45`, `$120 split 4 ways`, `15% off $80`. `119 incl 19%` and `119 - 19% vat` take out the tax that is in a price. `remove 19% from 119` can mean that or a discount, so you get both, and each says which it is.
- **What a word means.** `define ad hoc` or `serendipity meaning`. It comes from the dictionaries you turned on in the Dictionary app, or on Linux from WordNet, once `wordnet` is installed. Return copies a meaning.
- **Something made up.** `new password`, `password 32`, `pin 4`, `uuid`, `random 1-100`, `flip a coin`, `2d6`. Make Another in Cmd+K tries again.
- **An address.** `example.com` or `localhost:3000`, to open it.
- **A path.** `~/` lists your home folder, and `~/Documents/ta` what begins with those letters in Documents. Tab goes into the selected folder, Shift+Tab back out, and Return opens it. Type the dot to see hidden files: `~/.`.
- **A color.** `#ff8800`, `rgb(255, 136, 0)` or `hsl(32, 100%, 50%)`, written another way. Add `to hsl` for the one you want.
- **A timer.** `timer 10m`, `timer 25 min tea`, `10 minute timer`, `remind me in 20 minutes to call`. The time left stands on top of the search, where Return stops it, after asking, and Cmd+K adds minutes or starts it over. A sound and a message tell when it is up. If that was while the search was closed, the next opening says so as well. A running timer keeps the computer from falling asleep by itself. One of more than a day, such as `timer 30 hours`, becomes an alarm.
- **An alarm or a reminder.** `alarm 7am`, `remind me to call mom at 5pm`, `remind me friday to pay rent`, `remind me on march 3 at noon to renew`. A day without a time means 9 in the morning. It comes again with `every day`, `weekdays`, `weekends` or `every monday and friday`: `alarm 7:30 weekdays`. Stopping it ends all of them. One that is more than a day away lets the computer sleep. Bloodcast has to run for it to ring: alarms and timers stay when it quits, and it tells what it missed when it starts again.
- **The stopwatch.** `stopwatch` starts it. It stands on top of the search then, where Return pauses it or lets it go on, and Cmd+K copies its time or takes it off. Give it a [shortcut](#aliases-and-shortcuts), and that does the same as Return from any app.
- **One website.** `youtube cats`, `wiki ada lovelace`, `translate good morning to german`.
- **A text to turn into another.** `uppercase hello`, `base64 hello`, `hello world in snake case`, `lorem ipsum 3`.
- **A window command,** such as `left half` or its initials, `lh`.
- **Speakers and microphones.** Sound Output and Sound Input list what is connected, and Return switches. `use airpods`, `sound output airpods` and `airpods microphone` do it from the search. On Linux this needs PipeWire or PulseAudio.
- **A system action or a settings pane.** Volume, media keys, Wi-Fi, lock, sleep, dark mode, Hide All Other Apps, Empty Trash, restart and more. `wifi off`, `dark mode on` and `unmute` do just that, whatever it was before. The ones that could cost you work ask first. Pick Color copies a color from anywhere on the screen. Keep Awake keeps the computer and its display on until you choose Stop Keeping Awake or quit Bloodcast, or for as long as you say: `keep awake for 45 min`, `keep awake until 6pm`.
- **A shortcut** from the Shortcuts app on a Mac. Return runs it, and Cmd+Return opens it there.
- **A command,** after a `>`. See [Commands](#commands).
- **A note.** `note buy milk` keeps it, and `add bread to shopping` goes on with the note that begins with that word. See [Quick Notes](#quick-notes).
- **A server.** `ssh` lists those from your `~/.ssh/config`, and Return connects to one in the terminal.
- **A file name,** from two letters on. `latest downloads` lists the newest ones in Downloads.
- **Anything else.** Search the web for it, in your browser, or look a word up in Dictionary.

## Commands

Type `>` and a command, such as `> git status`, and press Return. It runs in `zsh` from your home folder, on Linux in your own shell, and what it prints appears line by line. Type to find a line, press Return to copy it, or Cmd+Return to copy all of them.

- **Stop it** with Cmd+., which does what Ctrl+C does in a terminal. If it doesn't listen, press Cmd+. again.
- **Leave it running** with Esc, or hide Bloodcast. It stands on top of the search until you look at it again, and Bloodcast tells you when it is done.
- **Change it** with Esc, which brings back what you typed.
- **The ones you ran before** appear below a `>`. Tab puts the selected one into the search. Like the clipboard history, they are never written to disk, and Cmd+K forgets one at once.
- **Run in Terminal** with Cmd+Return. A command that asks for something, such as a password, needs that.
- **Save as Command** in Cmd+K keeps it under a name.

## Extensions

Type `marketplace` to look through the [extensions](https://github.com/ChloeVPin/Bloodcast-extensions) there are, and Cmd+P for one kind of them. Return installs the selected one. If it wants to use something, such as a website or a folder, you see what before it comes. Then its commands are in the search like everything else.

- **What it may do** and what it really did is at the end of its Settings in Cmd+K, or under Permissions if it has none. It reaches nothing else.
- **Keys and passwords** for a service go into its Settings, also in Cmd+K. The extension never sees them.
- **A newer version** stands on top of the marketplace. If it wants more than the one you have, you are asked again.
- **Remove** in Cmd+K, in the marketplace, puts it into the Trash with its files, settings and keys.

To make your own, see [Extensions](extensions.md) and [Recipes](recipes.md).

### Using one thing in another

Cmd+U, or Use In in the menu, lists what can take the selected text, link, color, amount or file: extensions, your links and commands with a question, snippets, and what Bloodcast does itself, such as other letter case. Those that fit come first, then the ones you used last. What wants something else is left out, and what does not say what it wants is found by typing. Return opens it with the value filled in, and what comes out can be used in the next one. Shift+Tab goes back, one step at a time. Passwords and other secrets cannot be handed on, and an extension gets only this one value.

## Settings

Press Cmd+, or click Settings. Changes apply at once, and Cmd+Z takes the last one back. If you edit `settings.txt` while Settings is open, it follows. Reset in Settings, About brings the defaults back after a question, and leaves your files, shortcuts and language alone.

On a Mac, small pictures show what a choice does: how the search looks, which copies are kept, and where files are found.

<img src="settings.png" alt="The Clipboard page of the settings window" width="480">

If you have more than one keyboard layout on a Mac, General can switch to a Latin one, or to one you choose, whenever the search opens. Yours comes back when it closes, unless you changed the layout yourself in between. If the one you chose is no longer there, nothing is switched.

## Your language

Bloodcast speaks the language of your computer. Settings, General has the others. A computer translated them, and [you can correct them](../CONTRIBUTING.md#translations).

Questions can always be typed in English. In German, French, Spanish and Romanian you can ask in your own words as well, with or without accents, also when Bloodcast is in English and yours is another language of your computer:

- **German:** `Wecker um halb acht`, `Erinnere mich morgen um 9 an Mama`, `100 Euro in Dollar`, `WLAN aus`
- **French:** `Rappelle-moi demain à 9h d'appeler maman`, `Combien de jours avant Noël`, `Quelle heure est-il à Tokyo`
- **Spanish:** `Temporizador hora y media`, `Cuántos días faltan para Navidad`, `20% de 350`, `Apaga el wifi`

In Chinese the common ones work too:

- **Timers and reminders:** `倒计时10分钟`, `闹钟7点`, `下午5点提醒我开会`
- **Amounts:** `10公里等于多少英里`, `100美元换成人民币`, `200的15%`, `80打八折`
- **Dates and times:** `距离圣诞节还有几天`, `100天后是几号`, `东京现在几点`
- **Translations:** `把早上好翻译成日语`

A `元` without a country is the money of the language that is on. With Simplified Chinese, `¥` is the yuan and not the yen. Emoji have their Chinese names, so `熊猫` finds the panda.

## Aliases and shortcuts

In Settings, Shortcuts, find an app, a command, a view, a snippet, a settings pane, a system action or one of Apple's shortcuts. Then click Record and press the keys, or type an alias in the field that comes out beside it. To take a shortcut away, click it and press Delete.

For an arrow key, hold Command, Option or Control (Super, Alt or Ctrl on Linux). For example, `ctrl+shift+cmd+left` moves the window left when assigned to Left Half.

A shortcut works from any app and does what Return does. A view opens in Bloodcast, and the same keys hide it again. Actions you can't undo still ask first. You can have 31 shortcuts besides the one for Bloodcast.

The search shows both on the results that have them.

## Links

Links open Bloodcast from another app, a note or a script:

- `bloodcast://clipboard`, and in the same way `files`, `screenshots`, `snippets`, `emoji`, `apps`, `windows`, `menus`, `bookmarks`, `events`, `projects`, `processes`, `sound-output`, `sound-input`, `notes`, `examples`, `downloads`, `settings` and `new` for What’s New
- `bloodcast://search?text=10+km+to+mi` types something into the search. It works for the others too, such as `bloodcast://emoji?text=heart`

A link only shows something. It never runs, opens or changes anything by itself, and it can't fill in a command after `>`. In a terminal, use `open bloodcast://clipboard` on a Mac, and `bloodcast open clipboard` or `bloodcast search 10 km to mi` on Linux.

## Windows

These move the window you came from. Give the ones you use a shortcut in Settings, Shortcuts, and they work without opening Bloodcast.

- **Halves, thirds, fourths and quarters.** On an upright display, thirds and fourths lie on top of each other.
- **Left, Right and Center Half** go on to a third, two thirds and back to a half when you repeat them.
- **Maximize, Almost Maximize, Center, Make Larger, Make Smaller,** or only the full height or width.
- **Next Display and Previous Display.** A window that fills half of one display fills half of the other.
- **Restore** puts it back where it was before the first of these.
- **Toggle Full Screen and Minimize.**

Open Windows lists the open windows, minimized ones last. On a Mac these are the ones on the desktop you are on, because macOS does not tell of others. Type part of a title or an app, then press Return to go there.

macOS wants the same permission for this as for [pasting](#pasting-into-other-apps), and Bloodcast asks for it the first time. On Linux, your desktop decides what works, and Bloodcast leaves out the rest. GNOME on Wayland lets no app move the windows of others.

## Search bar

On a Mac, the search can open as a bar and unfold when you type. Choose how in Settings, Appearance, under Open as. A small picture there plays each choice.

- **Bar with List** has your views behind the magnifying glass at its start. Click it, and they run down out of the bar. The magnifying glass becomes an X that closes them again.
- **Bar with Bubbles** has the ones you choose beside it, in the order in which you turn them on. Click a bubble for its view. When you type, the bubbles melt into the bar.

Drag the bar anywhere on the screen. Esc folds it again, and closes it once it is folded.

## Menu bar

The bolt in the menu bar opens Bloodcast, a view or Settings. It can also pause the clipboard history, and is dimmed while it does. Resume in Settings, Clipboard ends the pause too. Hide it in Settings, General.

## All Apps

Type `all apps`, or choose it from the sign at the start of the search field. Your favorites stand first, then every app by its name. Type to find one. Cmd+F keeps an app at the top, and Cmd+K has what else you can do with it.

On a Mac, Cmd+K also moves an app to the Trash, after a question. An open app is asked to quit first, and stays if it doesn’t. Finder does the moving, so it may ask for your password, and Put Back in the Trash brings the app back. Its settings and files stay where they are. Apps that come with macOS are left alone.

## Clipboard History

The last 60 copies, with a preview and the app each came from. Type the name of an app to see what was copied there, or `safari bread` for what of it is about bread. Text is pasted the way it looked where you copied it, with its links, lists and bold words, and Cmd+K has Paste as Plain Text. Images count too, and so do texts over 100 KB, up to 16 MB together, but a new image may be 64 MB. So do files copied in the Finder or another file manager. Of those only the place is remembered: one that was moved or deleted since can’t be pasted. In Settings you can turn it off, leave out images or some apps, or have it forget each copy after an hour, 8 hours, a day or a week.

Cmd+F pins a copy, up to 40. Pinned ones stay on top and don't expire. All of them go when Bloodcast quits, unless you choose otherwise: with Keep after quitting in Settings, Clipboard, your pinned copies or all of them are there again after a restart. To keep a copy for good, choose Save as Snippet, Save as Note or Save as Link in Cmd+K. Turning the history off in Settings forgets every copy, and asks first when some are pinned.

Paste As in Cmd+K turns a copy or a snippet into something else first: `UPPERCASE`, `Title Case`, `snake_case`, sorted lines, everything on one line, indented JSON, URL-encoded, Base64, or a color as RGB or HSL. The copy itself stays as it is. Copy Text in Image reads the text in a copied image, line by line.

<img src="clipboard.png" alt="Clipboard history with a preview" width="480">

## Files and screenshots

Files finds what Spotlight knows, by name. `kind:pdf` or `kind:folder` narrows it to one kind, here and in the search. To find files by the words in them, press Cmd+P and choose Inside Files, or press Return when no name matches. The ones changed last come first. On Linux this reads plain texts of up to 1 MB as you search, PDFs when Poppler is installed, and e-books and office documents when unzip is. Choose where to look in Settings, Files, and add folders whose files should never show, such as the one with your code. Screenshots shows those taken with macOS, and finds them by name, by day such as `yesterday`, or by the text in them. The first time, macOS needs about a minute to get ready for that.

On a Mac, Settings, Files, Find files with Bloodcast works without Spotlight. Bloodcast then keeps a list of the names in your folders, only on this Mac, and looks at what changed when you search. macOS asks once for each folder it guards, such as Documents. Hidden folders, `node_modules` and what is inside apps are left out.

Inside Files then reads plain texts of up to 1 MB as you search, the newest first. PDFs, e-books and documents of Word, Excel, PowerPoint and OpenDocument are read once, and their words are kept in a private file on this Mac. The first search takes longer for that. Pages, Numbers, Keynote and scanned PDFs are not read. Going back to Spotlight deletes the list and the words.

Return opens a file, and pastes or copies a screenshot. Cmd+K has the rest, such as Open With, Rename, Copy Text in Image and Move to Trash. For a folder, Look Inside lists what is in it.

Move to and Copy to ask for a folder: type its name, or a path with Tab to go in and Shift+Tab to go back out. Nothing is ever written over, and the search shows the file where it is then.

## Emoji & Symbols

Type a name, a meaning or a face such as `:)`: `tada` finds 🎉, `lol` finds 😂 and `not equal` finds ≠. Return pastes. What you used last stands first, and Cmd+F keeps one at the very top. Cmd+K sets the skin tone and copies the name or the Unicode number.

## Quick Notes

Type `note` and what to remember, or search for Quick Notes and type there. The view lists what you wrote, the newest first, and finds every word in it. Return opens a note in your text editor, and Cmd+Return copies it. Cmd+K has Add to It, which goes on with a list as a list, and Tick Off for lines that begin with `- [ ]`. A copy becomes a note with Save as Note.

Each note is a text file in `~/.bloodcast/notes/`. To keep them in a folder that syncs, put a link to it there.

## Menu Items

Search for Menu Items, or give it a shortcut in Settings, Shortcuts. It lists what you can choose now in the menus of the app in front, with the shortcut of each. Return chooses it. Words from the menus count too: `file pdf` finds Export as PDF. It needs the permission below.

## Upcoming events

Turn them on in Settings, Search, and macOS asks once whether Bloodcast may read your calendar. Then search for Upcoming Events, or give it a shortcut. It shows today and the six days after, and finds an event by its name, place or day. `next event` tells how long it is until the next one. Return opens it in Calendar, and Cmd+Return joins its call. Bloodcast reads your calendar when you look, never changes it and keeps nothing. On Linux this works on GNOME, with the calendars it shows in its clock.

## Bookmarks

Search for Bookmarks, or give it a shortcut. It finds those of Chrome, Edge, Brave, Vivaldi, Opera, Chromium, Firefox and Zen by name, site or folder. Return opens one in your default browser. Bloodcast reads them when the view opens and keeps none. Firefox and Zen save theirs once a day, so new ones come later. Safari's need access to your whole disk, which Bloodcast doesn't ask for.

## Recent Projects

Search for Recent Projects, or type `project` and a name. It lists what you last had open in VS Code and the editors made from it, such as Cursor, Windsurf and VSCodium, and in those of JetBrains and Android Studio, when they are installed. Projects on a server that you reach with SSH are there too. Return opens one in the editor that had it last. Cmd+K opens it in the terminal, and one on this computer also with another app, or looks inside. Bloodcast reads them when the view opens and keeps none.

## Running Processes

Search for Running Processes, or type `kill`. It lists your own apps and programs with the memory they take and how busy they keep the processor, the helpers of an app in one row. Cmd+P sorts by either, or shows only those that listen on a port. Type `port 3000` in the search to see what holds that one, and to stop it. Return quits an app or stops a program, after asking. Two with the same name are told apart by their process ID. Cmd+K has Force Quit, the process ID and the path. What the system needs to keep you logged in is left out.

## Pasting into other apps

macOS needs your permission, which also covers window commands and media keys. Turn on "Paste into other apps" in Settings, General: System Settings opens on the right page, a small guide floats below it and shows each step, and the switch turns on by itself once you have allowed it. Without it, Return and a snippet's shortcut copy instead.

- **macOS 27.3 and later:** on the System & App Protection Override page, click +, choose Bloodcast under Recently Requested, and allow every app or only the ones you pick. For those, choose Always.
- **Before that:** turn on Bloodcast under Accessibility.

Bloodcast is signed ad hoc, so macOS forgets this after each update and you have to allow it again. The search offers that as Turn On Pasting. To avoid that, set `BLOODCAST_SIGN_ID` to a signing identity before building.

## On Linux

- **The shortcut** is Alt+Space. On a desktop that lets no app have shortcuts, add one in its settings that runs `bloodcast toggle`.
- **Pasting, window commands and the list of windows** work as far as your desktop allows. Settings says what is missing, and what your desktop can't do is left out of the search.
- **Ctrl+Y** shows a file in Bloodcast itself.
- **Your files** are in `~/.config/bloodcast/`.
- **The text in screenshots** is read when Tesseract is installed, and kept in `~/.cache/bloodcast/screenshots.tsv`.
- **The icon** is in the system tray. GNOME needs the AppIndicator extension for it.
- **The search turns into Settings** on X11, Sway and KDE Plasma. Elsewhere one fades into the other.
- **The videos** in What’s New play when GStreamer and its good plugins are installed. Otherwise you see a picture, and a click opens the video in your browser.

## On Windows

- **The shortcut** is Alt+Space, which opens a window's menu in other apps. Choose another one in Settings if you miss that.
- **Your files** are in `%APPDATA%\Bloodcast`.
- **Commands** run in Windows PowerShell, also the `shell` lines in `commands.tsv`. A value you typed or copied is always passed as text, never as a part of the command.
- **Scripts** can be `.ps1`, `.bat`, `.cmd`, `.py`, `.js`, `.rb`, `.pl`, `.php`, `.lua` and `.sh`, as long as what runs them is installed and found by its name. Batch files can't ask for anything.
- **Who can read your files** is up to your user folder: Windows gives others no access to it unless you do.

## Your files

Everything is in `~/.bloodcast/`, created on first run. Type `New Note`, `New Snippet`, `New Link` or `New Script` in the search to add one. To change one, choose Edit in Cmd+K. Move to Trash is there too, and asks first for a note or a snippet. Edit in Settings, Search opens `commands.tsv` right there: Cmd+S saves it, and a line with a mistake turns red. An edit in another app, or a file that is synced or put back from a backup, counts from the next opening on, and at once with Cmd+R. An extension that you edit needs Cmd+R. A file or line that Bloodcast can't read is named in Settings, Search, and never written over.

| File | Holds |
|---|---|
| `settings.txt` | What the settings window shows, one `name = value` per line. Your comments stay |
| `commands.tsv` | One `name<TAB>kind<TAB>value` per line. `kind` is `url`, `shell` or `app` |
| `bindings.tsv` | Your aliases and shortcuts, one `target<TAB>alias<TAB>shortcut` per line. Made by your first change in Settings |
| `snippets/` | One `.md` or `.txt` file per snippet, also in folders |
| `notes/` | The same for your [quick notes](#quick-notes) |
| `scripts/` | Your [scripts](#scripts), also in folders |
| `rates.tsv` | Exchange rates, while Convert currencies is on |
| `import-undo.json` | What your imports changed, so that you can undo them |
| `favorites.txt`, `hidden.txt`, `habits.tsv`, `timers.txt` | Written by Bloodcast. To start fresh, quit it and delete them |

A `url` that contains `{query}` asks what to put there. Find it by its name or alias and press Return, then type. The first five are also offered for whatever you type in the search:

```
Wikipedia	url	https://en.wikipedia.org/w/index.php?search={query}
```

A `shell` line runs in `zsh` from your home folder. The row shows the command before you run it, and Bloodcast tells you if it failed. It doesn't get Bloodcast's macOS permissions: a script that needs any asks for its own.

After `shell`, write `show` to see what the command prints, `copy` to copy that, or `tell` for a message with its last line. After any kind, `confirm` asks before it goes on:

```
Free disk space	shell show	df -h /
Commit hash	shell copy	git -C ~/Code/app rev-parse HEAD
Stop containers	shell confirm	docker stop {argument name="container"}
```

In `bindings.tsv`, either the alias or the shortcut can be empty. The name after `cmd:` is the one in `commands.tsv`:

```
app:/Applications/Discord.app	dc	
cmd:GitHub	gh	ctrl+option+g
view:clipboard	cb	cmd+shift+v
```

## Scripts

Every script in `scripts/` is in the search, in whatever language it is. Copy yours there, or link their folder, as in `ln -s ~/my-scripts ~/.bloodcast/scripts/mine`. Comments at the top say what a script is called and how it runs:

```
#!/bin/bash
# @bloodcast.title Look Up a Word
# @bloodcast.mode compact
# @bloodcast.argument1 { "type": "text", "placeholder": "Word" }
```

| Comment | Says |
|---|---|
| `title`, `packageName`, `description` | What it is found by. Without a title, the name of its file |
| `mode` | `fullOutput` shows what it prints. `compact` and `silent` tell the last line in a message. `inline` shows it in the row of the script, until Bloodcast has been closed for a while. With an argument it is a message too |
| `icon` | An emoji, or the path of an image |
| `argument1` to `argument3` | What to ask for: `text`, or a `dropdown` with its `data`. Also `optional` and `percentEncoded` |
| `needsConfirmation` | `true` asks before it runs |
| `currentDirectoryPath` | The folder it runs in, otherwise its own |

`refreshTime` and icons from the web do nothing, and what you type for a `password` can be seen.

## Placeholders

Snippets and `commands.tsv` can hold these. Bloodcast fills them in when you use the text:

| Placeholder | Becomes |
|---|---|
| `{date}`, `{time}`, `{datetime}`, `{day}` | Now, the way your system writes it |
| `{clipboard}`, `{clipboard offset=1}` | The last text you copied, or the one before it |
| `{selection}` | The text that is selected in the app you came from |
| `{argument name="to"}`, `{query}` | What you type when Bloodcast asks |
| `{cursor}` | Nothing. The cursor goes there after pasting |
| `{snippet name="Signature"}` | Another snippet |
| `{uuid}` | A new random identifier |

- **Dates** take `offset="+1d -2h"` with `m`, `h`, `d`, `w`, `M` or `y`, `format="yyyy-MM-dd"` and `locale="fr-FR"`.
- **Arguments** take `default="you"`, and `options="kind, short"` for a list to choose from. The same name is asked once.
- **Changes** follow a `|`, as in `{clipboard | trim | uppercase}`: `uppercase`, `lowercase`, `trim`, `percent-encode`, `json-stringify` or `raw`.

In a link, values are percent-encoded unless you add `raw`. In a command they are passed as text and never run. Copies marked as secret are not filled in. Write `\{date}` to paste `{date}` itself.

## Importing and exporting

In the launcher you used before, export your setup, snippets or quicklinks. Then click Import in Settings, Search and choose the file. A `.rayconfig` file asks for the passphrase you gave it. The file is only read, and the other launcher keeps everything. Nothing changes until you click Import in the preview.

- **Snippets** become files in `snippets/`. A keyword becomes an alias, which finds the snippet but doesn't expand while you type. [Placeholders](#placeholders) work, except `{calculator}` and `{browser-tab}`.
- **Quicklinks** become lines in `commands.tsv`. Links that need a placeholder Bloodcast doesn't have, and files that run something, such as `.command`, are left out. The preview says why.
- **Notes** become files in your notes folder, and **commands for the shell** become files in [`scripts/`](#scripts). Each command stays out until you turn it on.
- **Settings, shortcuts and copies** are not brought over, and neither are extensions.
- **Names you already use** keep what you have, unless you choose the imported one or both. Importing the same file again adds nothing.

Undo in the same place takes back the last import, then the one before it. What you changed since stays, and what the import had replaced comes back beside it as `NAME before import`. Until then, `import-undo.json` holds it.

To go back, click Export. A new folder in Downloads gets your snippets and quicklinks as `.json` and as `.rayconfig`, and `Read Me.txt` says which one to choose where. Your notes and scripts are ordinary files already.

On Linux, one kind of backup can't be opened. Import it on a Mac, then export it there.

## Updates

When a newer version is out, a pill at the bottom left of the palette says so. Click it, or type `update`, for the releases page. What’s New, in the search or in Settings, About, tells what changed in this version and the ones before. Type to find a change, press Tab for the next part, Return to play the film you see and Cmd+P for another version. Bloodcast never downloads or installs anything by itself.

- **On a Mac,** quit Bloodcast, replace the copy in Applications and open it. With Homebrew, run `brew upgrade --cask chloevpin/tap/bloodcast`, which quits it, then open it again. macOS blocks each new version until you [allow it](../README.md#macos), and forgets that Bloodcast may paste: choose Turn On Pasting, which the search then offers.
- **On Linux,** run the [install command](../README.md#linux) again.

## Removing Bloodcast

Turn off Open at login in Settings, General first, and choose Nothing for Keep after quitting in Settings, Clipboard, which deletes the key for your copies. Then quit Bloodcast.

- **On a Mac,** move it from Applications to the Trash. With Homebrew, run `brew uninstall --cask bloodcast`. With `--zap` it deletes your snippets, notes and settings too.
- **On Linux,** run `bloodcast --give-back`, so that your desktop has its own shortcut back, then `sudo apt remove bloodcast` or `sudo dnf remove bloodcast`. With the `.tar.gz`, `./install.sh --remove` does both.

Your snippets, notes and settings stay in `~/.bloodcast/`, on Linux in `~/.config/bloodcast/`. Delete that folder if you don't want them any more. What Bloodcast can make again is in `~/Library/Caches/io.github.chloevpin.bloodcast/` and `~/Library/Caches/Bloodcast/`, on Linux in `~/.cache/bloodcast/`.

## Privacy

Bloodcast goes online for its updates and the marketplace, and for exchange rates if you turn those on. It asks GitHub for the number of the latest release, when it starts, then every four hours, or hourly until it gets an answer. Check Now in Settings, About asks right away. GitHub sees your IP address, as with any visit, and Bloodcast sends nothing else about you. Turn it off in Settings, About.

What’s New gets the published release notes from GitHub, only when you open it and at most every ten minutes. They are shown as plain text, and links in them open in your browser. A short video and its picture are fetched from the same release when you get to them, and kept in `~/Library/Caches/Bloodcast/`. Click it to stop it. Without an answer it shows the notes that came with the app.

The marketplace gets its list from GitHub, only when you open it and at most every four hours, and an extension when you install it. The list is signed, and whatever does not fit it is thrown away. GitHub sees your IP address and which extension you get, and not what you type. An extension then goes only to the sites that it named.

Convert currencies in Settings, Search is off at first. While it is on, Bloodcast gets one public table of exchange rates from [Frankfurter](https://frankfurter.dev), a free service that puts together the rates of many central banks, once a day. When none come, it tries again after one, two and then every four hours. Frankfurter, and Cloudflare in front of it, see your IP address and nothing of what you type: the converting is done here, through the euro where neither currency is one. The rates are kept in `rates.tsv` in your folder, readable only by your account. Turning it off deletes that file.

Your calendar is read only once you turn on Upcoming Events in Settings, Search, and then only while you look at it or type `next event`. What was read is gone when Bloodcast hides, and none of it is written to disk or sent anywhere.

Extensions you don’t have yet in Settings, Search is off at first. While it is on, a search that finds little offers up to two that would fit. Bloodcast looks them up in the marketplace’s list that is already on your computer, so nothing you type leaves it, and without a list it offers none. Hide one with Cmd+K.

What you copy stays in memory and is never written to disk, unless you save it as a snippet or a note, or turn on Keep after quitting in Settings, Clipboard. Then the copies you chose are also in the file `copies` in your folder, encrypted and readable only by your account. The key is in your keychain, or on Linux in your keyring. That protects them from someone who gets hold of the disk or a backup, and not from other apps that you run. A copy is written about ten seconds after you made it, and one you delete is gone from the file right away. Choosing Nothing deletes the file and the key. The commands you type after a `>` stay in memory, always. What a command prints, and the text read in an image you copied, goes to a file without a name, which is gone once you have it. The text in your screenshots is read on your computer and kept in a file only your account can open, on a Mac `~/Library/Caches/io.github.chloevpin.bloodcast/screenshots.tsv`. Turning it off in Settings, Files deletes that file. Anything a password manager marks as secret is never read, or is removed if the mark comes late. A password copied from an app that doesn't mark it stays in the history until you delete it or quit, and with Keep after quitting it can stay longer. One that Bloodcast makes up is marked, and never in the history.

## If something doesn't work

- **Option+Space does nothing, opens two apps or can't be recorded.** Another app has it too, which Bloodcast can't always tell. Change or turn it off in that app, then record it again. Or open Bloodcast from Applications, press Cmd+, and record another one.
- **macOS does not open Bloodcast.** It is not notarized, so you have to [allow each version](../README.md#macos) once. If it says that Bloodcast is not supported on this Mac, you have the download for the other processor.
- **Open at login can't be turned on.** Bloodcast still runs from Downloads. Move it to Applications and open it there. If your account may not change that folder, one called Applications in your home folder does as well.
- **There is no Dock icon.** That is intended. One shows only while Settings is open. Open at login is in Settings, General.
- **macOS asks for permission.** It does so the first time you use dark mode, Empty Trash, move an app to the Trash, log out, restart or shut down, and when Bloodcast first shows a file or screenshot from Desktop, Documents or Downloads.

## Limits

- Currencies: about 150, with rates that are up to a few days old. The answer says from when they are. They are averages, not what a bank or a card charges.
- On Linux, PDFs need Poppler, and e-books and office documents need unzip.
- Lock Screen uses a private macOS call, because there is no public one.
