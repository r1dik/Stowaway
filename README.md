# Stowaway

Boxes for the Windows desktop: games, programs, folders and files in named boxes, hidden and shown with a double click on the wallpaper. One small program, plain C++ and Windows calls, no packages. It goes online only to ask GitHub for its own newest version: once a day, which can be switched off, and when you press "Check for updates".

## How it works

- **Nothing is moved.** A box remembers which desktop files it shows; the files stay in the desktop folder. Something dropped in from another folder is a link. The code has no call that moves or deletes a file of the user's; it only deletes its own.
- **Windows' own icons** are hidden, not switched off (`showDesktopIcons` in `setup.cpp`). They come back when it quits, when it crashes (a second process, the guard, waits for that) and at the next sign-in in any case.
- **The double click** needs no hook. The program gets a copy of what the mouse sends, in batches, and looks only at presses that land on the desktop. While a game fills the screen it doesn't listen. No other program is opened, read or hooked.
- **The key** (Ctrl + Alt + B unless changed) is registered with Windows, so nothing listens to the keyboard. It brings the boxes over the open windows; Esc, the key again, a click elsewhere or opening something puts them back.
- **Type to find** reads keys only while the key above has the boxes up, from the box that has the focus.
- **Tabs** are boxes with the same number that share one place; only a menu choice joins them (or a drop, when that is switched on).
- **Rules of the user's own** come before the built-in sorting, and never move something placed by hand (`ruleFits` in `model.cpp`).
- **Check for updates** (`update.cpp`) asks GitHub for the newest release of this repository. Once a day it does that by itself, a few minutes after the start at the earliest and never while a game fills the screen; all that comes of it is a dot on the icon by the clock. The request holds nothing but the version that asks, and "Show a mark when an update is out" switches it off. Downloading and installing happen only after a press. The download has to match the checksum GitHub gives for it, and is installed the way a copy started by hand is.
- **Earlier layouts**: the first time each day, the layout is copied before it changes. Going back (`goBack` in `model.cpp`) puts boxes and icons where they were, keeps counts and settings like the key, and puts what came since in the same box, or where new things go. The layout of just before is kept as well.
- **Two kinds at once**: a box whose role is `tag:Co-op|Action` takes the games that are both, before the boxes for one kind (`gameBox` in `model.cpp`).
- **Recently played on top** is a switch for each box (`orderOf` in `model.cpp`). When a game was last played comes from Steam's own file for the account (`localconfig.vdf`, read only), from what Windows notes about games it saw running, and from what is opened in a box. While a box has it on, two places in the registry are watched for a game that starts. The times are kept in the layout file and go nowhere else.
- **The dice** shows on boxes with two games or more while the mouse is over them. It suggests one by chance, and nothing starts until Play is pressed.
- **The space check** (`space.cpp`) is a window of its own in the short-lived second copy. Sizes are Steam's own numbers; for other shops it adds up the files. What can't be known says so, and nothing is ever removed.
- **Gray** means that the thing behind a shortcut is certainly gone: for a Steam game, every Steam folder could be read and Steam has no trace of it.
- **A report** (in the menu of the icon by the clock) writes down what the program sees, as a text file on the desktop. Nothing is sent.
- **Icons, right-click menus, opening things and looking for games** run in a short-lived second copy (`helper.cpp`), so add-ons of other programs never load into the part that stays.
- **Games** come from the lists that Steam, Epic, GOG, Xbox and Windows keep on the PC (`games.cpp`), what kind they are from Steam's own notes (`steamtags.cpp`).
- **Screens** are remembered by name. When one is off, its boxes borrow a spot elsewhere and go back later (`placeAll` in `model.cpp`).

The layout is kept in `%LOCALAPPDATA%\Stowaway\layout.txt`, with a copy for each of the last seven days it was used, one from the last start and up to three from before going back to an earlier one.

## Building and testing

`build.ps1` on Windows with Visual Studio's compiler, or `build-mingw.sh` on Linux for a quick try. `test\run.ps1` uses the program with a real mouse on a real desktop: only run it on a machine made for it, since it makes up games and changes the wallpaper. GitHub does both on every push to main and keeps the pictures and the log with the run.

## Releasing

Raise the version in `src/version.h` and put it, with what changed, in `whats-new.txt`. After the push GitHub runs the whole tour, and when all of it passes it publishes the release and lets the version before update itself to it. A version that is out already is never published again, and nothing runs for pull requests.
