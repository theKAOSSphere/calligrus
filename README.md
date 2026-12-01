# Calligrus

A native Markdown and Org viewer with PDF export and editor integration that's not a browser!

![Calligrus showing a document with an outline, TeX maths, a Mermaid diagram and highlighted code in the Bearded Vivid Black theme](docs/screenshot/hero.png)

## Motivation

I work a lot with Markdown documents. It's a good format for documentation and all the AI models love it. I also work a lot with Org documents within Emacs, which works great, but wide tables are a chore. So I wanted a good viewer for both Markdown and Org documents that had the following features:
- Proper tables and code blocks, and syntax highlighting.
- Proper LaTeX math rendering.
- Full Mermaid diagram support.
- Proper Neovim and Emacs integration.
- PDF export.
- Slideshow mode for lightweight presentations.

Not surprisingly, pretty much everything that had even some of the features I wanted was just a browser in a trenchcoat! Everything I could find was either an Electron app, or just a front-end to invoke the system webview. I wanted something that's native and doesn't eat hundreds of megabytes of RAM just to start up! So I thought I'd see just how far I could get with the current generation of models. Turns out, the answer was surprisingly far! 

Everything here was made using the Claude family of models: `claude-opus-5-5` for the overall planning and direction, `claude-sonnet-5-5` and sometimes `claude-haiku-5-5` for implementations. My role was to guide the development, plan out the features, and hunt for bugs.

## Features

- **Markdown and Org**: GitHub-flavoured Markdown (tables, task lists, footnotes, callouts) and Org files (headlines, lists, tables, `#+begin_src` blocks, LaTeX fragments), parsed into the same document model.
- **TeX maths**: inline and display, typeset by its own layout engine with Latin Modern Math (`aligned`, matrices, `cases`, stretchy delimiters, `\tag`, …).
- **Mermaid**: all 23 diagram types rendered natively, no browser and no Node.
- **Syntax highlighting**: tree-sitter grammars for 21 languages, compiled in.
- **Vim-style keys**: `j`/`k`, counts, `gg`/`G`, `]]`/`[[` between headings, marks (`m` / `'`), `*` / `#`, `H` / `L` for back and forward. They can be turned off.
- **Tabs**, an **outline** panel, **find**, and a **recent files** popup.
- **15 themes**, including Dracula, Nord, Gruvbox, Solarized, Catppuccin, Tokyo Night, GitHub and Bearded Vivid Black. Press `t` to preview them live. You can also add your own.
- **Slides**: present any document with `F5`, with a presenter window, speaker notes and a clock.
- **PDF export**: pages (A4 or Letter) with real, selectable and searchable text, or slide decks.
- **Editor integration**: Emacs, Neovim and Vim show the buffer you're editing as you type, scroll along with your cursor, and Ctrl+click in the preview jumps back to that line.
- **Complex scripts**: Devanagari, Gujarati and other scripts are shaped properly, using system fonts for characters the bundled fonts don't have.
- **One file**: a single executable with fonts, themes and grammars built in. No runtime to install.

## Install

Download the archive for your system from the [Releases](../../releases) page, unzip it, and run `calligrus` (`calligrus.exe` on Windows). There's nothing to install. The archives and the Termux package also include `calligrus-tex`, the TeX renderer described in [Standalone TeX renderer](#standalone-tex-renderer), next to `calligrus`.

| System | Archive |
| --- | --- |
| Windows (x64) | `calligrus-<version>-windows-x64.zip` |
| Linux, x86-64 (64-bit PC) | `calligrus-<version>-linux-x64.tar.gz` |
| Linux, ARM64 (Raspberry Pi 3 and newer with a 64-bit system, other ARM boards) | `calligrus-<version>-linux-arm64.tar.gz` |
| Android (arm64) | `calligrus-<version>-android-arm64.apk` |
| Termux on Android (arm64, as a desktop app under Termux:X11) | `calligrus-<version>-termux-aarch64.deb` |

The Linux archives are built in `manylinux_2_28` containers and need glibc 2.28 or newer (Debian 10+, Ubuntu 20.04+, RHEL 8+, and anything newer). They link no C++ runtime or graphics library: the window system and OpenGL are loaded from the system when the program starts, so any machine with a working OpenGL 2.1 (or OpenGL ES 2.0) driver runs them.

Termux: Calligrus also runs inside [Termux](https://termux.dev) as an ordinary X11 desktop app (not the APK: this one has the desktop interface, with the mouse and keyboard, and needs [Termux:X11](https://github.com/termux/termux-x11) to show a window). Install the package with `pkg install ./calligrus-<version>-termux-aarch64.deb`, start the X server (`termux-x11 :1 &`), then `DISPLAY=:1 calligrus file.md`. Rendering is GPU-accelerated through `virglrenderer-android` when it is installed, which the package pulls in by default (the `calligrus` command starts its server for you); without it, or with `CALLIGRUS_SOFTWARE=1`, rendering is Mesa's software OpenGL (llvmpipe).

On Windows, `calligrus --register` adds it to "Open with" for `.md` and `.org` files (per user, no admin), and `calligrus --unregister` removes that again.

## Linux: app launcher and Open with

Run `calligrus --register` once. It writes `~/.local/share/applications/calligrus.desktop` (the menu entry that application launchers such as rofi's `drun` list, and that file managers offer under "Open with" for Markdown and Org files) and the icons under `~/.local/share/icons/hicolor`. The entry starts the program by its absolute path, so run `--register` again after moving the binary. `calligrus --unregister` removes exactly those files. Neither changes your default app for `.md`; set that in your desktop's settings.

For a system-wide install, `cmake --install build --component calligrus --prefix /usr/local` puts the program, the entry and the icons under `/usr/local` (see [BUILDING.md](BUILDING.md)). The Linux archives also hold the same entry and icons in `share/`: copy that folder to `~/.local/share` and put `calligrus` on your `PATH`, or use `--register` instead.

To build it yourself, see [BUILDING.md](BUILDING.md).

## Usage

```sh
calligrus notes.md            # open a file (several files open in tabs)
calligrus --slides talk.md    # start in slides mode
calligrus --help              # every command-line option
```

The first screen is a short tour of the keys. The most useful ones:

| Keys | What happens |
|:-----|:-------------|
| `j` / `k`, `d` / `u`, `gg` / `G` | scroll, half pages, top and bottom (with counts: `5j`) |
| `]]` / `[[` | next / previous heading |
| `o` or `Ctrl+B` | outline |
| `/` or `Ctrl+F`, then `n` / `N` | find |
| `t` | theme picker |
| `H` / `L`, `Alt+←` / `Alt+→` | back / forward |
| `m` + letter, `'` + letter | set a mark, jump to it |
| `Ctrl+O`, `Ctrl+Shift+O` | open a file in a new tab, recent files |
| `Ctrl+T`, `Ctrl+Tab`, `Ctrl+W` | open a file in a new tab (same as `Ctrl+O`), next tab, close tab |
| `F5` | slides on / off |

A common shell alias is `calli`:

```sh
alias calli=calligrus                             # bash / zsh
```
```powershell
Set-Alias calli calligrus                         # PowerShell, in $PROFILE
```

### PDF export from the command line

```sh
calligrus --export notes.pdf notes.md --pages                 # pages, A4, the light theme
calligrus --export notes.pdf notes.md --pages --paper letter --theme dracula --body-size 11
calligrus --export talk.pdf talk.md                          # the slides as a deck
```

`--body-size` is the text size in points (8 to 64); without it, the config's text size is used. `--base-dir DIR` resolves relative pictures and links from another folder, which is useful when the input comes from somewhere else.

## Configuration

Settings are changed in the app (the gear in the toolbar) and saved to `config.toml` in a `calligrus` folder:

- `$XDG_CONFIG_HOME/calligrus` if `XDG_CONFIG_HOME` is set,
- otherwise `~/.config/calligrus` if a `~/.config` folder exists (always on Linux),
- otherwise `%APPDATA%\calligrus` on Windows.

A folder that already exists in one of those places is always used. Your own themes go in `themes/` inside it. `CALLIGRUS_CONFIG` can point to a different config file.

## Editor integration

![Emacs editing an Org file with a wide table on the left, and the live Calligrus preview following the cursor on the right](docs/screenshot/editor.png)

### Emacs

```elisp
(add-to-list 'load-path "/path/to/calligrus/editors/emacs")
(require 'calligrus)
(setq calligrus-exe "/path/to/calligrus")
```

`M-x calligrus-toggle` in a Markdown or Org buffer opens the preview, and `M-x calligrus-stop` closes it. See [editors/emacs/README.org](editors/emacs/README.org) for the options.

### Neovim

```lua
vim.opt.rtp:append("/path/to/calligrus/editors/nvim")
require("calligrus").setup({ exe = "/path/to/calligrus" })
```

`:CalligrusToggle` opens the preview for the current buffer. See [editors/nvim/README.md](editors/nvim/README.md) for the options.

### Vim

```vim
set runtimepath+=/path/to/calligrus/editors/vim
let g:calligrus_exe = '/path/to/calligrus'
```

`:CalligrusToggle` opens the preview for the current buffer. See [editors/vim/README.md](editors/vim/README.md) for the options.

## Documentation

[spec/SPEC.md](spec/SPEC.md) is the detailed specification: every key, setting and behaviour, plus the test setup.

## Licence

Copyright (C) 2026 KαΩSS (theKAOSSphere).

Calligrus is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. See [LICENSE](LICENSE). The bundled fonts, libraries, grammars and the sources of the themes are listed with their licences in [THIRD-PARTY.md](THIRD-PARTY.md).

### Standalone TeX renderer

The separately built `calligrus-tex` renders a formula without opening a window. The maths font is embedded in the executable.

```sh
calligrus-tex '\frac{a}{b}' -o fraction.svg
calligrus-tex --inline --size 32 -o fraction.png '\frac{a}{b}'
printf '%s' 'x^2' | calligrus-tex
```

`--inline` selects text style; `--display` selects display style (the default). `--format svg|png` selects output format, defaulting to SVG; a `.svg` or `.png` output filename takes precedence. `-o FILE` writes to a file instead of stdout. `--scale N` scales the output, `--size PX` sets the PNG font size (default 16), and `--color '#rrggbb'` selects ink (default SVG `currentColor`, PNG black). PNG has a transparent background. `--help` and `--version` print usage and version.

For Emacs math-preview, set:

```elisp
(setq math-preview-command (list "calligrus-tex" "--math-preview"))
```

The protocol accepts TeX input and SVG output. It uses request `scale` and `inline` and the `svg.scale` configuration value. Formulas come out at the size MathJax gives them (1 ex = the maths font's x-height), slightly stem-darkened (0.015 em) so they keep MathJax's weight at the small sizes Emacs uses; the plain command line draws the font undarkened. It accepts user macros through `tex/macros` and keeps definitions across requests. `tex.tags` selects automatic equation numbering; labels and references persist across requests. Other MathJax configuration and measurement fields are ignored.

### Org LaTeX previews

Org's external preview process can call `calligrus-tex` for its temporary LaTeX files:

```elisp
(add-to-list 'org-preview-latex-process-alist
             '(calligrus :programs ("calligrus-tex")
               :description "Calligrus TeX to SVG"
               :message "Install calligrus-tex."
               :image-input-type "tex" :image-output-type "svg"
               :image-size-adjust (1.0 . 1.0)
               :latex-compiler ("calligrus-tex --latex-file %f --check")
               :image-converter ("calligrus-tex --latex-file %f --scale %S -o %O")))
(setq org-preview-latex-default-process 'calligrus)
```

The file mode reads the first maths fragment between the document markers. It uses `\newcommand`,
`\renewcommand`, undelimited `\def` and `\DeclareMathOperator` from the preamble; packages and other preamble
commands are ignored. Org foreground and background colours are supported in its `rgb` form. `--check` validates
without writing an image.

The maths engine does not implement `\let`, `\gdef`, `\edef`, `\global` or `\newenvironment`. Delimited
`\def` parameters produce an error, and definitions inside a group apply globally. In preview numbering, `alignat`
and other environments not supported by the engine are unavailable, duplicate `\label`s are not rejected, and
`tagIndent` accepts only non-negative `em` values. A forward `\eqref` displays `??`, as in math-preview's separate
formula requests. Macro expansion is not a complete TeX token processor; complex optional-bracket and escaped-hash
cases may differ. Numbering may differ for nested or non-top-level multiline environments, and SVG labels do not
include MathJax's hyperlink IDs.
