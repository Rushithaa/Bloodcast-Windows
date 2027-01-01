# Recipes

An extension that asks a site and shows what it says needs no program. A few lines of text are enough.

```text
[search]
fetch https://crates.io/api/v1/crates?per_page=40&q={typed}
each crates
  row {name}
  beside {description}
  note {downloads|short}
  open https://crates.io/crates/{name}
  copy cargo add {name}
  label Copy Install Line
end
nothing No crate is called that
```

Save it as `recipe.txt` beside an [`about.txt`](extensions.md) with `command search Search Crates`, `needs internet crates.io` and `live`. It is locked in as every extension is, and gets only what `about.txt` says.

## Blocks

| Line | Answers |
| --- | --- |
| `[search]` | the command `search` |
| `[search versions]` | what `go versions serde` leads to. `{value}` is what stands behind the word: `serde` |
| `[do search star]` | what `do star serde` or `ask star serde` does. End with `say`, `copy` or `paste` |
| `[data start]` | A list that it brings along, behind everything else: lines with tabs between their columns, or JSON |

## Lines

Every line of an answer means what it does in [an extension](extensions.md): `row`, `beside`, `note`, `icon`, `picture`, `section`, `open`, `copy`, `paste`, `go`, `do`, `ask`, `label`, `page`, `nothing`, `more`, `with`, `copy-picture`, `clear-clipboard`, `remind`, `large`, `wallpaper`, `then` and the others. Several `page` lines become one page. A line that has nothing to say is left out, with its `label`. So is a piece of a note between ` · `.

| Line | |
| --- | --- |
| `fetch URL` | Get it. Under it, if needed: `method POST`, `header NAME: VALUE`, `body TEXT`, `send FILE`, `part NAME TEXT`, `attach NAME FILE`, `save FILE`, `into FOLDER`, `most MB`, `as NAME`, `failed 404 TEXT`, `failed * go on`, `answer-header NAME` |
| `also URL` | Get it at the same time as the one before |
| `run TOOL` | Run a tool that it needs, with `with ARGUMENT` lines and `input TEXT` |
| `script TEXT` | Tell an app that it needs something |
| `image FILE` | Look at a picture or copy it, with `fit WIDTH HEIGHT`, `format png`, `quality 80`, `beside WORD`, `save FILE` and `as NAME` |
| `talk ADDRESS` | [Speak](extensions.md#speaking-with-a-device-or-a-service) with a device, with `tell TEXT`, `hear TEXT`, `bytes` and `as NAME`. `{NAME.0}` is the first that was heard |
| `data NAME` | Take the list `[data NAME]` |
| `kept LIST` | Take the lines that it remembers, the newest first, for `each lines` |
| `keep LIST LINE`, `forget LIST TEXT` | In a `do` block: put a line on top, with `\t` between its columns, or take out the one whose first column is `TEXT`. `forget LIST` empties it. A list has at most 500 lines, each about something else |
| `each PATH` … `end` | Once for each part of a list. `each .` is the whole answer |
| `each lines`, `each pairs PATH` | Lines, with `{1}`, `{2}` for their columns, or with names when a line is JSON. Pairs, with `{key}` and `{is}` |
| `each tags NAME`, `each feed` | Tags of a page, with `{in}` and `{said}`. A feed, with `{title}`, `{link}`, `{date}`, `{by}`, `{about}`, `{picture}` |
| `each letters TEXT`, `each words TEXT`, `each numbers 1 to 12` | Letters, words or numbers, as `{.}` |
| `shuffle` | Right under `each`: in any order |
| `match TEXT`, `once TEXT`, `sort PATH down`, `reverse`, `take 20` | Right under `each`: what has all typed words in it, only the first of those that say the same (`once {title} {artist}`), in this order, turned around, at most so many. Numbers, versions and times are sorted as what they are. What says nothing there comes last. `sort {order} down` takes the path from braces; a name may have spaces in it |
| `when CONDITION` … `else when CONDITION` … `else` … `end` | `name`, `!name`, `name = x`, `name != x`, `name > 5`, `name < 5`, `name >= 5`, `name <= 5`, `name has x`, `name in LIST` for what it remembers, `=price > 5 && left > 0` to reckon; `!` in front turns any of them round. `A && B` and `A \|\| B` join them, `\|\|` parts first. After one `=` the whole line is reckoned: `=a <= 0 \|\| b <= 0` |
| `let NAME TEXT` | Remember it as `{NAME}` |
| `read NAME TEXT` | Read the JSON in a text, such as on the clipboard, for `each NAME` |
| `set NAME TEXT` | Give it another text, also from inside `each`: `set sum {=sum + price}`, `set out {out}{.}` |

## Braces

`{owner.login}` and `{versions.0.name}` are paths. `{homepage, repository}` is the first that says something. What an inner list lacks is looked up in the outer one.

`{typed}`, `{value}`, `{value.2}`, `{nr}`, `{set.ID}`, `{answer.ID}`, `{filter}`, `{now}`, `{moment}` (in milliseconds), `{language}`, `{home}`, `{clipboard}`, `{selection}` and `{selection.files}` are always there. A name that the recipe gives with `let` comes before them. `{selection.files}` is a list: `each selection.files` with `{.}`, or `{selection.files.0}`. `{secret:ID}` is filled in later, only in a request.

`{refusal}` is why the last site refused, in its own words, and `{refusal.errors.0.message}` a part of that: `failed 422 {refusal}`. `{header.x-total}` is a header that was asked for with `answer-header X-Total`, and `{header.link.next}` the address of the next page in one called `Link`.

| After `\|` | |
| --- | --- |
| `or:TEXT`, `then:TEXT` | when it says nothing, when it does |
| `map:open=Open,*=Closed` | a word for each value |
| `short`, `thousands`, `decimal:1`, `fixed:2`, `size`, `plural:star/stars` | 12K, 12,300, 4.5, 4.50, 3 MB, stars |
| `times:N`, `over:N`, `plus:N` | reckon with one number |
| `sum`, `sum:PATH` | of a list |
| `base:16`, `from:2`, `pad:3` | a whole number in another base, and back, and with noughts in front |
| `later:N` | a time of day such as `23:00`, N minutes later, or earlier below nought. `or`, `then`, `replace`, `draw`, `times`, `over`, `plus` and `later` take braces |
| `date`, `ago`, `clock`, `iso` | from a time as text or as seconds |
| `unix` | the seconds of a time that the user typed, such as `18:30` or `2027-01-05 18:30`, in their own zone unless it says one |
| `clip:60`, `line`, `word:2`, `before:X`, `after:X`, `last:X`, `trim` | a part of it |
| `lower`, `upper`, `capital`, `capital:words`, `replace:A=B` | in `before`, `after`, `last` and `replace`, `\n` and `\t` are a new line and a tab, and `\p` is the line between filters |
| `length` | how long it is, in bytes |
| `tally:words` | how many `chars`, `visible` ones, `lines`, `words`, `sentences`, `paragraphs`, or `seconds` to read it |
| `cut:6,6` | six bytes, from the seventh on |
| `plain`, `markdown`, `unescape`, `inside:TAG`, `attribute:NAME` | from HTML or XML |
| `list`, `list:PATH`, `count` | of a list |
| `json` | a list or an object as it stands there, each part on a line of its own |
| `reverse`, `repeat:3` | |
| `lines:sorted` | the lines in another way: `sorted`, `shortest`, `reversed`, `unique`, `full` (no empty ones), `trimmed`, `numbered` |
| `letters:LIST`, `words:LIST`, `look:LIST` | each letter or word as `[data LIST]` writes it (`letters:morse/ ` puts a space between), or the second column of the line that starts with it |
| `draw:12` | so many of its letters at random. The same draw says the same in a whole answer, `draw:12,2` is another one |
| `slug`, `slug:_` | as a piece of an address: `hello-world` |
| `site` | The address of a site that the user set: `fetch {set.server\|site}/api` |
| `base64`, `base64:url` | in Base64, with `-` and `_` for an address |
| `encode`, `raw` | Addresses are encoded by themselves, `raw` leaves one as it is |

`{=price * 1.19}` reckons, and more can follow: `{=weight / (height / 100) ^ 2|decimal:1}`. It knows names, numbers, braces such as
`{typed|word:2}`, `+ - * / % ^`, `< > <= >= == !=`, `&& || !`, `a ? b : c`, `pi`, and `min max round(x, 2) floor ceil trunc abs sqrt cbrt pow
exp ln log sin cos tan atan and or xor random(1, 6)`. What is true is 1. Without one of its numbers it says nothing, and so does its line.
`{new.uuid}` is a new ID.

## The next page

`more VALUE` says that there is one. Near the end of the rows the block runs again, with `VALUE` as `{more}`:

```text
fetch https://api.example.com/items?page={more|or:1}
each items
  row {name}
end
when next_page
  more {next_page}
end
```

A form stands behind the button that opens it, and what was said is there as `{answer.ID}` in the block that the button leads to. A question inside that block comes too late:

```text
row Add a Task
do add
label Add
question name Name
question notes Notes
kind long

[do add]
fetch https://api.example.com/tasks
method POST
body {"name":"{answer.name}","notes":"{answer.notes}"}
say Added
```

## Accounts and files

With a setting of [`kind account`](extensions.md#signing-in), `header Authorization: Bearer {secret:account}` is all that a request needs. This sends a file that the user chooses:

```text
  do upload {id}
  question file Which File
  kind file

[do upload]
fetch https://api.example.com/items/{value}/files
header Authorization: Bearer {secret:account}
attach file {answer.file}
say Sent
```

A site that refuses a key leads to the setting for it, and one that was asked too fast is asked again.
