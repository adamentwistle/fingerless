<p align="center">
  <img src="assets/readme/banner.svg" width="100%" alt="Fingerless. Your computer, hands free. Ask once. It uses your apps, and asks before it sends.">
</p>

<p align="center">
  <a href="#get-started"><b>Get started</b></a>
  &nbsp;·&nbsp; <a href="#pair-it-with-your-phone">Pair it with your phone</a>
  &nbsp;·&nbsp; <a href="#privacy-and-safety">Privacy and safety</a>
  &nbsp;·&nbsp; <a href="#contributing-and-licence">Contributing</a>
  &nbsp;·&nbsp; <a href="#disclaimer">Disclaimer</a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Linux-Hyprland-1250D6?style=flat-square" alt="Linux with Hyprland">
  <img src="https://img.shields.io/badge/C%2B%2B20-Qt_6-040714?style=flat-square&logo=qt&logoColor=white" alt="C++20 and Qt 6">
  <img src="https://img.shields.io/badge/pairs_with-Thumbless-040714?style=flat-square" alt="Pairs with Thumbless">
  <img src="https://img.shields.io/badge/status-experimental-FF9EC4?style=flat-square" alt="Experimental">
</p>

<p align="center">
  <img src="assets/readme/pair.webp" width="100%" alt="The Thumbless and Fingerless video. Ask your phone, and your computer starts the slideshow. Ask your computer, and your phone texts Sam the page you have open. It asks before it sends.">
</p>
<p align="center"><sub>Real recordings, sped up, with made-up chats, from before the window became a dock. <a href="https://github.com/adamentwistle/fingerless/raw/main/assets/readme/pair.mp4">Get the video with sound</a></sub></p>

## Say what you want done, not where to click

Working out a tip and sending it to a friend takes two apps, a copy, a paste and a dozen clicks. You already knew what you
wanted before the first one.

Fingerless does the clicking. Type or say a command, and it opens the apps, finds the right place, types the words and asks
before it sends them. It's the desktop half of [Thumbless](https://github.com/adamentwistle/thumbless), which does the same on
Android. **Pair the two and either one can use the other.**

<p align="center">
  <img src="assets/readme/dock.png" width="100%" alt="The Fingerless dock four ways: one line waiting for a command, the same line naming the step it is on, opened with an answer that asks which Sam, and opened with a question before it presses Send">
</p>
<p align="center"><sub>One line at the top of your screen. It opens when it has an answer or a question, and closes when you carry on.</sub></p>

<p align="center">
  <img src="assets/readme/demo.gif" width="100%" alt="The command: work out 18% of 240 on the calculator, then message it to Sam. Fingerless does the sum, asks which Sam, types the message, asks for approval, then sends it.">
</p>
<p align="center"><sub>A real command, sped up. The chat is a made-up one for testing. It took 29 seconds, not counting the typing. Recorded before the window became a dock.</sub></p>

## What you can say

| | |
|---|---|
| **Use an app** | "Open the calculator and work out 18% of 240" |
| **Answer people** | "In the chat I have open, tell Priya I'm running ten minutes late" |
| **Look things up** | "Find a pancake recipe and show it to me" |
| **Use your phone** | "Text Sam the link I have open" |
| **Catch up** | "What did I miss on my phone?" |
| **Open a folder** | "Open my Downloads and tell me what's new in it" |
| **Control the sound** | "Turn the volume down to 30 percent", "skip this song" |
| **From your phone** | "On my computer, open the slides and put them full screen" |

Plain ones, such as "open the calculator", "open my Downloads", "volume 30" or "pause the music", are done on the spot, without
asking the AI. Everything else goes to the model you chose, and each step it takes costs a second or more.

It works the windows the way you do, by reading them and pressing things. So it isn't limited to apps with a special
integration.

## Made to be trusted with your computer

<table>
  <tr>
    <td width="33%" align="center"><img src="assets/readme/which.png" width="270" alt="Asked to message Sam, it replies that there is a Sam Jones and a Sam Lee, and asks which one should get it"></td>
    <td width="33%" align="center"><img src="assets/readme/ask.png" width="270" alt="A question: Press Send? It shows the app, who the message is for and its exact words, with No and Allow"></td>
    <td width="33%" align="center"><img src="assets/readme/phone.png" width="270" alt="A question passed on from the phone: send this to Morgan Reed? With the text of the message, No and Allow"></td>
  </tr>
  <tr>
    <td valign="top"><b>It asks when it isn't sure</b><br>Two people called Sam? It asks which one before it types a word.</td>
    <td valign="top"><b>You see what it will send</b><br>The button, the app and the exact words. If the words change after you say yes, it doesn't press.</td>
    <td valign="top"><b>It can ask for your phone too</b><br>Approve what the phone is about to do without picking it up, if you turn that on.</td>
  </tr>
</table>

- **Type or talk.** You don't need a microphone. With one, press Ctrl+M and speak.
- **Change your mind.** While it works, type "I mean Sam Lee" or "and mute the sound", and it takes that in before its next step.
- **Out of your way.** Where an app allows it, buttons are pressed without moving your mouse.
- **At home on Omarchy.** It follows your theme and light or dark, as they change.
- **From a script.** `fingerless run "open the calculator"` works from a terminal or a keybinding.

## Get started

You need **Linux with Hyprland**, such as [Omarchy](https://omarchy.org), and an API key from one of these. You pay the provider
for what you use.

| Provider | What you get |
|---|---|
| [OpenRouter](https://openrouter.ai/settings/keys) | One key for Claude, GPT, Gemini, Grok and many more |
| [Anthropic](https://platform.claude.com/settings/keys) | Claude, straight from the maker |
| Your own server | Anything that speaks Anthropic's format, such as a proxy on this computer or over Tailscale |

1. Install it. On Omarchy, or on Arch with [yay](https://github.com/Jguer/yay), this is all it takes:

   ```sh
   git clone https://github.com/adamentwistle/fingerless && yay -Bi fingerless/packaging/arch
   ```

   It also brings in [hypruse](https://github.com/IlyasKhallouki/hypruse), which does the pressing and typing. To update, run
   `git -C fingerless pull` and then the `yay` part again. To remove it, run `sudo pacman -R fingerless`.

2. Open Fingerless from your launcher and add your key in **Settings**.
3. Try something harmless first, like "open the calculator and work out 18% of 240".

<details>
<summary><b>On another system, or from the latest code</b></summary>
<br>

You need Hyprland, a C++20 compiler, CMake, and Qt 6 with its declarative, SVG and Wayland modules.

```sh
uv tool install hypruse        # tested with 0.16.1 and 0.17.0
git clone https://github.com/adamentwistle/fingerless
cd fingerless
bin/build
cmake --install build --prefix ~/.local
```

</details>

> [!TIP]
> To open it with a key on Omarchy, add this to `~/.config/hypr/bindings.lua`, with any keys you like:
> ```lua
> o.bind("SUPER + CTRL + J", "Fingerless", "fingerless")
> o.bind("SUPER + CTRL + SHIFT + J", "Speak to Fingerless", "fingerless listen")
> ```

## Pair it with your phone

You need [Thumbless](https://github.com/adamentwistle/thumbless/releases/latest) 0.12 or later on the phone, and
[Tailscale](https://tailscale.com) on both.

1. In Thumbless, turn on **Settings > Use from my computer**.
2. In Fingerless, open **Settings** and press **Pair** beside your phone.
3. Check that the phone shows the same six-character code, and tap **Allow** within a minute.

| You asked on | Where it asks before sending |
|---|---|
| **The phone**, for something on the computer | Both. Answer on whichever is nearer |
| **The computer**, for something on the phone | The phone. Turn on **Answer its questions from the computer** in Thumbless to answer on either |

A command from the phone can use the computer, but can't use it to reach back into the phone.

## Keys

| Key | Does |
|---|---|
| **Enter** | Run the command, or add to the one that is going |
| **Up**, **Down** | Go through earlier commands |
| **Ctrl+M** | Speak, then again when done |
| **Ctrl+Enter** | Allow what it asks |
| **Esc** | Say no, stop, or close |
| **Ctrl+N** | Start afresh |
| **Ctrl+,** | Settings |
| **Ctrl+W** | Close the window. It stays ready for half an hour so it opens at once, or for good once paired |
| **Ctrl+Q** | Quit |
| **F1** | Show these |

## How it works

```mermaid
flowchart LR
    A["You ask"] --> B["Read the window as text"]
    B --> C["Model picks the next step"]
    C --> D{"Would it send, pay,<br>run or delete?"}
    D -- No --> E["Press, type or scroll"]
    D -- Yes --> F["Ask you"]
    F -- "Allow" --> E
    F -- "No" --> H["Don't do it"]
    E --> B
    C -- "Finished" --> G["Tell you"]
```

It reads windows through Linux's accessibility support, the same way a screen reader does. It turns that support on when you open
its window or give it a command, and it stays on until you log out. You can switch this off in Settings under **Reading apps**. Slack and similar
apps only list their controls if Fingerless opened them. When an app lists nothing, it works from a picture of the window instead,
which is slower and less certain. Before it clicks on a picture, it checks that the spot still looks the same.

If your command names an open window or points at one ("this page", "the open chat"), it reads that window straight away to save
time. It doesn't read the others.

To look something up, it reads the public web page itself, without opening your browser. That request has no cookies or sign-ins
in it, and it refuses any address on your own computer or network. Ask it to *show* you a page to have it opened.

## Privacy and safety

| | |
|---|---|
| **What leaves your computer** | While a command runs, the names of your open windows, the text and pictures of those it works in, and the names of the files in a folder you ask it to open, go to the AI provider you chose, and through OpenRouter also to the maker of the model. When it looks something up, the website sees an ordinary visit from your address. A plain command done on the spot sends nothing, but the AI is told of it if you follow it with another within ten minutes. Opening the window connects to the provider, without sending anything yet. |
| **Your voice** | Goes through [Superwhisper](https://superwhisper.com), which comes with Omarchy. Unless you picked an offline model there, the recording goes to its service. Each spoken command stays in its history. |
| **Your phone** | The connection goes over Tailscale and nowhere else, and only the paired phone's key is accepted. |
| **Passwords** | It refuses to type into password fields. |
| **When locked** | It does nothing while the screen is locked. |
| **Your key** | Kept in `~/.config/fingerless/settings.json`, which only your user can read. It isn't encrypted. |

These always need your yes. The rules are in the program, not left to the AI, so a web page that talks the AI into something
still can't get past them:

- Pressing anything whose name says it sends, posts, pays, runs or deletes.
- Pressing Enter, except in a calculator, a search box or a browser's address bar. In a terminal, always.
- Typing a new line, any unusual key combination, and closing a window.
- Clicking something unnamed in a window with text it typed and hasn't sent.

It recognises risky buttons by their English names. An icon with no name can only be judged by what the AI says it is, so **it
can miss one**. Read what it asks before you allow it.

## Disclaimer

> [!WARNING]
> **Fingerless controls your real computer and your real accounts, and it can get things wrong.** It might message the wrong
> person, press the wrong button, or post, buy, run, change or delete something you didn't intend.
>
> It is experimental software, provided "as is", without warranty of any kind. **You use it at your own risk, and you are
> responsible for everything it does on your devices and in your accounts.** The authors and contributors are not
> responsible or liable for any action taken by the app or the AI models it uses, or for any resulting loss, damage, cost,
> message, purchase, data loss or account restriction.
>
> Watch it work, and don't use it for banking, medical, legal, emergency or other high-stakes tasks. Some apps don't allow
> automation, so check their terms first.

Fingerless is an independent project. It is not affiliated with or endorsed by Anthropic, OpenAI, Google, Omarchy, Hyprland,
Superwhisper or any other company or project named here. Their names and logos belong to them.

<details>
<summary><b>Finding your way around the code</b></summary>
<br>

| File | What it does |
|---|---|
| `agent.cpp` | The loop: ask the model, do the step, show it the window again |
| `brain.cpp` | Talks to the model |
| `instant.cpp` | Knows the plain commands that need no model |
| `dock.cpp` | Keeps the window at the top of the screen, through Hyprland |
| `hands.cpp` | Reads windows, presses and types, through hypruse |
| `links.cpp` | Finds the web addresses in an answer |
| `safety.cpp` | Decides what needs your yes |
| `phone.cpp`, `server.cpp` | Using the paired phone, and being used by it |
| `tailnet.cpp` | Finds your phone on Tailscale |
| `voice.cpp` | Listening, through Superwhisper |
| `Main.qml`, `Exchange.qml`, `SettingsPage.qml`, `Glyph.qml`, `Hand.qml` | Everything you see |

`bin/test` builds and runs the tests. `bin/strings` updates the list of texts after you change one.
`bin/timing origin/main` times that version against the one checked out, on your own desktop and with your own AI connection.
`QT_LOGGING_RULES="fingerless.steps.debug=true" fingerless` logs every step, including private text on screen.

</details>

## Contributing and licence

Bug reports, ideas and pull requests are welcome. [CONTRIBUTING.md](CONTRIBUTING.md) explains how.

The app is free to use, including at work. The code is here to read and improve, but **not to reuse in other projects or
redistribute**. The [licence](LICENSE) has the full terms.

## Thanks

[hypruse](https://github.com/IlyasKhallouki/hypruse) is the hands. The app's structure and theme support follow
[Omarchy](https://omarchy.org)'s own apps, by way of [Omacut](https://github.com/omacom/omacut) (MIT).

<p align="center"><br><img src="share/fingerless.svg" width="56" alt=""><br><sub>One thumb. No fingers needed.</sub></p>
