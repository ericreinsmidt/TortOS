# TortOS guide

The [README](../README.md) keeps each topic short. This is the long version:
every control, menu row and setting, and the reasons behind them.

## Installing

The [TortOS Installer](https://github.com/ericreinsmidt/TortOS-Installer/releases/latest)
does all of this for either device. By hand, each device's card is a disk
image written over the whole card, as the [README](../README.md#install) says.

The image is [plastron](https://github.com/ericreinsmidt/plastron), the small
Linux both devices run TortOS on: a boot partition and the system itself,
read-only, and on the Brick a small partition for what the system keeps, like
the Bluetooth pairings. The first boot turns the rest of the card into TORTOS,
an exFAT partition, and puts TortOS on it. That is where games, music, saves
and settings go, and the part a computer opens.

A card with nothing on it yet opens on a welcome rather than an empty shelf.
It offers Down To The Wire and Over The Hare, the two ways to put games and
music on the card without taking it out, each ready once it can work: a
computer on the USB cable, or Wi-Fi joined. A Pixel 2 without a Wi-Fi adapter
offers only the cable. It goes once the shelf has something on it.

Nothing is written to the device itself. The Brick starts from the card ahead
of its own system, so **taking the card out is enough to get the stock system
back**; [Undoing it](#undoing-it) has the rest.

Copying from macOS leaves `._name` metadata files beside everything, and a Mac
or a PC leaves a few files and folders of its own on any card it opens.
TortOS clears them away a few seconds after every start: `._` files,
`.DS_Store`, `Thumbs.db` and `desktop.ini` anywhere on the card, and
`.Trashes`, `.Spotlight-V100`, `.fseventsd` and `.TemporaryItems` at its top.
That includes a Mac's trash for the card, so a file moved to the Trash from
the card is gone for good once the device starts. Until then they are
harmless: the launcher skips every name beginning with a dot, so they never
show up as games.

Building it yourself instead is in [building.md](building.md).

BIOS files go **loose in `Bios/`**, not in a folder per system - that directory
is handed to the core as its system directory, and a core asks for a filename
inside it:

```
Bios/syscard3.pce             TurboGrafx-16 CD games (.chd, .cue, .m3u ...)
```

That one is required: a PC Engine CD will not start without it, and TortOS says
so by name rather than letting the core refuse the disc. HuCards on the same
shelf need nothing and are unaffected.

Nothing else on the shelf needs a BIOS. mGBA has a built-in one, so Game Boy
Advance runs without the real thing; if you want the original it is
`Bios/gba_bios.bin`, and the difference is the boot animation.

The consoles on the shelf come from `systems.cfg`, so the list in the README is
the shipped one rather than a fixed one: a line removed from the config takes
its shelf with it, and a system whose folder is empty is hidden until there is
something in it.

### Undoing it

On the Brick, take the card out: TortOS writes nothing to the device, so its
own system starts as it always did. On the Pixel 2 the card is the system, and
another card with another system replaces it.

Everything TortOS keeps is on the card: battery saves in `Saves/`; settings,
states and achievements in `.userdata/`; the Wi-Fi networks and their
passwords in `.userdata/brick/wifi/` (`pixel2` on the Pixel 2); and the
Brick's Bluetooth pairings on its small system partition. Reformatting the
card takes all of it with it, and nothing is left behind anywhere else, so a
card is the thing to wipe before it goes to anyone else.

## Updating

From 2.2.0 on, TortOS updates itself. There are three ways, and every one of
them keeps the games, music, saves and settings:

| | |
|---|---|
| **MENU > System Update** | over Wi-Fi, on a device that has it |
| **Down To The Wire** | over the USB cable: the page in your computer's browser downloads the release and sends it to the device |
| **TortOS Installer** | the card in a computer, choosing **Update**, as before 2.2.0 |

**System Update** says what the last check found: `up to date`, or the
version that's out. The device asks GitHub about the latest release on its
own, at most once a day, whenever Wi-Fi is joined and nothing else needs the
network, and keeps the answer on the card. While an update waits, the row
moves to the top of the menu, and the shelf says so at the bottom for a few
seconds, once each time the device starts. Only a newer version is offered,
never an older one.

Updating asks first, starting on Not now. Then it downloads the release into
`.update/` on the card with a progress bar, checks it against the checksums
GitHub publishes for it, and hands over to the updater; B or MENU cancels
until then. The updater waits for TortOS to stop and the card to be let go,
writes the new system, reads it back to check it, and starts the new version.
The writing takes about half a minute, and the next start says how it went.

**Down To The Wire** does the same over the cable, for a Pixel 2 without a
Wi-Fi adapter or anyone who would rather. Its page asks GitHub about the
latest release and the device what it runs, and when there is a newer one for
this device it shows `TortOS <version> is available`, with What's new and
Update. The page downloads the release and sends it, and the device checks it
and asks before it writes anything, starting on Not now. Not now keeps the
copy on the card, so next time the page doesn't download it again.

An update needs the charger or more than 10% battery, and room on the card for
the download; the device says which is missing. If the writing stops partway,
the device says so and waits for the power button. The updater only ever
writes the system, never the part of the card with your games, so the
installer's **Update** puts the system back with everything else kept.

## Controls and menus

| | |
|---|---|
| **Left/Right** | move along the row, when the shelf runs horizontally. In `Cubic`, always the games |
| **Up/Down** | move along the shelf when it runs vertically - **up advances**. In `Cubic`, always the systems |
| **the other axis** | jump to the previous / next initial (games). Not in `Cubic`, where both axes are taken |
| **L1/R1** | jump a screenful (games) |
| **A** | open a system, or start a game. In `Cubic`, start it |
| **B** | back to the systems row. In `Cubic`, this system's menu |
| **X** | game info for the card under the cursor |
| **Y** | favorite it - Favorites is a shelf of its own. Nothing on Muse's or Lore's shelf |
| **Volume rocker** | volume, everywhere, including in game |
| **F1/F2** | brightness, everywhere, including in game |
| **MENU** (on the systems row) | the TortOS menu - settings that are about the firmware |
| **MENU** (inside a system) | that system's menu, below |
| **MENU** (in `Cubic`) | always the TortOS menu; B is the system's |
| **MENU** (in game) | the in-game menu: Continue, Save, Load, Display, Cheevos, Reset, Quit. It opens when you let go, so MENU can be held for fast forward |
| **MENU+R1** (in game) | fast forward: 2x, 3x, 4x, then back to normal |
| **MENU** (inside any menu) | closes the whole menu, however deep in it you are. B goes back one screen |
| **SELECT** | Muse, the music player, from anywhere but a running game - the in-game menu included. Again to close it |
| **START** | Lore, for audiobooks and ebooks, the same way. Inside either, the other button switches to the other |
| **POWER** | powers off. In a game, the game is saved first |

**On the Pixel 2:**

| | |
|---|---|
| **FUNCTION** | MENU: opens the menu when pressed, and works as a modifier when held |
| **FUNCTION+volume up/down** | brighter / dimmer, everywhere, including in game: the Pixel 2 has no brightness keys of its own |
| **FUNCTION+both volume keys**, held a second | the lock in Muse and Lore, while something plays |
| **L2+R2** (outside a game) | flash the battery level on the side lights, below |

**The Pixel 2's four side lights show the battery:**

| | |
|---|---|
| **charging** | a bar fills up from the bottom, starting from a light for each full quarter it already has: at 50% the bottom two stay lit and the other two fill in. A full battery holds all four, still |
| **below 10%**, on the battery | the bottom light flashes red every five seconds |
| **L2+R2** (outside a game) | the level, flashed four times: all four lights at 75% and up, three at 50, two at 25, one at 10, the bottom light red below that |
| **the rest of the time** | dark |

MENU means three different menus depending on where you are, and each one is
about the thing you are looking at: the firmware on the systems row, one
console inside it, the running game in a game. Inside any of them MENU closes
the whole menu at once - from Play Time or Wi-Fi straight back to where you
were, or back into the game - and B goes back one screen at a time.

**The device carries this table itself**, under **MENU > Controls**: five pages
that left and right step through - moving, the shelf, a game, Muse, and the
buttons that work anywhere. It is the copy that is always to hand, and the one
that follows your UI Direction, so the page shows the axes as they are on your
device rather than all three at once. This guide is the long version of the
same thing.

The TortOS menu opens from the systems row and is about the device rather
than any one console:

| | |
|---|---|
| **Play Time** | per game or per system, by day, week, month, year or all time |
| **Wi-Fi** | the network's name when connected, or why it is not |
| **Bluetooth** | the connected headset, or `not connected` - pair, connect and forget |
| **Audio Output** | `Auto` or `Speaker`, and where Auto landed - see **Audio** below |
| **Audio Channels** | `stereo`, `mono`, `mono left` or `mono right` - see **Audio** below |
| **Over The Hare** | the file server; needs Wi-Fi and says so when there is none. While a computer is on the USB cable it is **Down To The Wire** instead, always at `10.55.0.2` on the Brick and `10.42.0.1` on the Pixel 2 |
| **Date & Time** | the clock and the time zone, set with left and right - see below |
| **Auto Off** | how long without a button before the device powers itself down |
| **UI Theme** | `Plain Jane` or `Fancy Pants` - which art the shelves wear |
| **UI Direction** | `Horizontal`, `Vertical` or `Cubic` - see below |
| **Box Art** | fetch what the whole library is missing |
| **Cheevos** | the RetroAchievements account, or `sign in` |
| **ScreenScraper** | the account that brings covers with each game's year, genre and synopsis, `sign in`, or `not in this build` |
| **Controls** | every button and what it does, a page per place |
| **System Update** | `up to date`, or the version that's out - see [Updating](#updating). At the top of the menu while an update waits |
| **About TortOS** | version, address, battery, uptime |

On the Pixel 2, which has no radio of its own, the rows that need Wi-Fi are
there only while a USB Wi-Fi adapter is plugged in: Wi-Fi, Box Art, Cheevos,
ScreenScraper, System Update and Over The Hare here (Down To The Wire stays,
with a computer on the cable, and updates TortOS too), Box Art in a console's
menu, and Album Art in Muse's. Bluetooth is never there.

Date & Time has a row for each part of the clock and one for the time zone,
each changed with left and right and set the moment it changes, so the time
holds through a power-off. The zones are one or two cities per hour of offset,
west to east. Wi-Fi sets the clock again whenever it connects, so with it the
screen is mostly for the zone; a Pixel 2 without an adapter has no network to
take the time from, so set it there once. Games with a clock of their own in
the cartridge run on the zone chosen here, and a change reaches the next game
you start, with no restart.

Over The Hare and Box Art need a network, and go quiet without one rather than
disappearing - a row that vanishes teaches nobody why. Cheevos stays reachable
either way, because signing in is the thing you go there to do, and Bluetooth
and Play Time need no network at all.

On the Play Time screen, **left and right** change the window - all time, this
year, this month, this week, today - and **Y** switches between one row per
game and one per system. The row under the cursor gets its own line at the
bottom: how many times it has been launched, its longest single session, when
it was last played, and how many of those sessions ended in a flat battery or
a crash rather than a quit. That last number only appears when it is not zero.

On the Wi-Fi screen, **Y** rescans and **X** forgets the network under the
cursor, behind a confirm. Forgetting the one you are connected through is
allowed - refusing would leave a row that is visibly saved and visibly
un-forgettable, which is worse to explain than the consequence.

The system menu opens on a shelf of games and applies to that system alone:

| | |
|---|---|
| **Games** | how many the shelf found |
| **Core** | which libretro core runs them |
| **Sort By** | left/right; `Name`, `Play Time`, `Last Played` or `Recently Added` |
| **Display Mode** | left/right cycles it; saved the moment it changes |
| **Box Art** | fetch what this system is missing, and nothing else |
| **Rescan Folder** | read the card again, for ROMs that arrived since boot |

On Favorites the menu is only Games and Sort By. The rest is about one
console, and a game there takes its console's Display Mode wherever it was
started from.

Display Mode is per-system, because a Game Boy and a Genesis do not want the
same answer. Set here it applies from the next launch; the same row in the
in-game menu changes the running game as you press it, which is the one to use
when you want to see the difference rather than guess at it. Either way it is
written the moment it changes - there is no confirm step to hang the save off.

Sort By is per-system for the same reason. Alphabetical is the only sane way
to find a title you can name, and no help at all when you are coming back to
the two or three you are actually playing, which on a large shelf are
scattered through the alphabet. Play Time and Last Played read the same
session rows the Play Time screen does; Recently Added is the ROM's timestamp
on the card. Whichever order you pick, games it knows nothing about sort to
the bottom rather than into the middle, and two games it cannot tell apart
fall back to name - a shelf that reshuffles itself when nothing has changed
reads as broken even when the top of it is right.

Rescan Folder is what makes a ROM that arrived after boot appear without a
restart. Over The Hare already does it for you on the way out of the transfer
screen; this is the same thing by hand, for a card written some other way.

**In a game, X and Y are turbo A and turbo B** - hold one down and it presses
the button repeatedly for you instead of you mashing it. It applies to a whole
system rather than to one game.

Nine of the eleven have it: **NES, Master System, TurboGrafx-16, Game Boy, Game
Boy Color, Game Boy Advance, Game Gear, Neo Geo Pocket and Neo Geo Pocket
Color**. Those consoles had two face buttons,
so X and Y are spare and turbo can have them. Genesis and SNES are left out
because their pads use X and Y for real buttons.

Diatom does the pulsing, not the emulator core, which is why it works the same
on all nine rather than only on the one core that happens to implement turbo.

**On Game Boy Advance, L2 and R2 are turbo L and turbo R.** That one is the
emulator's own turbo rather than TortOS's, so it is only there on Game Boy
Advance; on Game Boy and Game Boy Color, which have no L and R, they do nothing.

**Fast forward** is MENU+R1 in a game. Each press steps the speed to 2x, 3x,
4x and back to normal, and says so at the bottom of the screen. The game is
silent while it's fast, and the picture moves in steps rather than smoothly:
the screen is drawn once every two refreshes, which leaves the game more of
the time. In Game Boy Advance, SNES and Genesis games the frames in between
are run without being drawn at all, and the CPU runs at full speed while it's
fast, 1512 MHz on the Pixel 2. Each game starts at normal speed, and the speed
stays where you left it through the in-game menu.

The speed is as fast as the game can go, up to the step. NES games reach it,
and Genesis comes close. A heavy SNES or Game Boy Advance game may not, and
then 3x and 4x both mean as fast as that game can go. How fast that is depends
on the game, the scene and the device: the Brick's faster CPU gets further.

Volume and brightness draw the same thin line across the top of the screen in
the launcher, in a game, and in the in-game menu. One firmware, one piece of
feedback - tinted by which of the two it is, warm for brightness and cyan for
volume, so the line says what it is without a glyph or a number on it.

### Battery

A red dot in the top right corner says the battery is low: steady at 10% and
below, and blinking near the end, on the shelf and over a game. Then the
device saves a running game and powers off by itself, before the battery cuts
it, so the game loses nothing and the card is left clean. The Pixel 2's side
lights show the battery too, above.

| | Brick | Pixel 2 |
|---|---|---|
| **the dot blinks** | from 3.31 V | from 5% |
| **saves and powers off** | at 3.27 V | at 2% |

The two go by different readings because their batteries report differently.
The Brick's gauge reads 0% for the last 45 minutes or more, so it goes by the
voltage: 3.27 V came 16 to 20 minutes before the cut, in a game and under
music. Once its dot blinks it keeps blinking until the charger goes on, since
a lighter moment can lift the voltage back over the point. The Pixel 2's gauge
counts the charge going out and falls steadily to the end, while its voltage
holds and then drops off a cliff, so it goes by the percentage: 2% came 22
minutes before the cut in a game.

A game isn't resumed at power-on with an empty battery. The shelf comes up
instead and powers off a few seconds later, and the game is still there to
continue once the device has charge.

On the Brick, Down To The Wire charges at 1 A at most while its screen is open,
and the usual rate comes back when you leave: charging any harder from a low
battery breaks its data over the cable.

## Audio

Sound can come out of four places, and TortOS picks in a fixed order:

**a USB-C headphone adapter, then wired headphones, then Bluetooth, then the
speaker.**

The adapter works on both: the USB-C port takes one the moment it is plugged
in. The Brick's power button lights green while one is in. Bluetooth is the
Brick's; the Pixel 2 has none.

A cable wins outright, in every setting. Someone who physically plugged
something in has said what they want more plainly than any menu can, and a
headset that merely happens to be connected has not said anything at all.

The **Audio Output** row has two positions rather than three. `Auto` follows
the rule above; `Speaker` refuses Bluetooth and nothing else - a cable still
works through it. There is no third "Headset" position because it would do
nothing `Auto` does not already do: `Auto` takes a headset whenever one is
connected, and neither setting can route to one that is not there. The row
shows where the sound actually went - `auto (wired)` - because `Auto` on its
own names a rule, not a place you can hear.

The **Audio Channels** row is for anyone who hears with one ear. `mono` plays
the two channels as one in both ears, so nothing a game or a song puts on one
side alone is lost. `mono left` and `mono right` put that sound in one ear
only, with the other silent, on headphones, a Bluetooth headset or a USB-C
adapter. On the speaker they play as `mono`, since a speaker is not on one
ear. It covers games and Muse alike, and takes effect as you change it.

The wired jack has its own volume range, not the speaker's. The two are about
9 dB apart, and the level is re-mapped the moment a cable goes in or out, so
plugging in mid-game does not arrive at nine decibels louder than you left it.

### Bluetooth

A paired headset reconnects by itself at boot and mid-session, and game audio
follows it without relaunching anything. The bond survives a reboot.

**Pairing is on the Bluetooth screen.** Put the headset in pairing mode, press
**Y** to search, **A** to pair and connect, **X** to forget. The toggle at the
top turns the radio on and off. Connecting a headset there disconnects any
other, because choosing one is the point; a headset that reconnects by itself
never pushes another off.

Only devices that advertise a name are listed. A scan in an ordinary room finds
a dozen BLE beacons and somebody's television, and BlueZ names everything it
cannot identify after its own address - so the list would otherwise be
unusable. A device you have already paired is always shown, named or not.

**Forget means forget.** The bond, the ALSA PCM and BlueZ's cached copy of the
device all go. Scanning leaves a cache entry for everything in range, so
leaving the screen sweeps the ones you never paired with.

The one thing that matters underneath is the agent: headsets pair "Just Works"
and need `NoInputNoOutput`. With the default agent every attempt fails with an
authentication error that looks like a broken key, a broken chip, or broken
headphones, and is none of them.

**A headset paired now carries sound straight away**, a running game's
included.

**The volume keys set the headset's own volume**, through its absolute volume
control, so there is still one volume and not two in series. The headset's
volume buttons move the Brick's level the other way. On a few headsets, the
Brick's buttons set only the starting volume; after that, change it on the
headset itself. In a game, a press on the headset changes the level without
showing the bar.

**The headset's play, pause and skip buttons control Muse**, wherever you are,
a game included.

One thing behaves differently on a Bluetooth sink and is not a bug:

- **there is roughly 100-150 ms of latency**, from SBC, the radio and the
  headset's own buffer. That is what Bluetooth audio costs on any device and
  nothing here can tune it away.

If a headset is switched off or walks out of range mid-game, sound falls back
to the speaker within a second or two and the game keeps running. It never ends
a game to report an audio problem. That fallback is the emulator's own - it
does not wait for the launcher to notice the headset is gone.

## Muse and Lore

Muse plays the music on the card and Lore the audiobooks and ebooks, each with
a card of its own at the end of the shelf, Lore's before Muse's. A card is there when the
card has music, or books. Muse's card opens Muse the same as SELECT does, and
Lore's opens Lore the same as START does: Now Playing when something of its
kind is playing or paused, and otherwise a shelf of covers, the way a
console's opens onto its games - in all three layouts, with the other axis
jumping from one initial to the next. A on an album opens its tracks. MENU,
anywhere in either, has the count, Sort By, Lock Screen, Album Art (in Muse,
below), and Rescan Folder for music or books copied on while the device was
running.

**Sort By** puts the shelf in order by artist, the way the folders are, or by
album title, two of the same title going in their artists' order. The jump
goes by the initial of whichever it is: an artist's, or an album's.

**SELECT** opens Muse and **START** opens Lore from anywhere that is not a
running game: the shelf, every menu, and the in-game menu, where the game
waits paused underneath. The same button again closes it from any screen
inside, and the music or the book keeps playing; the other button switches to
the other. B goes back one screen: Now Playing to the album's tracks, the tracks
to the shelf, and the shelf out of Muse. The exceptions are Over The Hare and a
Box Art fetch, which only keep working while they are on screen.

Albums go in `Music/`, a folder per artist and one inside it per album:
`Music/Radiohead/The Bends/01 Planet Telex.mp3`. A folder of
tracks straight under `Music/` is filed under its artist when its tags say
clearly who that is
(the album artist, or the artist every track agrees on), moving to
`Music/<artist>/<album>/` with its cover; one with no clear answer - a
podcast, a mix - stays an album of its own. Songs straight in `Music/`, in no
folder at all, are moved into `Music/Singles/` the next time the shelf is
read, a name already there getting " (2)", and Singles has a cover of its own
at `Music/.media/Singles.png` until you replace it. Over The Hare
reaches `Music/` too, and albums sent that way are on the shelf when you leave
its screen. MP3, M4A, M4B, MP4, AAC, FLAC, Ogg, Opus and WAV play. Tracks play in
file-name order, and the number at the front of a file name is left off the
name shown.

**Audiobooks** go in `Audiobooks/`, in the same two shapes: an author's folder
with a folder per book, or a book's folder on its own. A book is one M4B or a
folder of files, which play in name order. A on a book goes straight to Now
Playing and carries on where you left it: its place is kept every thirty
seconds while it plays, whenever it pauses or moves to the next file, and when
the device turns off. B from there is the book's files, and A on one starts it
from its beginning. A book played to its end says Finished under its cover,
and A on it starts it over. Books always play in order, so on their Now
Playing Y changes the speed instead of the play mode, and Lore's Sort By is
by author or by title. A book's cover is the one its files carry, or the
picture in its folder: one named cover or folder, or the only one there. It
shows whole, on the shelf and on Now Playing, however tall it is.

A book's name is its author and its title, from its files' tags when they have
them: the author over the title on its card, "author - title" under it, and the
title alone at the top of Now Playing. An author's folder wins over the tags,
and a book with no tags is named by its folder, `Author - Title` or just the
title. An author tagged "Banks, Iain M" shows as Iain M. Banks and sorts under
B. In a book's files and on its Now Playing, the title comes off the front of a
file's name, so "The Hobbit 01-03" is "01-03".

**A read-along book** is an EPUB 3 with its narration inside and a media
overlay, the timing that ties each sentence or word to its place in the audio.
Its one `.epub` file goes in a folder in `Audiobooks/` and is a book like any
other: its name, author and cover come from the EPUB, it plays where it sits
without being unpacked, and it keeps its place. On its Now Playing, **X** opens
the text of the chapter being read, with the words being spoken bright and the
rest dim, turning the page as the reading goes on, at any speed. There, L1 and
R1 move by sentence, and past a chapter's first or last one into the chapter or
file before or after; Left and Right seek; A pauses; B, or X again, goes back
to Now Playing. A part of the book with no text, such as a spoken introduction,
says "No text for this part". An EPUB with no narration is left off the shelf,
and so is one whose audio is compressed inside it. It is tested with a book
made by [Storyteller](https://storyteller-platform.dev/) at its default
setting, which marks the text sentence by sentence and stores the audio as it
is.

**Ebooks** go in `Books/`: every `.epub` in it is a book to read, with no
narration. A folder at the top of `Books/` is the author, with the EPUBs in it
or in folders inside it, two deep: `Books/Jane Austen/Emma.epub`, or
`Books/Jane Austen/Novels/Emma.epub`. An EPUB straight in `Books/` is a book
of its own. Nothing in them is read when the device starts, only their names:
the first time Lore opens, each book's title, author and cover are read from
the EPUB and remembered until the file changes, and the shelf is put in order
by them. Ebooks share Lore's shelf with the audiobooks, and Sort By orders
them together. To tell the two apart, an audiobook's cover, a read-along
book's too, has its top right corner in gold with headphones in it.

A on an ebook opens it where you left it, the whole screen given to the page.
A thin line along the bottom is how far through the book you are.

| | |
|---|---|
| **Up/Down** | a line, and on into the next chapter or back into the last |
| **Left/Right** | a page, the last line of one the first of the next |
| **L1/R1** | the chapter before or after |
| **A** | autoread, below, or pause it |
| **X** | the bars: the book and the chapter at the top; at the bottom how far through the book you are, the minutes left in the chapter at autoread's speed, and the buttons. X again, or B, hides them |
| **Y** | the options |
| **B** | back to the shelf, keeping your place |

The place is kept when you leave the book, and a few seconds after you stop
moving in it. A book left at its last words says Finished under its cover,
and only looking into a finished book later leaves it finished. MENU >
Controls > In a book has these too, but for Up/Down.

**Autoread** scrolls the book at the speed you set. You start at the top of
the page, and once the reading is halfway down it, the page moves up smoothly
at the pace of the reading, each line taking as long as its words do at that
speed, so the line you're on stays halfway down the screen. At a chapter's
end the page stops and the reading carries on down its last lines, then the
next chapter starts from its top. It stops at the book's end, which then says
Finished. A pauses it where it is and A again carries on; the options and
MENU pause it too. Moving by hand stops it on the nearest whole line. The
place is kept every half minute, when it pauses, and as each chapter starts.
Auto Off waits while autoread runs, as it does while music plays, and counts
again from the moment it pauses.

**The options** apply to every book. Up/Down picks one, Left/Right changes it,
and B is done.

| | |
|---|---|
| **Font** | Literata, Crimson Pro, Atkinson Hyperlegible or Inter |
| **Size** | Small, Medium or Large |
| **Colors** | Night, Dusk, Amber or Sepia |
| **Speed** | autoread's, 200 to 600 words a minute in steps of 50 |
| **Chapters** | the book's chapters by name, to go to one |

A chapter's name is its first heading. Where a book splits a heading in two,
a number and a name, it is shown as one: "V: Dulce Domum".

`Books/` is on Down To The Wire's and Over The Hare's page too. An EPUB sent
there is on the shelf when you leave the screen, a book or an author's folder
deletes with everything in it, and renaming either keeps the book's place and
cover. Tidy names isn't offered there: a book's name on the shelf comes from
inside its EPUB, not from the file's name.

Pictures and tables in a book aren't shown, links aren't followed, a book with
DRM can't be read, and the reading fonts have no Chinese.

**Tidy names** renames an album's files from their own tags and clears out
what isn't music. It is a button on Down To The Wire's and Over The Hare's
page, in any folder inside `Music/` or `Audiobooks/`. In an album's folder in
`Music/`, each track is named from its tags, number and title, whatever the
file was called before: `01 - Planet Telex.mp3`. On an album of more
than one disc the disc comes first, `2-01 - Title.mp3`, and tracks in a
disc's own folder, like `Disc 1` or `CD2`, move up into the album's, since
Muse shows an album's own tracks and not a folder inside it. The folder takes
the album's name from the tags, less a "Disc 1" at its end. A picture of the
cover becomes `cover.jpg`, unless there is one already, and what isn't music
is removed: playlists, a release's or a download's notes and checksums, and
photos of the disc or its rip log. Booklets and scans stay. In an artist's
folder it names the folder for the artist every album in it is tagged with,
and leaves it as it is when they don't agree.

In a book's folder in `Audiobooks/`, the folder is named the way Lore names
the book, author and title, or the title alone in an author's folder, and a
series with the book's number in it is kept from the old name:
`Iain M. Banks - Culture, Book 10 - The Hydrogen Sonata`. The book's files
are named for it and numbered in the order they play now,
`The Hydrogen Sonata - 001.mp3`, and a book of one file is just the book.

A track in `Music/` whose tags give no title goes by the shelf's own rules
for names. Dots and underscores between words become spaces, so
`03.Used.To.Be.mp3` becomes `03 Used To Be.mp3`, and a start every file in
the folder shares that ends in a dash, like `Artist - Album - ` in front of
each title, comes off. The folder's name loses an artist's name at its front,
a release year and anything after it, and words like FLAC, WEB or 320kbps.
An album whose tags don't number every track plays in name order, so where
new names would change that order its tracks keep theirs, and the list says
so.

Everything is listed first: the folder, the cover, each track's old name above
its new one, and what goes, crossed out in red. Nothing changes until you
press the button, which says how many it renames and removes. What is removed
is gone for good, since the card has no trash. A name that would land on one
already there is skipped, never overwritten, and a folder of more than 2000
tracks is left as it is rather than half done. An album keeps its cover and a
book its place. It doesn't shorten a long name: one too long for the screen
scrolls there instead.

**Lock Screen**, for a device in a pocket: on the Brick, hold **F1+F2**
together for a second anywhere in Muse or Lore while something is playing -
the two front function keys, which some other firmwares call L3 and R3 - or
pick Lock Screen in its menu. The screen goes dark, which on the Brick with a book playing
measured about 6 hours of listening becoming 10, and every button is ignored
except the volume keys, power, and a Bluetooth headset's play, pause and
skip. Hold F1+F2 again to
unlock. On the Pixel 2, which has no F1 or F2, it is FUNCTION with both volume
keys, held for a second, to lock and to unlock. Power still turns the device
off, with the music's place or a book's saved, and if the music stays paused past Auto Off
the device turns itself off the same way.

With something playing or paused, SELECT - or START, for a book - goes
straight to **Now Playing**: the cover, the track, where in it you are, and
what comes next.

Music and books pick up where they were left, even after the device is turned
off: SELECT opens Now Playing on the last song and START on the last book, each
paused where it stopped, and A plays it from there. Switching from a paused
song to a book, or back, keeps both places, so the other button brings each
back the same way; while something is playing, the other button opens the
other's shelf and it plays on. An album played to its end, or a finished book,
opens the shelf instead.

| | |
|---|---|
| **A** | pause, or play |
| **L1/R1** | previous / next track, or chapter in a book that has them. More than three seconds in, L1 starts the track or chapter over |
| **Left/Right** | back or ahead ten seconds; held, a minute a step after a second and five minutes after three |
| **Y** | the play mode for music; the speed for a book, 1x to 2x and 0.75x, kept for each book |
| **B** | the album's tracks |
| **MENU** | Muse's menu, or Lore's |
| **SELECT/START** | its own button closes it - SELECT in Muse, START in Lore - and the other switches to the other |

**Y changes the play mode on Now Playing**, and only there: in order, then
repeat all, then repeat one, then shuffle, and round again. Its mark sits
beside the track count on that screen, which is the one place a mode is shown -
so the mode is set where it can be read. Shuffle starts from the track you
chose and plays the rest in a random order, and when
it runs out it shuffles again and carries on - never starting the new round
with the song that ended the last. The mode is kept across restarts.

**While music plays, a running game is silent.** Only the game's own sound:
the music, the volume keys and the mute switch all carry on as before. Pause
the music, or let the album end, and the game is heard again within a tenth of
a second. SELECT or START in the in-game menu is how to switch between them mid-game.

An album's tracks are a list over its shelf, the one playing or paused marked
so. A on a track plays the album from there and opens Now Playing; on
the track already playing it just opens Now Playing. The shoulders and the
d-pad's sides do what they do on Now Playing. Auto Off waits while music plays,
the way it does on the charger.

Covers come from the music. The first time an album is shown, Muse takes the
picture its files carry and keeps it beside the album, in
`Music/<artist>/.media/`, the way box art sits in `Roms/<system>/.media`. An
album whose files carry none gets a generated card.

**Album Art**, in MENU on Muse's shelf, fetches covers over Wi-Fi for every
album with none, or with one smaller than the shelf draws it - 461px. It asks
MusicBrainz which record the album is, from the artist and album folder names
and the number of tracks - the track count is what tells a same-named single,
or another band, from the album - and takes that record's front cover from
the Cover Art Archive at 500px. An album it has supplied is remembered and not
asked about again; one it could not find is asked about on every run, since a
cover may be added later. MusicBrainz takes a request a second, so a large
library takes a while: seven albums took a minute on the Brick.

## The shelf

A single row of cards in perspective, with reflections - Cover Flow, carried
over from an earlier project by the same author and retuned. The focused card
sits in a soft glow tinted with its system's color, and the whole background
carries a wash of that color that eases as you move between systems.

Two things about that are yours to choose, and they are independent.

**UI Theme** picks the art. `Plain Jane` is a drawn card per system, with the
name on it. `Fancy Pants` is a photograph of the console itself, background
removed, and because a photograph does not name itself the shelf writes the
name underneath.

**UI Direction** picks how you move. `Horizontal` is the row above.

`Vertical` is that row stood on its end. The cards slide up and down instead
of left and right, flat and unrotated and all one size, with the one under the
cursor filling most of the screen and its neighbors pushed off the top and
bottom edges. It is laid out the way `Horizontal` is and moves at the row's
pace; only `Cubic` turns a solid.

`Cubic` turns that cube both ways and merges the two shelves into one surface.
**Up and down change system, left and right move through that system's
games.** There is no entering and no going back, because what you are looking
at is already the thing you can act on - so B, which has nothing to return to,
opens the system's menu instead, and MENU is always the firmware's.

Every face is a game. Turning to another system shows the game you were last
on in it: each system keeps its own place, so glancing at one costs you
nothing. Two rails, because there are two positions to be in - systems down
the left, games along the bottom - with `n / total` and the system's name on
the bottom line.

Vertically the shelf runs **A at the bottom to Z at the top**, and up
advances. The origin is the bottom left and the index grows with x and with
y, which is the same rule the horizontal row has always followed; a list that
numbers downward is the screen's convention, not this one's. The position
rail moves to the left edge and runs bottom-up with it, and on the games
shelf the `n / total` sits in the bottom left beside it, stationary, rather
than turning away with the face.

Card art comes from, in order:

1. box art in `Roms/<system>/.media/<name>.png`, whether you put it there or
   the Box Art row fetched it. With a ScreenScraper account the fetch asks
   ScreenScraper first, and brings the game's year, genre and synopsis with the
   cover. Without one, or for a game ScreenScraper does not have, it asks
   libretro: by file name, and where no name matches, by checksum: a zip
   records its ROM's CRC, which names the game in No-Intro's list - the catalog
   libretro files its covers under - so a file still carrying an older name
   finds its box anyway. On the main card that found 29 more, every one the
   right game. Fetched art is shrunk to the size it is drawn at - libretro
   ships covers at its own resolution, which on some systems is two to three
   times the pixels this screen can show, and every one of those pixels is
   decode time on every scroll past. Art you put there yourself is never
   touched, whatever size it is - only what the fetch brings in;
2. **the autosave preview** - the frame you were looking at when you stopped,
   which for a game in progress is a better card than any box;
3. a generated slab: the system's color, the title, and the title's first
   letter enormous and barely there behind it.

**Adding a cover by hand.** Some games have no cover anywhere the fetch looks -
fan translations, homebrew, a dump no catalog lists. Put one in yourself over
Over The Hare: open `Roms/<system>/.media/` in its file browser and upload a
PNG named exactly like the ROM file, with `.png` in place of its extension -
`Black Castle.gb` wants `Black Castle.png`. Box Art never overwrites a cover
that is already there, and Replace only swaps yours out when ScreenScraper or
libretro has a cover to put in its place. Keep it near 512 pixels on the long
side: a cover you add is drawn as it is and never resized, so a 2000-pixel scan
is decoded at full size whenever its card comes into view.

A whole set of covers can go at once, over Down To The Wire or Over The Hare:
drag the `.media` folder itself onto the console's folder (Finder shows it
after Cmd-Shift-.). In Safari, a console's folder dragged whole arrives
without its covers, since Safari leaves names beginning with a dot out of a
dropped folder, so there `.media` goes separately.

Pressing A on a game with an autosave does not start it, it continues it.
