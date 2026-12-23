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

Android: the app opens a private copy of a document, so pictures linked by a relative path need access to the document's folder. When a document has such pictures, tap "Allow" in the bar under the toolbar and pick the folder; it is remembered for every document in it and its subfolders. Settings has "Forget all" to withdraw the access. Android does not let apps take the Download folder itself or a storage root, so pick a subfolder; Google Drive folders may not be offered.

Termux: Calligrus also runs inside [Termux](https://termux.dev) as an ordinary X11 desktop app (not the APK: this one has the desktop interface, with the mouse and keyboard, and needs [Termux:X11](https://github.com/termux/termux-x11) to show a window). Install the package with `pkg install ./calligrus-<version>-termux-aarch64.deb`, start the X server (`termux-x11 :1 &`), then `DISPLAY=:1 calligrus file.md`. Rendering is GPU-accelerated through `virglrenderer-android` when it is installed, which the package pulls in by default (the `calligrus` command starts its server for you); without it, or with `CALLIGRUS_SOFTWARE=1`, rendering is Mesa's software OpenGL (llvmpipe).

On Windows, `calligrus --register` adds it to "Open with" for `.md` and `.org` files (per user, no admin), and `calligrus --unregister` removes that again.

## Linux: app launcher and Open with

Run `calligrus --register` once. It writes `~/.local/share/applications/calligrus.desktop` (the menu entry that application launchers such as rofi's `drun` list, and that file managers offer under "Open with" for Markdown and Org files) and the icons under `~/.local/share/icons/hicolor`. The entry starts the program by its absolute path, so run `--register` again after moving the binary. `calligrus --unregister` removes exactly those files. Neither changes your default app for `.md`; set that in your desktop's settings.

For a system-wide install, `cmake --install build --component calligrus --prefix /usr/local` puts the program, the entry, the icons and the editor plugins under `/usr/local` (see [BUILDING.md](BUILDING.md)). The Linux archives also hold the same entry and icons in `share/`: copy that folder to `~/.local/share` and put `calligrus` on your `PATH`, or use `--register` instead.

To build it yourself, see [BUILDING.md](BUILDING.md).

## Usage

```sh
calligrus notes.md            # open a file (several files open in tabs)
calligrus --slides talk.md    # start in slides mode
calligrus --help              # every command-line option
calligrus --editors-dir       # print the folder of the editor plugins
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
| `J` / `K`, `g0` / `g$`, `^` | tab to the left / right, first / last tab, previous tab |
| `<<` / `>>`, `Ctrl+Shift+PageUp` / `PageDown`, or drag | move the tab |
| `x`, `X` or `Ctrl+Shift+T` | close the tab, reopen the last closed one |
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

The editor files (`editors/` below) are next to `calligrus` (or `calligrus.exe`) in the Windows zip and the Linux archives, and in `<prefix>/share/calligrus/editors` when installed (for example `/usr/local/share/calligrus/editors`, or `$PREFIX/share/calligrus/editors` in Termux); `calligrus --editors-dir` prints the folder.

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

The maths engine does not implement `\gdef`, `\edef`, `\global` or `\newenvironment`. Delimited
`\def` parameters produce an error, and definitions inside a group apply globally. In preview numbering,
environments not supported by the engine are unavailable, duplicate `\label`s are not rejected, and
`tagIndent` accepts only non-negative `em` values. A forward `\eqref` displays `??`, as in math-preview's separate
formula requests. Macro expansion is not a complete TeX token processor; complex optional-bracket and escaped-hash
cases may differ. Numbering may differ for nested or non-top-level multiline environments, and SVG labels do not
include MathJax's hyperlink IDs.

`calligrus-tex` also renders LaTeX tables (`tabular`, `tabular*`, `tabularx`, `table`, `table*`, with `booktabs`,
`\multicolumn`, `\multirow`, nested tabulars, `\makecell`, `\shortstack` and inline maths) and algorithms
(`algorithm2e`, `algpseudocode`/`algorithmicx` and `algorithmic`). Text is drawn with Latin Modern Math's glyphs; for
Times-based documents (`IEEEtran`, or `times`/`mathptmx`/`newtxtext`/`tgtermes` in the preamble) it uses TeX Gyre
Termes from the local TeX installation when found, and falls back to Latin Modern otherwise. No font is bundled for
this. `--preamble FILE` loads macros, `\SetKw...` definitions, package options, the class's caption style and
page/column widths
(`\documentclass` defaults for `article`/`report`/`book`/`IEEEtran`/`acmart`/`llncs`/`elsarticle`/`revtex4-2`/`amsart`,
`twocolumn`, `geometry`, and `\setlength`/`\addtolength` on `\textwidth`/`\columnwidth`/`\columnsep`). Normal floats
use `\columnwidth` and starred floats (`table*`, `algorithm*`) use `\textwidth`, falling back to `16cm` when unknown;
`--text-width LEN` overrides both. In `--math-preview` mode, a preamble-only request updates the session state
(including widths) and renders nothing, an optional `textWidth` string field overrides the width for that request, and
`Table` / `Algorithm` counters persist across requests and reset with `reset_numbering`.

### In-buffer LaTeX previews for Emacs

`editors/emacs/calligrus-tex.el` provides in-buffer SVG previews of LaTeX maths, tables and algorithms directly in
Emacs (`latex-mode`, `LaTeX-mode` / AUCTeX, and `tex-mode`), without running TeX, Ghostscript, Node, AUCTeX or
`math-preview`, and without writing any files next to the document.

```elisp
(add-to-list 'load-path "/path/to/calligrus/editors/emacs")
(require 'calligrus-tex)
```

`calligrus-tex-preview-mode` auto-enables in LaTeX/TeX buffers by default (`calligrus-tex-preview-auto-enable`) and
binds `calligrus-tex-preview-map` under `calligrus-tex-preview-prefix` (default `"C-c $"`). The map mirrors AUCTeX's
`preview-map` key for key (plus plain-letter forms and `C-l` for Org users):

| Key (under prefix) | Command |
|:---|:---|
| `C-p` / `p` / `C-l` | `calligrus-tex-preview-at-point` (toggles off if already previewed) |
| `C-r` / `r` | `calligrus-tex-preview-region` |
| `C-e` / `e` | `calligrus-tex-preview-environment` |
| `C-s` / `s` | `calligrus-tex-preview-section` |
| `C-b` / `b` | `calligrus-tex-preview-buffer` (resets numbering) |
| `C-d` / `d` | `calligrus-tex-preview-document` (resets numbering; follows open `\input`/`\include` buffers) |
| `C-c C-p` / `C-c C-r` / `C-c C-s` / `C-c C-b` / `C-c C-d` | Clear at point / region / section / buffer / document |
| `C-f` / `f` | `calligrus-tex-preview-reload-preamble` (re-reads preamble and drops cache) |
| `C-c C-f` / `c f` | `calligrus-tex-preview-restart` |
| `C-w` / `w` | `calligrus-tex-preview-copy-svg` |
| `C-i` / `i` | `calligrus-tex-preview-help` |

To keep Ctrl held down across the prefix, set `calligrus-tex-preview-prefix` to `"C-c C-x"` (free in AUCTeX, RefTeX
and `tex-mode`; Org uses it only in Org buffers), or `"C-c C-p"` to replace AUCTeX's preview prefix outright. Neither
is the default because Emacs reserves `C-c C-<letter>` for major modes.

Key defcustoms: `calligrus-tex-command` (default `'("calligrus-tex" "--math-preview")`), `calligrus-tex-text-width`
(nil = infer from preamble, or a length like `"8.9cm"`), `calligrus-tex-aux-directory` (nil = auto-detect `.aux`
next to master, in `.latexmkrc` `$out_dir`/`$aux_dir`, or in `build/`/`out/`/`_build/`), `calligrus-tex-scale`,
`calligrus-tex-preview-face` (`'default`), `calligrus-tex-preview-fit` (`t`, scales all table and algorithm previews in
a buffer by one shared window-width / `\textwidth` factor clamped to `[0.5, calligrus-tex-preview-fit-max-scale]` so
`table*` fills the window, column floats stay proportional, and maths stays at text size; re-fits every table and
algorithm preview in the buffer after window resizes, line-number toggles and text scaling, and never makes one wider
than the window; `nil` keeps non-fit sizes), `calligrus-tex-preview-fit-max-scale` (`3.0`),
`calligrus-tex-preview-slice-threshold` (`0.75`, nil disables slicing), `calligrus-tex-preview-slice-min-lines` (`2`),
`calligrus-tex-numbering-mode` (`"ams"`), `calligrus-tex-preview-prefix`, `calligrus-tex-preview-auto-enable` (`t`),
`calligrus-tex-preview-auto` (`nil`, re-render edited previews after `calligrus-tex-preview-auto-delay` once point
leaves).

Cross-references, citations and scrolling: if a compiled `.aux` file exists (found via AUCTeX `TeX-master`,
`%!TEX root`, or the current file, read-only and re-read when its modification time changes, including `\@input`
chapter `.aux` files), `\ref`, `\eqref`, `\autoref`, `\cref` and `\Cref` resolve to its `\newlabel` entries (taking
precedence over session counters) and `\cite`/`\citep`/`\citet` (and variants, with notes and multiple keys) resolve to
its `\bibcite` entries (`[?]` when unknown). Block previews taller than `calligrus-tex-preview-slice-threshold` of the
window height are sliced in whole device pixels only at SVG-reported safe-cut gaps (`data-calligrus-cuts`, at least
`calligrus-tex-preview-slice-min-lines` lines per strip) so scrolling stays smooth without cutting glyphs; shorter
previews stay a single image.

Doom Emacs snippet (binds the map under `SPC m p`):

```elisp
(use-package! calligrus-tex
  :load-path "/path/to/calligrus/editors/emacs"
  :commands (calligrus-tex-preview-mode calligrus-tex-preview-document)
  :hook ((latex-mode LaTeX-mode tex-mode) . calligrus-tex-preview-mode)
  :config
  ;; (setq calligrus-tex-preview-prefix "C-c C-x") ; or "C-c C-p"
  (map! :localleader
        :map (latex-mode-map LaTeX-mode-map tex-mode-map)
        (:prefix ("p" . "preview")
         "p" #'calligrus-tex-preview-at-point
         "r" #'calligrus-tex-preview-region
         "e" #'calligrus-tex-preview-environment
         "s" #'calligrus-tex-preview-section
         "b" #'calligrus-tex-preview-buffer
         "d" #'calligrus-tex-preview-document
         "f" #'calligrus-tex-preview-reload-preamble
         "F" #'calligrus-tex-preview-restart
         "w" #'calligrus-tex-preview-copy-svg
         "i" #'calligrus-tex-preview-help
         (:prefix ("c" . "clear")
          "p" #'calligrus-tex-preview-clear-at-point
          "r" #'calligrus-tex-preview-clear-region
          "s" #'calligrus-tex-preview-clear-section
          "b" #'calligrus-tex-preview-clear-buffer
          "d" #'calligrus-tex-preview-clear-document))))
```

Numbering and limitations: `calligrus-tex-preview-buffer` and `calligrus-tex-preview-document` reset counters and
render in document order so `Table n`, `Algorithm n` and equation numbers match the PDF. Single-item and region
previews use the session counters as the last run left them; run the buffer or document preview when numbers matter.
Requires an Emacs build with SVG support (`(image-type-available-p 'svg)`).

Tables and algorithms are a close approximation of LaTeX, not TeX itself. Known differences:
- Lines wrap only at spaces and explicit hyphens, because there is no hyphenation.
- Only Times is matched among class fonts. Libertine and Palatino documents use Latin Modern, maths is always Latin Modern, and Termes small caps are imitated with scaled capitals.
- Author-year citation styles are shown as bracketed labels.
- These are ignored: custom `\crefname`/`\autorefname`, `\renewcommand{\thetable}`, `\DeclareCaptionFormat`, and `\captionsetup` options other than `font`, `labelfont`, `textfont`, `labelsep`, `justification` and `singlelinecheck`.
- Rare `adjustbox` keys (`trim`, `clip`, `valign`, `angle`, `cfbox`) are ignored.
- algorithm2e language options other than English are not supported.
- Some algorithms differ from pdflatex by a few percent in height: nested end ticks and maths depth.
- Figures, section headings and footnotes are not previewed.
- Fitted previews do not shrink below half size.

If you prefer to keep `math-preview` instead of `calligrus-tex.el`, add the table and algorithm environments to
`math-preview-marks`:

```elisp
(with-eval-after-load 'math-preview
  (dolist (env '("tabular" "tabular*" "tabularx" "table" "table*"
                 "algorithm" "algorithm*" "algorithm2e"
                 "procedure" "function" "algorithmic"))
    (add-to-list 'math-preview-marks
                 (list (format "\\begin{%s}" env) (format "\\end{%s}" env)))))
```
