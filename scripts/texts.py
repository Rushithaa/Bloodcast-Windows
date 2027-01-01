#!/usr/bin/env python3
"""The texts of Bloodcast in other languages.

The code holds its texts in English, and `tongue.blood` turns them into the user's language where they are shown. This
script finds those texts in the code and keeps `languages/*.po`, one gettext file for each language:

    scripts/texts.py collect      take new and changed texts over into every file, after changing a text
    scripts/texts.py add xx       begin a language
    scripts/texts.py check        find what is missing or would break, such as a lost placeholder
    scripts/texts.py pack DIR     write what the app reads, which the build scripts do
    scripts/texts.py permissions DIR   the same for what macOS says when it asks for a permission
"""
import glob, os, re, shutil, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDER = os.path.join(ROOT, "languages")

# Name in its own words, the language in English, and how it counts: see RULES.
LANGUAGES = {
    "ar": ("العربية", "Arabic", 5), "bg": ("Български", "Bulgarian", 1), "bn": ("বাংলা", "Bangla", 12), "ca": ("Català", "Catalan", 1),
    "cs": ("Čeština", "Czech", 6), "da": ("Dansk", "Danish", 1), "de": ("Deutsch", "German", 1), "el": ("Ελληνικά", "Greek", 1),
    "es": ("Español", "Spanish", 1), "es-419": ("Español (Latinoamérica)", "Spanish (Latin America)", 1), "fi": ("Suomi", "Finnish", 1),
    "fr": ("Français", "French", 2), "fr-CA": ("Français (Canada)", "French (Canada)", 2), "gu": ("ગુજરાતી", "Gujarati", 12), "he": ("עברית", "Hebrew", 8),
    "hi": ("हिन्दी", "Hindi", 12), "hr": ("Hrvatski", "Croatian", 3), "hu": ("Magyar", "Hungarian", 1), "id": ("Bahasa Indonesia", "Indonesian", 0),
    "it": ("Italiano", "Italian", 1), "ja": ("日本語", "Japanese", 0), "kk": ("Қазақ тілі", "Kazakh", 1), "kn": ("ಕನ್ನಡ", "Kannada", 12),
    "ko": ("한국어", "Korean", 0), "lt": ("Lietuvių", "Lithuanian", 10), "ml": ("മലയാളം", "Malayalam", 1), "mr": ("मराठी", "Marathi", 1),
    "ms": ("Bahasa Melayu", "Malay", 0), "nb": ("Norsk bokmål", "Norwegian Bokmål", 1), "nl": ("Nederlands", "Dutch", 1), "or": ("ଓଡ଼ିଆ", "Odia", 1),
    "pa": ("ਪੰਜਾਬੀ", "Punjabi", 12), "pl": ("Polski", "Polish", 4), "pt-BR": ("Português (Brasil)", "Portuguese (Brazil)", 2),
    "pt-PT": ("Português (Portugal)", "Portuguese (Portugal)", 1), "ro": ("Română", "Romanian", 9), "ru": ("Русский", "Russian", 3),
    "sk": ("Slovenčina", "Slovak", 6), "sl": ("Slovenščina", "Slovenian", 11), "sv": ("Svenska", "Swedish", 1), "ta": ("தமிழ்", "Tamil", 1),
    "te": ("తెలుగు", "Telugu", 1), "th": ("ไทย", "Thai", 0), "tr": ("Türkçe", "Turkish", 1), "uk": ("Українська", "Ukrainian", 3),
    "ur": ("اردو", "Urdu", 1), "vi": ("Tiếng Việt", "Vietnamese", 0), "zh-Hans": ("简体中文", "Chinese (Simplified)", 0),
    "zh-Hant": ("繁體中文（台灣）", "Chinese (Traditional, Taiwan)", 0), "zh-HK": ("繁體中文（香港）", "Chinese (Traditional, Hong Kong)", 0),
}
RIGHT_TO_LEFT = {"ar", "he", "ur"}
# Their words fit into menus as wide as the English ones. The others get wider menus.
SHORT = {"he", "ko", "th", "zh-HK", "zh-Hans", "zh-Hant"}

# How many forms a language has and which one goes with a number, as gettext writes it. `plural_form` in tongue.blood
# has the same rules under the same numbers.
SLAVIC = "(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2)"
RULES = {
    0: (1, "0"), 1: (2, "(n != 1)"), 2: (2, "(n > 1)"), 3: (3, SLAVIC),
    4: (3, "(n==1 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2)"),
    5: (6, "(n==0 ? 0 : n==1 ? 1 : n==2 ? 2 : n%100>=3 && n%100<=10 ? 3 : n%100>=11 ? 4 : 5)"),
    6: (3, "(n==1 ? 0 : n>=2 && n<=4 ? 1 : 2)"), 8: (3, "(n==1 ? 0 : n==2 ? 1 : 2)"),
    9: (3, "(n==1 ? 0 : n==0 || (n%100>0 && n%100<20) ? 1 : 2)"),
    10: (3, "(n%10==1 && n%100!=11 ? 0 : n%10>=2 && (n%100<10 || n%100>=20) ? 1 : 2)"),
    11: (4, "(n%100==1 ? 0 : n%100==2 ? 1 : n%100==3 || n%100==4 ? 2 : 3)"), 12: (2, "(n > 1)"),
}

# --- Finding the texts

# Files without a text that anyone sees, and definitions that hold what is typed, looked for or written to a file.
NOT_THESE = {"emoji_data.blood", "chinese.blood", "romanian.blood", "spoken_times.blood", "zone_rules.blood", "selfcheck.blood", "selfcheck_views.blood", "selfcheck_trash.blood", "selfcheck_filter.blood", "selfcheck_extension.blood", "selfcheck_market.blood", "selfcheck_align.blood", "selfcheck_account.blood", "selfcheck_abilities.blood", "selfcheck_events.blood", "selfcheck_sounds.blood", "selfcheck_handing.blood", "selfcheck_way.blood", "package.blood", "zones.blood", "zone_words.blood", "romanian_words.blood", "romanian_times.blood", "romanian_days.blood", "romanian_doing.blood", "romanian_sums.blood", "words.blood", "wording.blood",
    "unit_list.blood", "habits.blood", "past.blood", "search.blood", "apple.blood:LIST_SHORTCUTS", "meaning.blood:SPEECH_PARTS", "native.blood"}
SKIP = re.compile(r"""(?x)^(
    account.blood:(token_ask|\w+_request) |
    actions.blood:open_name | backups.blood:ask_line | exports.blood:(EXPORT_NAME|README_NAME|BOX_NAME|snippet_list|link_list|setup_text) | import_page.blood:FROM_[AB] | asking.blood:(conclude|command_template|asked_for) | bases.blood:(?!base_answer).* |
    bindings.blood:(BINDINGS_HEAD|bindings_head|is_target) | bookmarks.blood:(MOZ_MARK|FIREFOX_\w+|made_up_\w+|read_bookmarks) | events.blood:(NEXT_WORDS|CALLS|made_up_events|read_events|is_call|call_in) |
    calc.blood:(?!quick|angle_note).* | money_words.blood:\w+_MONEY | currency.blood:(RATES_\w+|\w+_MONEY|MONEY_SIGNS|rate_of|parse_rates|write_rates) |
    dates.blood:(LENGTHS|COUNTED|MONTHS|WEEKDAYS|DAY_LEADS) | day_words.blood:HOLIDAYS | files.blood:.* | filing.blood:filing_script | filing_windows.blood:.* | sources_windows.blood:.* | trash.blood:trash_script |
    machine.blood:(FACT_WORDS|poll_machine) | made.blood:(?!made_up|make_another).* | meaning.blood:(MEANING_ASKS|AFTERWARDS|letter_w|poll_meaning) |
    menusearch.blood:made_up_menus | windows.blood:(poll_windows|window_words) | notes.blood:(NOTE_WORDS|made_up_notes) | palette.blood:Mode.symbol | phrases.blood:(\w+_WORDS|DO_TAILS|PLACES|asks_change) | states.blood:(?!state_title).* | sounds.blood:(MADE_UP_SOUNDS|\w+_WORDS|\w+_VERBS|asked_device|read_sounds|take_sounds) |
    placeholders.blood:(mark_at|value_of|fill_in|changed_by) | platform.blood:Os.(own_\w+|written) | prefs.blood:(SETTINGS|default_\w+|DEFAULT_\w+|DROP_NAMES|key_code|parse_hotkey|chord_of|ENGINES) |
    processes.blood:(SESSION|MADE_UP_PROCESSES|is_program_of|PORT_WORDS) | projects.blood:(editor_app|made_up_projects|listed_projects|read_\w+|shell_in|project_at) |
    recast.blood:Recast.of | results.blood:(command_words|defined_word) | scripts.blood:(new_script|runner_of|told_at_top|read_script) | shell.blood:(?!.*(row|label|hint)).* |
    settings.blood:(REPO_URL|GUIDE_URL|page_symbol|page_color|pane_event) | changes.blood:(settings_lines|put_bubble|note_step|first_lines|written_at|follow_file_by_hand|says_otherwise) | stage.blood:(LOOK_WORD|copy_rows|place_rows|is_side_by_side) | sites.blood:(LANGUAGES|SITES|PRODUCTS) | sources.blood:(COMMANDS|WELCOME|default_commands|welcome_snippet|ACTION_WORDS|TOPS) |
    sources_mac.blood:(PANE_WORDS|APP_WORDS|FOLDER_WORDS|name_known|mac_apps) | sources_linux.blood:.* | opening.blood:KNOWN_APPS | ssh.blood:(?!.*row).* | system_linux.blood:(?!linux_system).* | timers.blood:(LIKE_TIMERS|KEPT_WATCH) |
    tongue.blood:.* | unit_sums.blood:(kinds|NOT_METRIC) | undo.blood:(HALF_FILE|put_below) | main.blood:XXX )$""")
# Words that look like a text and are a name, a key or a command.
NAMES = re.compile(r"""(?x)^( Bloodcast | GitHub | Google | Google\ Chrome | Chrome | Firefox | Safari | Finder | AirDrop | Game\ Center | CPU | macOS | VPN | Wi-Fi | RAYCFG | EUR | USD | JetBrains |
    (?!AI$)[A-Z0-9_]+ | (?s:.*\|.*) | \{argument.* | Window\ Snap.* | Bloodcast,\ .* | (Power|Login)[A-Z]\w+ | \w+Settings | (UK|Display)\S*\ .* | [KMGT]i?[Bb](it|ps)? | [KMGT]?(Bps|bps|Wh|Hz|Pa) | \{1\}\ to\ (usd|eur) | Apps\ Programs | Images\ Photos | Localization | UsersGroups | StartupDisk | Siri | DisplaysExt | LockScreen | DateAndTime\ .* | Cal | Mac | Tesseract | PNG | SSH | \{1\}\ MP | Ctrl | Alt | Super | VS\ Code | .*\ before\ import.* | (?!\{1\}\ in\ |\S+\ is\ damaged)\S*\.(tsv|txt|md|xml|vscdb|json|jsonlz4|code-workspace|app|extension|desktop)(\ .*)? | [\w./~-]*/[\w./~${}\ -]* | [A-Z]\w+Extension | \w+://.* | com\.\S+ | x-apple.* | [a-z_]+:.* |
    (macOS|Windows)\ refused | //\?/UNC/ | Win | Esc | Backspace | Del | PgUp | PgDn | Bloodcast\ \{1\} | (Guernsey|Isle\ of\ Man|Jersey)\ Pound | IntelliJ.* | VS\ Code.* | Profile | Default\ Bookmarks | EEEE | [dMyHhm:,\ .]+ )$""")
# Small letters that are shown all the same.
SMALL = {"import-undo.json is damaged. Move it out of {1} to import again", "just now", "today", "tomorrow", "yesterday", "in {1}", "{1} ago", "{1} left", "the app in front", ", ticked", "answer", "less than a minute left", "{1} each", "no change", "once this week",
    "{1} more", "{1} less", "{1} free", "{1} of {2}", "tomorrow {1}", "yesterday {1}", "at {1}", "tomorrow at {1}", "{1} is a leap year", "text file", "in {1} years"}
# Texts put together from words that other languages would bend: each is a text of its own.
WHOLE = {
    "Could not {1} “{2}”{3}": (1, ["rename", "move", "copy"]),
    "{1} {2} without saving?": (1, ["Quit", "Restart"]),
    "{1} “{2}” to": (1, ["Copy", "Move"]),
    "Type a name for the {1}, then press {2}": (1, ["snippet", "link", "script", "command"]),
    "Type what to put into this {1}, then press {2}": (1, ["link", "command", "snippet"]),
    "{1} is getting ready to read them. The first time takes about a minute": (1, ["macOS", "Tesseract"]),
    "{1} refused {2}. Type another one": (1, ["macOS", "Your desktop"]),
    "{1} uses {2} itself. Type another one": (1, ["macOS", "Your desktop"]),
    "It is not a file on {1}": (1, ["this Mac", "this computer"]),
    "Gets rates from Frankfurter once a day. What you type stays on this {1}": (1, ["Mac", "computer"]),
    "{1} can’t open a “{2}” link": (1, ["macOS", "Your desktop"]),
    "“{1}” failed{2}": (2, [". Check System Settings, Privacy & Security, Automation", ". This desktop may not offer it"]),
    "{1} {2}. Choose another shortcut in Settings": (1, ["Another app keeps", "macOS refused", "Windows refused", "Your desktop refused"]),
    "No program of yours listens on {1}": (1, ["a port", "port {1}"]),
    "On {1}": (1, ["Wi-Fi", "Ethernet", "a VPN"]),
    "The import is undone, but {1}": (1, ["one thing you changed since stays"]),
    "{1}. Click the shortcut to record another": (1, ["Another app keeps {1}", "macOS refused {1}", "Windows refused {1}", "Your desktop refused {1}"]),
    ". Check System Settings, Privacy & Security, Automation": (0, []), ". This desktop may not offer it": (0, []), "Another app keeps": (0, []), "Your desktop refused": (0, []),
    ". Before it, {1} you can undo": (0, ["Before it, {1} you can undo"]), "Day": (0, []), "Hour": (0, []), "Minute": (0, []), "Second": (0, []),
    "{1}{2}{3} did not stop. {4} has Force Quit": (0, ["{1} did not stop. {2} has Force Quit", "Stopped {1}. {2} did not stop. {3} has Force Quit"]),
    "{1} “{2}” in {3}": (0, []),
    "{1}Timer": (0, ["{1} Timer"]),
    "{1} {2}s ago": (0, []), "1 {1} ago": (0, []), "From the {1}{2}{3}{4}/tag/v{5}{6}": (0, []), "Out": (0, []), "Down": (0, []), "As": (0, []),
}
# What a text means, where it could be read in more than one way.
ABOUT = {
    "Keyboard layout on open": "A setting: which keyboard layout is in use while the search is open", "Yours comes back when the search closes": "Your keyboard layout", "Keep current": "A choice for Keyboard layout on open", "Switch to Latin": "A choice for Keyboard layout on open: one with Latin letters", "Unavailable": "The chosen keyboard layout, which is no longer installed",
    "A name, Tab, url, shell or app, Tab, and what to open or run": "Below the editor of a file: how a line of it is made. Tab is the key. url, shell and app are typed as they are",
    "Here": "Below the time in one's own place", "here": "In a sentence: when it is 5:00 PM here",
    "Press {1}": "Large, on the first step of the setup. {1} is a shortcut, such as ⌥Space", "That’s it": "Large, once the right keys were pressed: well done", "Add a shortcut": "Large, on the first step of the setup, where the user has to do it in the desktop’s settings",
    "It opens Bloodcast from anywhere": "It is the shortcut above", "{1} is taken. Choose another": "{1} is a shortcut that another app has", "Make it yours": "Large, above a few settings: suit it to yourself", "Never saved to disk": "Below Clipboard history: what was copied",
    "Try one": "Large, above three examples of what can be searched for", "Or type anything": "Below Try one", "Skip": "A button: leave the setup out", "Continue": "A button: go on to the next step of the setup", "Buy me a coffee": "A link to give the developer some money, on the site Buy Me a Coffee",
    "Opening and setup": "A row in Settings: the film at the first start and the steps after it", "Play Again": "A button: show that film and the steps again",
    "Next": "A button: go on to the next question", "Search": "A button: search now", "Open": "A button: open what is selected", "Copy": "A button: copy to the clipboard",
    "Run": "A button: run the command or script", "Add": "A button: add the text to a note", "Move": "A button: move the file to another folder", "Set": "A button: set the volume",
    "Start": "A button: start the timer", "Stop": "A button: stop the program, the timer or the command", "Find": "A button: look for it", "Choose": "A button: choose the menu item of the app in front, or the speakers",
    "Allow": "A button: opens the system's settings, where a permission is given", "Show": "Above a list of kinds to choose from, such as Images, Links and Colors: what to show", "Connect": "A button: connect to the server",
    "Try": "A button: try the example", "Hide": "A button: hide the app", "Edit": "A button: edit the text", "Fill In": "A button: puts the text into the search field, to go on typing",
    "Create": "A button: create the script or the note", "Translate": "A button: opens a website that translates", "Quit": "A button: quit an app", "Restart": "A button: quit an app and open it again",
    "Pin": "A button: keep it at the top", "Unpin": "The opposite of Pin", "Pinned": "A heading and a remark: what is kept at the top", "Unpinned": "Said once something is not kept at the top any more",
    "Copied": "Said once something is copied", "Deleted": "Said once something is deleted", "Forgotten": "Said once Bloodcast forgot how often something was used", "Saved": "Said once a note is saved", "Added": "Said once something is added to a note",
    "All": "A menu row: copy everything that is known of it", "Default": "The skin tone that emoji have when none is chosen", "Light": "The light look of the app", "Medium-Light": "A skin tone for emoji", "Medium": "A skin tone for emoji", "Medium-Dark": "A skin tone for emoji", "Dark": "The dark look of the app",
    "{1} did not stop. {2} has Force Quit": "Said when an app stays open. The last gap has a key, such as ⌘K, that opens a menu with Force Quit in it", "Stopped {1}. {2} did not stop. {3} has Force Quit": "Said when an app stays open. {1} and {2} are names of apps, {3} has a key, such as ⌘K, that opens a menu with Force Quit in it",
    "Saved, but {1}": "{1} is a sentence about a mistake in the file, in the user's language, which begins with a small letter in English", "{1} ahead": "How far the time in a city is ahead of here. {1} is a length of time: 3 hours ahead", "{1} behind": "The same, behind. {1} is a length of time: 3 hours behind",
    "Start {1}": "What a key does. {1} is the name of a timer: Start 10 Minute Timer", "Video: {1}": "Read aloud before what a short video of the release notes shows",
    "{1} more entries": "Of a file that is imported: a row that stands for those not shown yet",
    "Heads": "What a flipped coin shows", "Tails": "What a flipped coin shows", "Yes": "An answer, such as to whether a year is a leap year", "No": "An answer, such as to whether a year is a leap year",
    "Undefined": "The answer to a sum that has none, such as 1/0", "Version 4": "The kind of UUID", "UTC": "The time zone", "In radians": "Beside the answer to sin(30): the angle was taken as radians",
    "Decimal {1}": "A number in base 10", "Hex {1}": "A number in base 16", "Binary {1}": "A number in base 2", "Hex": "A color or a text in hexadecimal", "Base64": "A way to write data as text", "Decoded Base64": "The text that a Base64 text stands for",
    "Title Case": "Changes a text to be written like this. In a language without capital letters, say it in words", "Sentence case": "Changes a text to be written like this: only the first letter is a capital",
    "Without Outer Spaces": "Pastes a text without the spaces at its start and end", "On One Line": "Pastes a text with its line breaks taken out", "Sorted Lines": "Pastes the lines of a text in order", "Without Repeated Lines": "Pastes a text with each line only once",
    "Indented JSON": "Pastes JSON with line breaks and indents", "Compact JSON": "Pastes JSON without spaces", "URL-Encoded": "Pastes a text with %20 for a space", "URL-Decoded": "The opposite of it",
    "Paste As": "A menu row that leads to ways to change the text first: Title Case, On One Line", "Copy As": "The same for copying", "Paste": "Puts it into the app that was in front", "Paste into {1}": "{1} is the app that was in front",
    "Look Inside": "A menu row: list what is in the folder", "Quick Look": "The macOS feature that previews a file: use the name that macOS gives it", "Preview": "Shows the file", "Make Another": "Makes another random number, UUID or password",
    "Start Over": "Starts the timer again with all of its time", "Turn On Pasting": "Leads to the permission that pasting needs", "Forget Past Use": "Forgets how often this was used, so that it is not put first any more", "Go On": "The button that does what was asked about",
    "Sound Output": "A list of speakers and headphones to choose from: as the system names it in its settings", "Sound Input": "A list of microphones to choose from: as the system names it in its settings", "Choose the speakers": "In the empty field above that list",
    "Views": "The parts of Bloodcast: Clipboard History, Snippets, Emoji and more", "View": "The kind of a result: one of the parts of Bloodcast, such as Clipboard History", "Version": "Above a list of versions to choose from", "Versions": "A button that lists the versions whose notes can be read", "Sort": "Above a list of orders to choose from",
    "Kind": "Beside the kind of a file, such as PDF", "Where": "Beside the folder that a file is in", "From": "Beside the app that something was copied from", "Last opened": "Beside the time when a file was opened last", "Changed": "Beside the time when a file was changed last", "Dimensions": "Beside the width and height of an image",
    "Fills in": "Beside what a snippet fills in on its own, such as the date", "Characters": "Beside how many characters a text has", "Words": "Beside how many words a text has", "Color": "Beside a color that was copied", "Until Bloodcast quits": "Beside Pinned: how long it stays",
    "Function": "The fn key, read aloud", "Control": "The Control key, read aloud", "Option": "The Option key of a Mac, read aloud", "Shift": "The Shift key", "Command": "The kind of a result: a command", "Tab": "The Tab key", "Back Tab": "Shift and Tab, read aloud",
    "Return": "The Return key of a Mac", "Enter": "The Enter key", "Escape": "The Esc key, read aloud", "Delete": "The backspace key of a Mac, read aloud", "Forward Delete": "The key that deletes to the right, read aloud", "Clear": "The button beside: Clear history",
    "Home": "The Home key, read aloud", "End": "The End key, read aloud", "Power": "The power key, read aloud", "Space": "The space bar", "Help": "The Help key, read aloud",
    ", ticked": "Read aloud after the name of a menu item that has a check mark", "answer": "Read aloud after the answer to a sum", "This item": "In place of the name of a menu item, at the start of: … is not in the menus any more",
    "Tick Off": "Puts a check mark at an item of a to-do list in a note", "Add to It": "Adds a line to the note", "Note": "The kind of a result", "Folder": "The kind of a result", "Snippet": "The kind of a result: a short text that is kept to be pasted again. Use the word that text expanders use", "Snippets": "Short texts that are kept to be pasted again",
    "Link": "The kind of a result: a web address", "Links": "Web addresses", "App": "The kind of a result", "Timer": "The kind of a result", "Alarm": "The kind of a result: rings at a time of the day", "Shortcut": "A keyboard shortcut", "Shortcuts": "Keyboard shortcuts, a page of Settings",
    "Shell": "Beside a command that runs in the shell", "System action": "The kind of a result, such as Lock Screen", "Window": "The kind of a result: an open window", "Port {1}": "A network port: Port 3000", "Ports {1}": "Network ports: Ports 3000, 8080",
    "By Memory": "An order for the list of processes: those with the most memory first", "By Processor": "An order: those that keep the processor busiest first", "By Port": "An order: by the number of the port that they listen on",
    "Fourth": "A quarter of the screen, for a window", "Center": "Moves the window to the middle of the screen", "Restore": "Gives a window the place and size back that it had before", "Maximize": "Makes a window fill the screen", "First Fourth": "The first of four columns of the screen", "First Third": "The first of three columns of the screen", "First Two Thirds": "The first two of three columns of the screen",
    "Center Half": "The middle half of the screen's width", "Left Half": "Puts the window into the left half of the screen", "Next Display": "Moves the window to the next screen",
    "Moved to the Trash": "Use the word that the system has for the Trash", "Reloaded": "Said once the user's files are read again", "Automatic": "The size, look or language that the system has", "Same as the system": "The language that the system has", "General": "A page of Settings", "Clipboard": "A page of Settings", "About": "A page of Settings: about Bloodcast",
    "Answers": "A heading for examples of what can be typed: sums, units, dates", "Notes and texts": "A heading for examples of what can be typed", "Web": "A heading for examples of what can be typed", "More": "A heading for examples of what can be typed", "Did you mean": "A heading above results that are close to what was typed", "Look elsewhere": "A heading above web searches, when nothing was found",
    "Suggestions": "A heading above what is used most", "Everything": "Shows all kinds", "Signs": "A section of emoji: arrows, hearts, warning signs", "Letters": "A section of symbols: Greek and accented letters", "Math": "A section of symbols", "Shapes": "A section of symbols", "Keyboard": "A section of symbols: ⌘ ⌥ ⇧",
    "What is left to pay. Also tips and split bills": "Beside the example: 80 - 20%", "About 150 units. An amount alone does it too": "Beside the example: 500 km to mi", "Rings when it is up": "Beside the example: timer 10m", "Also alarm 7am, and other days": "Beside the example: alarm. alarm 7am is typed in English, and in Chinese as 闹钟7点",
    "Counts on top of the search": "Beside the example: stopwatch. It counts above the results", "The display stays on until then": "Beside the example: keep awake until 6pm", "Also my ip, disk space and uptime": "Beside the example: battery. my ip, disk space and uptime are typed in English: leave them", "Also lowercase, snake case, base64 and url encode": "Beside an example. The words are typed in English: leave them",
    "Also pin 4, uuid, random 1-100 and flip a coin": "Beside an example. pin 4, uuid, random 1-100 and flip a coin are typed in English: leave them", "Moves the window. Also thirds, quarters and maximize": "Beside the example: left half", "What listens there. Also kill port 3000": "Beside the example: port 3000. kill port 3000 is typed in English: leave it",
    "Searches one website. Also wiki, maps and more": "Beside the example: yt lo-fi. wiki and maps are typed in English: leave them", "Also hide and restart, for any app that runs": "Beside the example: quit. hide and restart are typed in English: leave them", "Try an app name, 20% of 150, or 500 km to mi": "What can be typed: 20% of 150 and 500 km to mi are typed in English: leave them",
    "Keeps it as a note": "Beside an example", "Finds it in what you copied": "Beside an example: it looks through what was copied", "Finds it by what it means": "Beside an example: it finds an emoji by its meaning", "What came in last": "Beside the example: downloads. The newest files", "Goes through your folders, with Tab into one": "Beside the example: ~/. The Tab key goes into a folder",
    "It is there now": "Instead of a folder to move a file to: the file is in this folder already", "Without {1}": "Beside a new name for a file: it loses its ending. {1} is the ending, such as .pdf", "Yours: {1}": "What the user has under this name, beside what the import has", "In the file: {1}": "What the import has under this name",
    "Keep Mine": "Of two texts with one name, keep the user's own", "Use the File’s": "Of two texts with one name, take the one from the imported file. Keep it short", "Different Choices": "Not the same choice for every name", "For every name that is taken": "Beside a choice: what to do with all names that are there already", "New": "It will be imported", "Left out": "It will not be imported", "Already there": "It is there already and stays",
    "Comes in as “{1}”": "It is imported under this name", "Import {1}": "A button. {1} is how many", "Not brought over: {1}.": "What the import leaves out", "{1} is not target, tab, alias, tab, shortcut": "A line of a file is wrong: it should have these three things with tabs between. {1} is the place: bindings.tsv: line 3",
    "Off until macOS allows it, like window commands and media keys": "Beside the switch for pasting into other apps", "Starts hidden, ready for the shortcut": "Beside the switch for opening at login", "A bolt that opens Bloodcast, a view or Settings": "Beside the switch for the lightning bolt in the menu bar",
    "What you use most comes first": "A setting", "In your files": "A heading: problems in the files of the user", "In use": "Shows only what has an alias or a shortcut", "Record": "A button: click it, then press the keys of a new shortcut. Keep it short", "Type a Shortcut": "In place of Record while it waits for the keys. Keep it short",
    "Made in Blood": "Blood is the programming language that Bloodcast is written in: leave the word Blood", "Features": "A page of Settings", "Pages": "Read aloud: the list of pages in Settings", "MIT licensed": "MIT is the name of the license", "So far": "Beside the answer to an unfinished sum", "{1} each": "Beside a bill that was split: what each person pays",
    "Tax {1}": "{1} is an amount of money", "Tip {1}": "What is given to a waiter. {1} is an amount of money", "Total {1}": "{1} is an amount of money", "You save {1}": "What a discount takes off the price", "{1} less": "How much lower an amount is, such as 20% less", "{1} more": "How much higher an amount is, such as 20% more", "If {1} is a discount": "Beside an answer: the price if 19% are taken off it", "If {1} is tax already in the price": "Beside an answer: the price without the 19% tax that it includes", "No change": "The two amounts are the same", "{1} of it is {2}": "20% of it is 30",
    "Up {1}": "When a timer rings: Up at 5:00 PM, or Up tomorrow at 9:00 AM", "{1} Timer": "{1} is a length: 10 Minute Timer", "{1} left": "How much time a timer has left", "{1} ago": "{1} is a length of time: 3 days ago", "in {1}": "{1} is a length of time: in 3 days", "In {1}": "The same at the start", "{1}:{2} minutes per {3}": "How fast someone runs: 5:00 minutes per km",
    "Since {1}{2}": "How long a time is, such as: Since March 4, 2026 · 9 months. {2} brings its own dot and spaces, or is empty", "On since {1}": "Since when the computer runs", "{1} in use": "Memory that is in use", "Of {1} · {2}": "Of 16 GB · 40%", "Of {1} · {2} used": "Of 500 GB · 40% used", "{1} free": "How much room a disk has", "Websites see another one": "Beside the computer's address: websites see another address",
    "Go Back": "A key that goes back", "Go In": "A key that goes into the folder", "Go Up": "A key that goes to the folder above", "Next Part": "A key that goes to the next part of the notes", "Actions": "What can be done with the result: opens a menu", "New versions": "A setting: whether Bloodcast looks for new versions",
    "Focus": "The macOS feature, by the name that macOS gives it", "Displays": "The page of System Settings", "Sharing": "The page of System Settings", "Appearance": "The page of System Settings", "Storage": "The page of System Settings", "Control Center": "The page of System Settings, by the name that macOS gives it", "Stopwatch goes on from {1}": "{1} is a time such as 1:05",
    "Pick Color": "Picks a color from anywhere on the screen", "Staying awake": "The computer does not go to sleep on its own", "Keep Awake": "Keeps the computer from going to sleep on its own", "It can sleep again": "The computer goes to sleep on its own again", "Nothing keeps it awake": "Bloodcast did not keep the computer awake", "Stop Keeping Awake": "Lets the computer go to sleep on its own again",
    "Welcome": "A heading", "As in the Dock": "The look of the icon", "Tinted": "A look of the icon: in one color", "Load Theirs": "A button: take what the other app wrote into the file", "None": "There is no shortcut", "Pause": "A button: pause the stopwatch", "Resume": "A button: let the stopwatch go on", "Mobile Bookmarks": "A folder of a browser: use the name that Chrome gives it", "Other Bookmarks": "A folder of a browser: use the name that Chrome gives it",
    "Undo": "A button: undo the import", "See-through glass": "A setting: how clear the window is", "Something reads wrong?": "A row in Settings, beside a button to help with the translation", "Help Improve It": "A button: leads to the file with the translation", "This translation was made by a computer, and nobody who speaks the language has checked it yet": "Honest and plain, it stands in Settings under the language",
    "The app": "In place of the name of an app: The app does not answer", "The terminal": "In place of a name: The terminal did not open", "Your desktop": "The desktop environment of Linux, such as GNOME",
    "Before it, {1} you can undo": "Follows: 3 snippets. {1} is: 2 more imports", "Translate “{1}”{2}": "{2} is empty or the English words for a language, such as: to German",
    "{1}, User": "Beside the folder of the user", "{1} {2}, Script": "Beside a script of the user", "{1}: line {2}": "The place of a mistake: bindings.tsv: line 3", "{1}, {2} of {3}": "The name of a script and how many of its questions are asked", "{1}, and {2} more": "A mistake in a file, and how many more there are",
}
# What is made up in a way that this script can't see, with a remark for those who translate it.
MORE = [
    # The same English with two meanings, see `Tongue.meant`.
    *[("on " + day, "", "In a sentence, before a time: … on " + day + " at 5:00 PM. With the word and the ending that your language needs") for day in "Monday Tuesday Wednesday Thursday Friday Saturday Sunday".split()],
    ("UPPERCASE", "", "What the letters of a text can be turned into. In large letters, where your script has those"), ("lowercase", "", "What the letters of a text can be turned into. In small letters, where your script has those"),
    ("Video: {1}", "v", ""), ("Shortcuts (app)", "", "Apple’s Shortcuts app and what is made in it, by the name that Apple gives it. The words in brackets only tell this one apart from keyboard shortcuts: leave them out"),
    ("Shortcut (app)", "", "One that was made in Apple’s Shortcuts app. Leave the words in brackets out"),
    ("Restart now?", "", "Asks before the computer restarts"), ("Shut down now?", "", "Asks before the computer is turned off"), ("Log out now?", "", "Asks before the user is logged out"),
    ("Quit All Other Apps now?", "", ""), ("Quit All Apps now?", "", ""), ("Run {1} now?", "v", "{1} is a command of the user's"), ("Open {1} now?", "v", ""), ("Quit {1} now?", "v", "{1} is an app"), ("Stop {1} now?", "v", "{1} is a program or a timer"),
    ("Help (menu)", "", "The Help menu in the menu bar of a Mac, as Apple names it. Leave the words in brackets out"),
    ("Edit (menu)", "", "The Edit menu in the menu bar of a Mac, as Apple names it. Leave the words in brackets out"),
    ("Window (menu)", "", "The Window menu in the menu bar of a Mac, as Apple names it. Leave the words in brackets out"),
    ("Clear (look)", "", "A look of the icon: see-through. Leave the words in brackets out"),
    ("Length", "", "How long a sound or a video is, beside a time such as 3:25"), ("Pages (fact)", "", "How many pages a document has, beside a number. Leave the words in brackets out"),
    ("Clear (key)", "", "The Clear key of a number pad, read aloud. Leave the words in brackets out"),
    ("Command (key)", "", "The Command key of a Mac, read aloud. Leave the words in brackets out"),
    ("Search (page)", "", "The name of a page of Settings and of its search field. Leave the words in brackets out"),
    ("Done (button)", "", "The last button of the setup: it closes that. Leave the words in brackets out"),
    ("Open (windows)", "", "A heading above the windows that are open. Leave the words in brackets out"),
    ("Light (skin)", "", "A skin tone for emoji. Leave the words in brackets out"), ("Dark (skin)", "", "A skin tone for emoji. Leave the words in brackets out"),
    ("Microphone on", "", ""), ("Microphone off", "", ""), ("Sound on", "", ""), ("Sound off", "", ""),
    ("On this Mac", "", ""), ("On this computer", "", ""), ("Resetting", "", ""),
    ("{1} days left in {2}", "nn", "Days left in a year"),
    ("in {1} days", "n", "When something is, seen from now"), ("in {1} weeks", "n", "The same"), ("in {1} months", "n", "The same"), ("in {1} years", "n", "The same"), ("in {1} hours", "n", "The same"),
    ("in {1} minutes", "n", "The same"), ("in {1} seconds", "n", "The same"), ("in {1} weekdays", "n", "The same"),
    ("birthday today", "", "After “Born Friday, March 4, 2026 · ”"), ("next birthday {1}", "t", "The same. {1} says when, such as: in 3 days"),
    ("same time as here", "", "After the name of a city"), ("{1} ahead", "t", "How far the time in a city is ahead of here, such as: 3 hours ahead"), ("{1} behind", "t", "The same, behind"),
    ("Here", "", ""), ("here", "", ""), ("No difference", "", "Between the times in two cities"), ("{1} has the same time as {2}", "vt", "Two cities"),
    ("Here is ahead of {1} now", "v", "The time here is, of another city"), ("Here is behind {1} now", "v", "The same"), ("{1} is ahead of {2} now", "vv", "The same for two cities"), ("{1} is behind {2} now", "vv", "The same"),
    ("In {1}, when it is {2} here", "vv", "Below the time in a city"), ("Here, when it is {1} in {2}", "vv", "Below the time here"), ("In {1}, when it is {2} in {3}", "vvv", "Below the time in a city"),
    ("Text copied", "", ""), ("Name copied", "", ""), ("Paths copied", "", ""), ("Path copied", "", ""), ("Link copied", "", ""), ("Command copied", "", ""), ("Process ID copied", "", ""), ("Unicode Number copied", "", ""), ("Time copied", "", ""),
    ("{1} of {2}", "nn", "The place in a list, for those who hear it read"), ("{1} bytes", "n", ""), ("{1} characters", "n", ""), ("{1} words", "n", ""), ("{1} files: {2}", "nv", "Copied files and their names"),
    ("running", "", "A stopwatch, for those who hear it read"), ("running for {1}", "t", "The same"), ("paused at {1}", "t", "The same"),
    ("and", "", "Between two things: Stopped Mail and Notes"),
    ("on {1} at {2}", "mv", "When a timer is up: on Friday at 5:00 PM. {1} is your text for: on Friday, with its word for on, so don’t write that one here"), ("tomorrow at {1}", "v", ""), ("today at {1}", "v", ""), ("at {1}", "v", "When a timer is up: at 5:00 PM"),
    ("{1} can’t be read, so it is left alone", "v", "A file of the user, such as settings.txt"),
    ("{1} AM", "v", "A time before noon, for people whose system does not write 17:00"), ("{1} PM", "v", "A time after noon"),
]
# Dates. {1} is the day of the week, {2} the month, {3} the day and {4} the year. The second one has the day first, for people
# whose system writes it so: another language has one way.
DATES = [("{2} {3}", "{3} {2}", "March 4 or Mar 4"), ("{2} {4}", "{2} {4}", "March 2026"), ("{2} {3}, {4}", "{3} {2} {4}", "March 4, 2026"), ("{1}, {2} {3}, {4}", "{1}, {3} {2} {4}", "Friday, March 4, 2026")]
# What `counted`, `count_of` and `count_ago` are called with by another name than the word itself.
COUNTED = "year month week day hour minute second weekday".split()

STRING = re.compile(r'"((?:[^"\\]|\\.)*)"')


def literals(src):
    """Every string in Blood code: what stands before it, the definition it is in with the remark above that, and its parts."""
    out, where, n = [], ["", ""], len(src)

    def string(i, line):
        parts, text, start = [], "", i
        i += 1
        while src[i] != '"':
            c = src[i]
            if c == "\\":
                e = src[i + 1]
                if e == "u":
                    end = src.index("}", i)
                    text += chr(int(src[i + 3 : end], 16))
                    i = end + 1
                    continue
                text += {"n": "\n", "t": "\t", "0": "\0"}.get(e, e)
                i += 2
            elif c == "$" and src[i + 1] == "$":
                text += "$"
                i += 2
            elif c == "$" and src[i + 1] == "{":
                start = j = i + 2
                depth = 1
                while depth:
                    if src[j] == '"':
                        j = string(j, line)
                        continue
                    depth += {"{": 1, "}": -1}.get(src[j], 0)
                    j += 1
                parts += [text, (src[start : j - 1],)]
                text, i = "", j
            elif c == "$" and (m := re.compile(r"\$([a-zA-Z_]\w*)").match(src, i)):
                parts += [text, (m.group(1),)]
                text, i = "", m.end()
            else:
                text += c
                i += 1
        out.append((src[max(0, start - 12) : start], where[0], where[1], parts + [text]))
        return i + 1

    i, remark = 0, ""
    while i < n:
        c = src[i]
        if src.startswith("//", i):
            end = src.find("\n", i)
            if src.startswith("///", i):
                remark = (remark + " " + src[i + 3 : end].strip()).strip() if i == 0 or src[i - 1] == "\n" else remark
            i = n if end < 0 else end
        elif c == "'" and (m := re.compile(r"'(\\.|[^\\'])'").match(src, i)):
            i = m.end()
        elif c == '"':
            i = string(i, src.count("\n", 0, i) + 1)
        elif c == "\n":
            if m := re.compile(r"\n(?:pub |priv )?(?:fn|const) ([A-Za-z_][\w.]*)").match(src, i):
                where[:] = [m.group(1), remark]
            if i + 1 < n and not src.startswith("\n///", i):
                remark = ""
            i += 1
        else:
            i += 1
    return out


NUMBER = re.compile(r"""(?x) \.len\(\) | ^\(?-?(n|many|days|hours|level|code|percent|number|port|year|i|y|n64|signs|chars|words|most|pins|skipped\[0\])$ | _number\( | ^MAX_ | \.code$ | \.(day|year|share|kept|count|pid|unread|code|w|h|percent)$ |
    \+\ 1u64$ | -\ 1u64$ | ^minutes | ^grouped\( | \.to_[iu]64\(\)$ | %\ 1\d\ *$ | /\ 10+(u64)?$ """)
OURS = re.compile(r"""(?x) " | \b\w*(label|title|_text|_words|_name|when_up|away|far|from_today|counting|joined|counted|count_of|time_of_day|press|enter|takes|note|theme)\( | ^(named|verb|what|does|when|until|how|kind|month|weekday|lead|while|told|length|said|much|more|stopped|diff|kinds|state|left|time)$""")
THEIRS = re.compile(r"""(?x) (size_text|head_of|file_name|own_folder|target_name|shell_quoted|plain_name|name_key|url_encode|menus_owner_x)\( | \.title\.clone | item\.title | \.name\b""")


def hole(expression):
    """What stands in a gap: `n` a number, `t` words that are translated too, `v` something of the user's."""
    e = expression.strip()
    if re.search(r"(month|MONTH_NAMES|weekday_name)", e):
        return "m"
    if NUMBER.search(e) and '"' not in e:
        return "n"
    if '"' not in e and THEIRS.search(e):
        return "v"
    return "t" if OURS.search(e) else "v"


class Text:
    def __init__(self, english, holes, gaps):
        self.english, self.holes, self.gaps = english, holes, gaps
        self.places, self.notes, self.one, self.other = [], [], None, None


def permissions():
    """What macOS says when it asks the user for a permission: the key in Info.plist and the English."""
    return re.findall(r"<key>(NS\w+UsageDescription)</key><string>(.*?)</string>", open(os.path.join(ROOT, "scripts/make-app.sh"), encoding="utf-8").read())


def tongues():
    """The languages that `translate good morning to german` knows, as the row about it writes them."""
    known = re.search(r'LANGUAGES: str = "([^"]+)"', open(os.path.join(ROOT, "src/answers/sites.blood"), encoding="utf-8").read())
    return {pair.split("=")[0].title(): pair.split("=")[1] for pair in known.group(1).split("|")}


def texts():
    """Every text that people see, by its English, in the order of the code."""
    found = {}
    for english, holes, note in MORE:
        t = found[english] = Text(english, holes, ["such as 3" if h == "n" else "such as 3 days" if h == "t" else "" for h in holes])
        t.places.append("scripts/texts.py")
        t.notes += [note] if note else []
    for english, other, sample in DATES:
        t = found[english] = Text(english, "tmnn", ["the day of the week", "the month", "the day", "the year"])
        t.places, t.notes, t.other = ["dates.blood"], ["A date: " + sample], other
    for month in "January February March April May June July August September October November December".split():
        t = found["of " + month] = Text("of " + month, "", [])
        t.places, t.notes = ["dates.blood"], [month + " as it is written in a date with a day, where your language bends it"]

    def add(english, holes, gaps, place, note):
        lead, tail = re.match(r"\s*(?:· )?", english).group(0), re.search(r"(?: ·)?\s*$", english).group(0)
        if len(lead) + len(tail) >= len(english):
            return
        english = english[len(lead) : len(english) - len(tail)]
        for old, new in [(k, f"{{{i + 1}}}") for i, k in enumerate(re.findall(r"\{\d+\}", english))]:
            english = english.replace(old, new, 1)
        if english in WHOLE:
            at, words = WHOLE[english]
            for word in words:
                if at == 0:
                    add(word, "t" * 4, [""] * 4, place, note)
                elif "{1}" in word:
                    add(english.replace(f"{{{at}}}", word), "n", ["the number of a port"], place, note)
                else:
                    add(english.replace(f"{{{at}}}", word), holes[: at - 1] + holes[at:], gaps[: at - 1] + gaps[at:], place, note)
            return
        t = found.setdefault(english, Text(english, holes, gaps))
        if place not in t.places:
            t.places.append(place)
        if note and note not in t.notes:
            t.notes.append(note)

    for path in sorted(glob.glob(os.path.join(ROOT, "src/*/*.blood")), key=os.path.basename):
        name = os.path.basename(path)
        if name in NOT_THESE:
            continue
        src = open(path, encoding="utf-8").read()
        for m in re.finditer(r'\b(counted|count_of|count_ago)\((?:[^()"]|\([^()]*\))*, "([a-z ]+)"\)', src):
            word = m.group(2)
            add("{1} " + word + "s" + (" ago" if m.group(1) == "count_ago" else ""), "n", ["the number"], name, "")
        if name in ("dates.blood", "clips.blood"):
            for word in COUNTED[: None if name == "dates.blood" else -1]:
                add("{1} " + word + "s", "n", ["the number"], name, "")
                add("{1} " + word + "s ago", "n", ["the number"], name, "")
        for before, define, remark, parts in literals(src):
            # What else finds a window command stands behind its symbol. It is looked for as it is, and never shown.
            if SKIP.match(f"{name}:{define}") or before.endswith(("also: ", "words: ", "key: ")) or (define == "window_commands" and before.endswith('", ')):
                continue
            pieces = [parts]
            if any("\t" in p for p in parts if isinstance(p, str)) or define in ("MONTH_NAMES", "WEEKDAY_NAMES"):
                # Rows of a menu, or a list of words.
                pieces = [[w] for p in parts if isinstance(p, str) for w in re.split(r"[\t\n ]" if "NAMES" in define else r"[\t\n]", p)]
            for piece in pieces:
                english, holes, gaps = "", "", []
                for p in piece:
                    if isinstance(p, tuple):
                        gaps.append(p[0])
                        holes += hole(p[0])
                        english += f"{{{len(gaps)}}}"
                    else:
                        english += p
                plain = re.sub(r"\{\d+\}", "", english).strip()
                bare = re.sub(r"\{(\d+)\}", r"{\1}", english).strip(" ·")
                if not re.search(r"[A-Za-z]{2}", plain) or NAMES.match(english.strip()) or len(english) > 400:
                    continue
                capital = plain.startswith("macOS ") or re.match(r"[^A-Za-z]*[A-Z]", plain) and not re.match(r"^\W*[a-z]", plain)
                if not capital and bare not in SMALL and not (gaps and " " in plain.strip() and english.startswith(("{", "“{"))):
                    continue
                add(english, holes, gaps, f"{name}", remark)
    for path in sorted(glob.glob(os.path.join(ROOT, "native/*/*.[cm]")) + glob.glob(os.path.join(ROOT, "native/*/*.inc"))):
        for m in re.finditer(r'\bW\(@?"((?:[^"\\]|\\.)*)"\)', open(path, encoding="utf-8").read()):
            add(m.group(1).replace('\\"', '"'), "v" * 4, ["a name or a problem"] * 4, os.path.relpath(path, ROOT), "")
    for line in open(os.path.join(ROOT, "src/answers/currency.blood"), encoding="utf-8").read().split('MONEY_NAMES: str = """\n')[1].split('\n"""')[0].split("\n"):
        # Unicode, where the other names are from, has none for three of the pounds.
        if "|" in line and not NAMES.match(line.split("|")[1]):
            add(line.split("|")[1], "", [], "currency.blood", "A currency, after an amount of it")
    for _, english in permissions():
        add(english, "", [], "scripts/make-app.sh", "Said by macOS when it asks for the permission")
    # Texts that differ in a number only are one, with a form for each kind of number.
    for english, t in list(found.items()):
        m = re.search(r"\{(\d+)\} ([a-z]+ )?(?!this\b)([a-z]+?)s\b", english)
        if m and t.holes[int(m.group(1)) - 1 : int(m.group(1))] == "n":
            word = {"ie": "y"}.get(m.group(3)[-2:], "" if m.group(3).endswith("sse") else None)
            single = m.group(3)[:-2] + word if word else m.group(3)[:-1] if word == "" else m.group(3)
            if re.match(r"\{1\} (has|is) ", english):
                continue
            t.one = english[: m.start()] + f"{{{m.group(1)}}} {m.group(2) or ''}{single}" + english[m.end() :].replace("are ", "is ", 1)
            t.count = int(m.group(1))
            said = t.one.replace(f"{{{m.group(1)}}}", "1")
            for other in (said, t.one):
                if other in found and other != english:
                    t.notes += found.pop(other).notes
    for name in tongues():
        t = found.setdefault(name, Text(name, "", []))
        t.places, t.notes = ["sites.blood"], ["The language, as in: translate good morning to " + name.lower()]
    return found


# --- gettext files

def quoted(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n").replace("\t", "\\t") + '"'


def unquoted(text):
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m.group(1), m.group(1)), text)


class Entry:
    def __init__(self):
        self.remarks, self.flags, self.id, self.plural, self.said = [], set(), "", None, []


def read_po(path):
    """The head of a file and its texts by their English. `fuzzy` marks one that nobody has checked."""
    head, entries, e, at = {}, {}, Entry(), None

    def done():
        if e.said:
            if e.id:
                entries[e.plural or e.id] = e
            else:
                head.update(l.split(": ", 1) for l in e.said[0].split("\n") if ": " in l)

    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if not line.strip() or (line.startswith("#") and e.said) or (line.startswith("msgid ") and e.said):
            done()
            e, at = Entry(), None
        if line.startswith("#~"):
            continue
        if line.startswith("#,"):
            e.flags |= {f.strip() for f in line[2:].split(",")}
        elif line.startswith("# "):
            e.remarks.append(line[2:])
        elif m := re.match(r'(msgid|msgid_plural|msgstr)(?:\[(\d)\])? "(.*)"$', line):
            at = m.group(1)
            text = unquoted(m.group(3))
            if at == "msgid":
                e.id = text
            elif at == "msgid_plural":
                e.plural = text
            else:
                e.said.append(text)
        elif line.startswith('"'):
            text = unquoted(line[1:-1])
            if at == "msgid":
                e.id += text
            elif at == "msgid_plural":
                e.plural += text
            else:
                e.said[-1] += text
    done()
    return head, entries


def meant(t):
    """What a translator should know about a text."""
    out = []
    for note in [ABOUT[t.english]] if t.english in ABOUT else t.notes[:1]:
        out.append("#. " + re.sub(r"\s+", " ", note)[:300])
    for i, gap in enumerate(t.gaps):
        # A number needs no words, and neither does a name that is plain from the text.
        if f"{{{i + 1}}}" in t.english and t.holes[i] != "n" and gap.strip():
            kind = {"n": "a number", "t": "words that are translated as well", "m": "a month or a weekday", "v": "a name or a text of the user’s, left as it is"}[t.holes[i]]
            out.append(f"#. {{{i + 1}}} is {kind}: {re.sub(chr(10), ' ', gap)[:120].rstrip()}")
    return out


def write_po(code, all_texts, old):
    name, english_name, rule = LANGUAGES[code]
    forms, formula = RULES[rule]
    out = [f"# {name} ({english_name})", "# Translated with the help of AI. A text marked fuzzy has not been checked by someone who speaks the language:",
        "# take that word away once you did, or correct the text.", 'msgid ""', 'msgstr ""', quoted("Project-Id-Version: Bloodcast\n"),
        quoted(f"Language: {code}\n"), quoted("MIME-Version: 1.0\n"), quoted("Content-Type: text/plain; charset=UTF-8\n"), quoted("Content-Transfer-Encoding: 8bit\n"),
        quoted(f"Plural-Forms: nplurals={forms}; plural={formula};\n"), ""]
    for t in all_texts.values():
        was = old.get(t.english)
        said = was.said if was and len(was.said) == (forms if t.one else 1) else [""] * (forms if t.one else 1)
        out += [f"# {r}" for r in (was.remarks if was else [])] + meant(t)
        if was and "fuzzy" in was.flags and any(said):
            out.append("#, fuzzy")
        if t.one:
            out += ["msgid " + quoted(t.one), "msgid_plural " + quoted(t.english)] + [f"msgstr[{i}] {quoted(s)}" for i, s in enumerate(said)]
        else:
            out += ["msgid " + quoted(t.english), "msgstr " + quoted(said[0])]
        out.append("")
    with open(os.path.join(FOLDER, code + ".po"), "w", encoding="utf-8") as f:
        f.write("\n".join(out))


def codes():
    return sorted(os.path.basename(p)[:-3] for p in glob.glob(os.path.join(FOLDER, "*.po")))


# --- What the app reads

def packed_key(t, english):
    return re.sub(r"\{(\d+)\}", lambda m: "\1" + t.holes[int(m.group(1)) - 1] + m.group(1), english).replace("\n", "\\n")


def pack(to):
    """`texts` has the English texts, those with gaps last and the longest of them first. Each language has a line for each
    of them, and before that one about itself."""
    os.makedirs(to, exist_ok=True)
    rows = []
    for t in texts().values():
        if t.one:
            rows.append((t.one.replace(f"{{{t.count}}}", "1"), t, True))
        rows.append((t.english, t, False))
        if t.other and t.other != t.english:
            rows.append((t.other, t, False))
    rows.sort(key=lambda r: (bool(re.search(r"\{\d+\}", r[0])), -len(re.sub(r"\{\d+\}", "", r[0])), r[0]))
    with open(os.path.join(to, "texts"), "w", encoding="utf-8", newline="") as f:
        for english, t, one in rows:
            # A text for the number one says so, and which gap has the number that others depend on.
            f.write(f"{'1:' if one else ''}{t.count if t.one else 0}\t{packed_key(t, english)}\n")
    for code in codes():
        head, entries = read_po(os.path.join(FOLDER, code + ".po"))
        name, _, rule = LANGUAGES[code]
        checked = sum("fuzzy" not in e.flags and bool(e.said[0]) for e in entries.values()) * 10 >= len(entries) * 9
        with open(os.path.join(to, code), "w", encoding="utf-8", newline="") as f:
            f.write(f"{name}\t{int(code in RIGHT_TO_LEFT)}\t{rule}\t{int(checked)}\t{int(code not in SHORT)}\n")
            for english, t, one in rows:
                e = entries.get(t.english)
                said = e.said if e else []
                f.write("\x1f".join(said if all(said) else []).replace("\n", "\\n") + "\n")
    for path in [os.path.join(FOLDER, "pinyin"), os.path.join(FOLDER, "romaji")] + glob.glob(os.path.join(FOLDER, "emoji.*")):
        shutil.copy(path, to)
    with open(os.path.join(to, "languages"), "w", encoding="utf-8", newline="") as f:
        for code in codes():
            f.write(f"{code}\t{LANGUAGES[code][0]}\n")


def pack_permissions(to):
    """The same texts in the files where macOS looks for them, one folder for each language."""
    for code in ["en"] + codes():
        entries = {} if code == "en" else read_po(os.path.join(FOLDER, code + ".po"))[1]
        folder = os.path.join(to, code + ".lproj")
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "InfoPlist.strings"), "w", encoding="utf-8", newline="") as f:
            for key, english in permissions():
                e = entries.get(english)
                f.write(f"{quoted(key)} = {quoted(e.said[0] if e and e.said[0] else english)};\n")


# --- Checking

def problems(code, all_texts):
    out = []
    head, entries = read_po(os.path.join(FOLDER, code + ".po"))
    forms = RULES[LANGUAGES[code][2]][0]
    for t in all_texts.values():
        e = entries.get(t.english)
        if not e or not all(e.said):
            out.append(f"missing: {t.english}")
            continue
        if len(e.said) != (forms if t.one else 1):
            out.append(f"{len(e.said)} forms, not {forms}: {t.english}")
        for i, said in enumerate(e.said):
            want, got = sorted(re.findall(r"\{\d+\}", t.english)), sorted(re.findall(r"\{\d+\}", said))
            # The form for exactly one or two may say it in words.
            if set(got) - set(want) or (set(want) - set(got) and not (t.one and set(want) - set(got) == {f"{{{t.count}}}"})):
                out.append(f"placeholders: {t.english} -> {said}")
            if said != said.strip() or ("  " in said) != ("  " in t.english):
                out.append(f"spaces: {t.english} -> {said}")
            if t.english[-1] in ".…?" and said[-1] not in ".…?。？．؟।۔;" and code != "th":
                out.append(f"ends differently: {t.english} -> {said}")
            for word in ("Bloodcast", "Tesseract", "GitHub", "commands.tsv", "Frankfurter"):
                if word in t.english and word not in said:
                    out.append(f"lost {word}: {t.english} -> {said}")
    return out


def main(args):
    if args[:1] == ["collect"]:
        every = texts()
        for code in codes():
            write_po(code, every, read_po(os.path.join(FOLDER, code + ".po"))[1])
        print(len(every), "texts,", len(codes()), "languages")
    elif args[:1] == ["add"] and len(args) == 2 and args[1] in LANGUAGES:
        write_po(args[1], texts(), {})
    elif args[:1] == ["check"]:
        every, bad = texts(), 0
        for code in args[1:] or codes():
            found = problems(code, every)
            bad += len(found)
            for line in found:
                print(f"{code}: {line}")
        print(f"{bad} problems")
        return bad > 0
    elif args[:1] == ["pack"] and len(args) == 2:
        pack(args[1])
    elif args[:1] == ["permissions"] and len(args) == 2:
        pack_permissions(args[1])
    elif args[:1] == ["list"]:
        for t in texts().values():
            print(t.holes.ljust(3), t.one or "", "|" if t.one else "", t.english)
    else:
        print(__doc__)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
