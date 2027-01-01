# Extensions

An extension is a folder with a small program that Bloodcast starts, asks one thing, and that ends once it answered.

```
~/.bloodcast/extensions/shades/
  about.txt     what it is, what it adds, what it needs
  run           the program
  license.txt   whose idea it was, and on what terms
  kept/         its own files, made by Bloodcast. An update leaves them alone
  used.txt      what it used and was refused, for Permissions in Bloodcast: names, times and counts
```

One that only asks a site and shows what it says needs no program: a few lines in `recipe.txt` are enough. See [recipes](recipes.md).

[Your first one](#your-first-one) · [A program](#a-program) · [When it does not work](#when-it-does-not-work) · [about.txt](#abouttxt) · [What it is asked](#what-it-is-asked) · [What it answers](#what-it-answers) · [Into the marketplace](#into-the-marketplace)

## Your first one

Make the folder `~/.bloodcast/extensions/quakes` with two files. `about.txt`:

```
name Earthquakes
version 0.1.0
needs internet earthquake.usgs.gov
command quakes Earthquakes Today
```

And `recipe.txt`:

```
[quakes]
fetch https://earthquake.usgs.gov/earthquakes/feed/v1.0/summary/4.5_day.geojson
each features
  row {properties.place}
  note {properties.mag|decimal:1}
  open {properties.url}
end
```

Press Cmd+R in the search, or Ctrl+R on Linux, and type `earthquakes`. Press it again after each change.

## A program

What a recipe can't do is done by a program called `run`. It has to be built, such as one in [Blood](https://github.com/anomalyco/blood) or C. A script for a shell, Python or Node does not start: the [lock](#the-lock) lets it start nothing else, and that is what would run it.

In Blood, the `kit` of [Bloodcast-extensions](https://github.com/ChloeVPin/Bloodcast-extensions) reads what is asked and writes the answer. This is all of `src/main.blood` of one with `needs selection` and a `quiet` command:

```
namespace shout

pub fn main() -> u8 needs { std.sys.Env, std.sys.Stdio } {
    let text = kit.fact(kit.asked(), "selection")
    let r = kit.Rows {}
    if text.len() == 0u64 { kit.say(mut r, "Select some text first") } else { kit.paste(mut r, text.upper(), "") }
    kit.answer(r)
}
```

And `package.blood` beside `src`:

```
Package {
    name: "shout"
    entry: "shout.main"
    caps: [.Env, .Stdio]
    deps: [Dep { name: "kit" }]
}
```

Put the folder into `extensions/` of a copy of that repository. `tools/build.sh shout` builds it, and names the folder in `out/` where `run` is then. Copy that beside `about.txt`.

## When it does not work

| What you see | Why |
| --- | --- |
| Its command is not found | Settings, Search says under **In your files** what is wrong with it, such as the line of `about.txt` |
| It lacks `needs …` in `about.txt` | It asked for what it does not name. Add that line |
| It did not start | `run` is a script, or may not be executed: `chmod +x run` |
| Could not finish with it | It ended with another code than 0, or wanted something in a way that is not allowed, such as `http://` for a site |
| Nothing but its name | It printed nothing. Only what goes to the standard output counts. What goes to the standard error is not kept |
| It does not answer | It took longer than 20 seconds, or what it wanted longer than a minute |
| A picture or a line is missing | A word with a typing mistake is passed over, and so is a picture from a site that it does not name |

On a Mac, `tools/try.py --show shout shout` in the repository above prints what it answers, and `tools/market.py check shout` looks through its files.

The name of the folder is its ID: `a-z`, `0-9` and `-`, at most 60. Every text below is one line. `\n` in it is a new line, `\\` a backslash. Words that Bloodcast does not know are passed over.

## about.txt

```
name Color Shades
about Shades and tints of a color
version 0.1.0
by Robin
icon contrast
needs internet api.example.org
setting token Access Token
kind secret
command shades Color Shades
about Type a color, get its shades
words palette tint
hint Type a color, such as #c8152f
live
```

| Word | What it says |
| --- | --- |
| `icon SIGN` | The name of a [sign of Bloodcast](../extensions/kit/icons.txt), or a drawing of its own: the path of an SVG of 16 by 16, such as `M3 8h10M8 3v10`, drawn with a line of 1.5 and round ends. Only `M L H V C A Z`, small or large, and round arcs |
| `kind WORD` | Where it stands in the marketplace: `apps`, `work`, `web`, `ai`, `text`, `design`, `media`, `files`, `news`, `money`, `travel`, `everyday`, `fun`, `knowledge`, `tools` or `code`. Before the first setting and command |
| `only macos` | It is nothing without a Mac, such as one for a Mac app. On Linux the marketplace leaves it out, as it does by itself with `needs app` |
| `needs internet HOST` | Bloodcast may ask this site for it. `*.example.org` stands for all below it, `*.org` for nothing, `{ID}` for the site in a setting, `{typed}` for one that the user [types](#what-the-user-allows). A program on the same computer is `http://localhost:8765` |
| `needs folder PATH` | It may read what is in there. `~` is the home folder. `needs folder PATH write` lets it change things too. Never the whole home folder, nor what is in `~/.bloodcast`. What the system starts by itself is only read: hidden folders, programs, and `~/Library` but for a folder in `Application Support`, `Mobile Documents` or `CloudStorage`. With `save` behind it, it only puts [new files](#files-for-the-user) there and sees nothing. `{ID}` is the folder in a setting |
| `needs tool NAME` | Bloodcast may run this command line tool for it. The tool is not in the lock: it can do all that the user can, and the marketplace says so. It takes no extension with a tool that runs anything, such as `sh`, `python3`, `osascript` or `env` |
| `needs tool NAME locked` | The same in the lock of the extension: no internet, no other program, and only files in its folders, in `kept/` or that the user chose. Take this where the tool can work so |
| `needs app NAME` | Bloodcast may tell this app something for it, in AppleScript. Only on a Mac. Terminal, Finder, System Events and Shortcuts can do all that the user can, and the marketplace says so |
| `needs clipboard`, `needs selection` | It is told what was copied last, or what is selected in the app in front: a text, or files in Finder |
| `needs talk KIND://HOST:PORT` | It may [speak](#speaking-with-a-device-or-a-service) with this one, which is no website |
| `needs images` | It may look at pictures that the user chose, and save changed copies |
| `needs wallpaper` | It may change the background of the desktop |
| `setting ID Title` | Something to fill in. Then `about`, `start VALUE`, `link URL` to where it is found, `must`, and `kind text`, `secret`, `switch`, `site`, `folder`, `file`, `app`, `browser`, `long` for several lines, [`account`](#signing-in) or `choice` with lines `choice VALUE Title` |
| `site HOST` | Below a `secret` or an `account`: the site that it belongs to, as in `needs internet`, or what stands behind `needs talk`. A line for each. It goes nowhere else. Without the line it belongs to the only one that the extension needs, and with more than one to none |
| `command ID Title` | One thing to find in the search. Then `about`, `words`, `icon`, `hint` |
| `live` | It makes its rows from what is typed. Without it Bloodcast narrows them down |
| `quiet` | It has nothing to show: Return does it, with the search closed |
| `every 30`, `every 09:00` | It runs by itself, every so many minutes, from 5 to 10080, or once a day. [Off](#by-itself) until the user turns it on |
| `filter VALUE Title` | A choice beside the search field. The first one is chosen at the start |

What a setting with `must` is about is asked before the program runs for the first time. All of them stand behind **Settings** in its menu. They are kept in `settings.txt` beside it, a secret in `~/.bloodcast/secrets/ID.txt`, which only the user can read.

## Signing in

A setting of `kind account` signs in with the browser, by OAuth 2 with PKCE.

```
needs internet api.example.com
setting account Example Account
kind account
sign-in https://accounts.example.com/authorize
tokens https://api.example.com/token
scopes calendar.read
extra access_type=offline
who https://api.example.com/me user.email
link https://console.example.com/apps
must
```

| Line | |
| --- | --- |
| `sign-in URL`, `tokens URL` | The page where one signs in, and the address that hands out tokens. The extension needs the site of the second. `{ID}/authorize` begins with the site in a setting |
| `scopes TEXT` | What it may do there. More lines are joined with a space |
| `client ID`, `client-secret TEXT` | Of the app that is registered there. Without `client` the user is asked for one, found at `link`. `client-secret` alone asks for a secret too |
| `extra NAME=VALUE` | Something else that the page wants to be told |
| `port N` | For a service that takes only one exact address. Without it any free port will do |
| `basic` | The token address wants the client in a header |
| `who URL PATH` | Where it says who signed in. Not needed when an `id_token` comes along |

Register `http://127.0.0.1/signin` there as the address that it leads back to, with `:N` behind `127.0.0.1` for a `port`.

`{secret:account}` in a request is the token, for the sites that it belongs to. With more than one `needs internet` say `site HOST` here too. Bloodcast renews it before it runs out, and once when a site answers 401. The program sees neither. **Sign Out** in the menu forgets it on this computer. The service still lists the app until it is removed there.

## What it is asked

`run rows COMMAND VALUE TYPED` wants rows. `run do COMMAND VALUE` wants something done. `VALUE` is what a row handed over, and empty at the start. It runs in `kept/`.

Its input is a list of parts, each after a line with its length in bytes. One that failed is only a line: `-404` for the error of a site, and `-1` for everything else. The first are facts, a line each. The others answer what it wanted, in the order in which it did.

With `refusals` among what it wants, `-422 LENGTH` has what the site said behind it, at most 64 KB. With `answer-header`, ` headers LENGTH` at the end of the line is the length of those that come first, a line `name value` each. What it sent of a secret is taken out of both, and when a piece of 8 letters or digits is left, all of it. A site that refuses the secret itself with 401 is not quoted.

| Fact | |
| --- | --- |
| `set ID VALUE` | A setting. Of a secret only that it is there: `set token yes` |
| `filter VALUE` | The choice beside the search field |
| `answer ID TEXT` | What was said to a question. For one of `kind secret` a TEXT that [stands for it](#what-it-wants-first) |
| `clipboard TEXT`, `selection TEXT`, `file PATH` | If it needs them. A `file` for each one that is selected |
| `more VALUE` | The [next page](#what-it-answers) is wanted, and only that |
| `every yes` | It runs by itself |
| `moment MS` | The time in milliseconds, to measure with |
| `now SECONDS`, `zone SECONDS`, `language de`, `home PATH`, `system macos` | |

With **Use In** the user hands one text or file from anywhere to a command. One that takes typed text gets it as `TYPED`, as if it were typed. Any other gets it as `clipboard`, `selection` or `file`, whichever it needs, and hears nothing of what is really copied or selected. Its `hint` and `about` decide whether it stands among those that fit: say there what it takes, such as a link, a color or an amount.

## What it answers

**Rows.** `row TITLE` begins one, and what follows is about it. The first 1000 are shown, each with up to 12 things to do. `section NAME` stands above the rows that follow.

| Word | |
| --- | --- |
| `beside` | What it is, right behind the name, as long as there is room |
| `note`, `words` | What one compares, at its end: a number, a date, a state. And more words that find it |
| `icon SIGN` | As in `about.txt`, or a color such as `#c8152f`. A state is a sign in a color: `icon dot #30a46c`, `icon check #30a46c` |
| `picture URL` | A picture in place of the sign, from a site that it needs or a file in `kept/`. One in a single gray, black or white on a clear ground gets the color of Bloodcast's signs |
| `tiles` | Before the first row: they stand beside each other, with their pictures |
| `again SECONDS` | Ask again while they are on screen |
| `more VALUE` | There is a next page. Near the end of the rows it is asked for the same again, with the fact `more VALUE`, and its rows go behind the others |
| `nothing TEXT` | What stands there when there are no rows |
| `say TEXT` | Said once at the bottom |

**What a row does.** The first is what Return does, all stand in its menu. `label TEXT` after one gives it another name.

| Word | |
| --- | --- |
| `copy`, `paste`, `open`, `show` | Copy, paste into the app in front, open an address, a document or an installed app, show a file in its folder. `open` only shows any other file. A row without any copies its title |
| `with APP` | After `open`: in this app. Only one that the user chose, in a setting or a question of `kind app` or `browser`, or one that it names with `needs app`. A terminal has to be named. Else it opens as usual |
| `copy-picture FILE` | Copy a picture in `kept/`, at most 4 MB |
| `large TEXT` | Show it as large as it fits on the display, until a key or a click |
| `wallpaper FILE` | Make a picture in `kept/` the background of the desktop. The user is asked first |
| `then WORD TEXT` | One more thing after the one before: `copy`, `copy-secret`, `copy-picture`, `open`, `show`, `remind`, `large`, `clear-clipboard`, or `paste` as the last. At most 20. When one fails, those behind it are left |
| `clear-clipboard` | Empty the clipboard. The user is asked first |
| `remind SECONDS NAME` | An alarm for this time, in seconds since 1970 |
| `copy-secret TEXT` | Copy a password or the like: it stays out of the clipboard history, and other apps are told so |
| `go VALUE` | Another list: it is asked for rows with `VALUE` |
| `page TEXT` | A page to read. `#` and `##` are headings, `-` a list, and tables, code, bold and links as in Markdown. 2000 lines of it are shown |
| `do VALUE`, `ask VALUE` | It is asked to do it, then for its rows again. `ask` asks the user first, for what destroys something |
| `question ID Title` | After `do`: ask this first. Then `kind`, `choice`, `start`, `about` and `link` as for a setting, and `site` below a `secret` |
| `settings ID` | Its settings, or the one called `ID`, such as a token that a site refused |

**A page** in place of rows: `page TEXT`, and then what can be done with it.

**After `do`,** and for a `quiet` command: `copy`, `paste`, `open`, `show`, `copy-picture`, `clear-clipboard`, `large`, `wallpaper` and `remind` are done at once, `say` tells how it went.

### What it wants first

It can't reach anything by itself, so it prints what it wants, ends, and is started again with all that came so far. At most 6 at once and 8 times in a row. What it says beside that is not looked at.

| Word | |
| --- | --- |
| `fetch URL` | Then `method` (`GET`, `POST`, `PUT`, `PATCH`, `DELETE`, `REPORT` or `PROPFIND`), `header Name: value`, `body TEXT`. `save NAME` keeps the answer as a file in `kept/`. At most 4 MB, and 16 MB for all of a row, encrypted unless it goes to this computer or a device that the user set, and never from another site than the one named. When the site moved something, a `GET` goes on to the new address, up to 5 times, as long as host and port stay the same, unless `answer-header location` asks for it. `Host` and what says how it is sent can't be set |
| `most MB` | More than 4 MB may come: up to 8, and under `save` up to 64. Bloodcast says that it loads, and goes on when the search closes |
| `into FOLDER` | Under `save`: put it into this folder of the user's, as a [new file](#files-for-the-user) |
| `answer-header NAME` | Under `fetch`: this header of the answer too, such as `link` or `x-ratelimit-reset`. At most 10 |
| `refusals` | Anywhere: what a site says when it refuses |
| `send FILE` | Under `fetch`: this file is the body |
| `part NAME TEXT`, `attach NAME FILE` | Under `fetch`: a form with texts and files, at most 20 |
| `image FILE` | Look at a picture. JSON comes: `width`, `height`, `size`, `format`, and what a photo says, such as `Exif` and `GPS`. With `beside WORD` or `save NAME` a copy is made, next to the picture or in `kept/`, and `file` is its path. `fit WIDTH HEIGHT` makes it no larger, `format` is `jpeg`, `png`, `heic`, `tiff` or `gif`, and `quality` goes from 1 to 100. A copy does not say where the photo was taken, and never replaces a file |
| `talk ADDRESS` | [Speak](#speaking-with-a-device-or-a-service) with a device or a service |
| `run TOOL` | Then a line `with TEXT` for each part, and `input TEXT` |
| `script TEXT` | AppleScript for an app that it needs |

### Files for the user

`save NAME` with `into FOLDER` puts what comes into a folder that the user chose, up to 1 GB. Name it with `needs folder {ID} save` and a setting of `kind folder`, such as one with `start ~/Downloads`. This works only while something is done, not for rows and not in the background. Nothing is ever replaced: the second `sea.jpg` is `sea 2.jpg`. The answer is the path of the new file, and never what is in it.

A file that is sent has at most 100 MB. It lies in a folder that the extension needs, in `kept/`, or the user chose it: as the answer to a question of `kind file`, in a setting of that kind, or by selecting it in Finder. A link in its place is refused. The program can't choose one for the user, and sees only its path.

`{secret:ID}` in an address, header or body becomes the secret, `{base64:TEXT}` its TEXT in Base64, and `{sha256:TEXT}` a hash in hexadecimal. `{hmac-sha256:KEY|TEXT}` signs TEXT. Both know `sha1` and `sha512` too, and there is `{md5:TEXT}`. `{bytes64:HEX}` turns a hash into Base64, `{encode:TEXT}` is for an address, and a KEY that begins with `hex:` is one in hexadecimal. The program never sees a secret, and one only goes to the `site` that it belongs to.

What the user typed for a question of `kind secret` works in the same way: the program gets a text that stands for it, such as `{secret:answer:5a01:pin}`. Bloodcast fills it in in a request, with quotation marks as JSON wants them, in the `input` of a tool and in `copy`. In an address write `{encode:…}` around it.

## Updates

The user is asked again when an update needs more, signs in elsewhere or names another `site` for a secret. A secret for another site than before is forgotten, and so is a folder, file, site or app that was filled in as something else. **Settings** shows all that it needs.

A text that a site writes in other letters than UTF-8 is turned into it.

## Speaking with a device or a service

For what is no website: a program on this computer, a printer, a mail server. `about.txt` names it, with a setting if the user says where it is: `needs talk ws://localhost:4455`, `needs talk tls://{server}:465`. `ws` and `wss` are a WebSocket, `tcp` and `tls` lines of text, and `udp` single messages. `wss` and `tls` are encrypted. The others only reach this computer and devices in the same network. `udp://255.255.255.255:PORT` finds all that answer.

```
talk ws://localhost:4455
hear
tell {"op":1,"d":{"rpcVersion":1}}
hear "op":2
```

| Line | |
| --- | --- |
| `tell TEXT` | Say a message, or a line |
| `hear` | Wait for the next message or line, at most 10 seconds |
| `hear TEXT` | For the message that has this in it. For lines, all up to the first that begins with it, where `?` is any sign: `hear "??? "` for the last line of a mail server. `hear *` is all until the end |
| `bytes` | What is told and heard is in hexadecimal. `hear 14` waits for 14 bytes |

What was heard comes as a JSON list of texts, shorter when the other side fell silent. The line stays open for the next `talk` to the same address, so that a program can think first. `{secret:ID}` works as in a request.

## What the user allows

`needs internet {typed}` is for an extension that asks an address which the user typed, such as one that tests requests. Before the first request to each site Bloodcast asks whether to contact it. It asks only after the user did something, so such a command leads there with `go` or `do`, and not while somebody types. No secret goes to such a site.

A device in the same network that has made its own certificate is shown once: "Nobody vouches for this device. Is it yours?" From then on only that certificate will do. A changed one is refused, until the user forgets the old one.

**Forget Allowed Addresses** in the menu takes all of it back.

## By itself

A command with `every` can run while the search is closed. The user turns that on in its menu, with **Run in the Background**. It is asked `run do COMMAND`, with the fact `every yes`, and hears nothing of the clipboard or the selection. It can't run a script. Only `wallpaper FILE` counts, without a word, and `say TEXT`, which comes as a notification with its name: say something only when there is news, and note in `kept/` what was said. A site that the user has yet to allow is not asked.

## The lock

The program can read the system and its own folder, and write to `kept/`. It can't go online, start anything, see other files or talk to other apps. Everything else goes through Bloodcast, which looks at `needs` each time. One that takes more than 512 MB of memory, writes more than 256 MB (64 MB on Linux) or thinks for more than 20 seconds is ended.

## Into the marketplace

The extensions of the marketplace live in [Bloodcast-extensions](https://github.com/ChloeVPin/Bloodcast-extensions), a folder for each. Its [contributing guide](https://github.com/ChloeVPin/Bloodcast-extensions/blob/main/CONTRIBUTING.md) says how to add yours. A change needs a higher `version`, or nobody who has it gets the new one.
