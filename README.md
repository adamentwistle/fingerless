<p align="center"><img src="share/fingerless.svg" width="96" alt=""></p>
<h1 align="center">Fingerless</h1>
<p align="center">Tell your computer what to do. It uses your apps for you.</p>

![Fingerless passing on a question from the phone before a text is sent](assets/fingerless.png)

Type or say a command and Fingerless carries it out in whatever apps you have, asking before anything that matters. It is the
desktop half of [Thumbless](https://github.com/adamentwistle/thumbless), which does the same on Android. Pair the two and
either one can use the other:

- On the computer: *"Text Sam the link I have open."*
- On the phone: *"On my computer, open the slides and put them full screen."*

It runs on [Omarchy](https://omarchy.org), or any Linux desktop with Hyprland. It is early: try it on things that don't matter first.

## Install

You need [hypruse](https://github.com/IlyasKhallouki/hypruse), which does the pressing and typing, and an API key for
Anthropic or OpenRouter, or your own Claude-compatible server.

```sh
yay -S hypruse        # or: uv tool install hypruse
bin/build
cmake --install build --prefix ~/.local
```

Then open Fingerless from the launcher and add your key in Settings. To open it with a key, add these to
`~/.config/hypr/bindings.lua`, with any keys you like:

```lua
o.bind("SUPER + CTRL + J", "Fingerless", "fingerless")
o.bind("SUPER + CTRL + SHIFT + J", "Speak to Fingerless", "fingerless listen")
```

`fingerless run "open the calculator"` runs a command from a script or a terminal.

Speaking uses [Superwhisper](https://superwhisper.com), the dictation that comes with Omarchy. Unless you picked an offline
model there, your recording goes to its service. Each command also stays in its history.

## Pair your phone

1. Install Thumbless 0.12 or later, and [Tailscale](https://tailscale.com) on both devices.
2. In Thumbless, turn on **Settings > Use from my computer**.
3. In Fingerless, open Settings and press **Pair** beside your phone.
4. Check the phone shows the same code, and tap **Allow**.

A question about something you asked for on the phone comes up on the phone, and on the computer too. A question the phone asks
about something you started on the computer comes up on both only if you turn on **Answer its questions from the computer** in
Thumbless. Otherwise, answer it on the phone.

## What it asks about

These rules are in the program, not left to the AI, so a web page that talks the AI into something still can't get past them:

- Pressing a control whose name says it sends, posts, pays, runs or deletes something.
- Pressing Enter, except in a search box or a browser's address bar. In a terminal, always.
- Typing a new line, any unusual key combination, and closing a window.
- Clicking something unnamed in a window with text it typed and hasn't sent.

It can't operate its own window, type into password fields, or do anything while the screen is locked.

> [!WARNING]
> It can still get things wrong. Buttons are recognised by their English names, and an icon with no name can only be judged by
> what the AI says it is. Read what it asks before you allow it.

## What leaves your computer

While a command runs, the AI provider you chose gets the names of your open windows, and the text and pictures of those it works
in. Your keys are in `~/.config/fingerless/settings.json`, which only your user can read. The phone connection goes over
Tailscale and nowhere else, and only the paired phone's key is accepted.

## Keys

| Key | Does |
|---|---|
| Enter | Run the command |
| Ctrl+M | Speak, then again when done |
| Ctrl+Enter | Allow what it asks |
| Esc | Say no, stop, or close |
| Ctrl+N | Start afresh |
| Ctrl+, | Settings |
| Ctrl+W | Close the window. Once paired, it keeps running for the phone |
| Ctrl+Q | Quit |
| F1 | Show these |

## Working on it

`bin/test` builds and runs the tests. `bin/strings` updates the list of texts after you change one.
`QT_LOGGING_RULES="fingerless.steps.debug=true" fingerless` logs every step, including private text on screen.

Free to use and to contribute to, but the code may not be reused elsewhere. See [LICENSE](LICENSE).
