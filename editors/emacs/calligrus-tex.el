;;; calligrus-tex.el --- In-buffer LaTeX previews via calligrus-tex  -*- lexical-binding: t; -*-

;; Copyright (C) 2026 KαΩSS (theKAOSSphere)
;; Author: KαΩSS (theKAOSSphere)
;; URL: https://github.com/theKAOSSphere/calligrus
;; Version: 0.8.0
;; Package-Requires: ((emacs "27.1"))
;; Keywords: tex, latex, convenience, tools
;; SPDX-License-Identifier: GPL-3.0-or-later

;; This file is not part of GNU Emacs.

;; This program is free software: you can redistribute it and/or modify
;; it under the terms of the GNU General Public License as published by
;; the Free Software Foundation, either version 3 of the License, or
;; (at your option) any later version.

;; This program is distributed in the hope that it will be useful,
;; but WITHOUT ANY WARRANTY; without even the implied warranty of
;; MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
;; GNU General Public License for more details.

;; You should have received a copy of the GNU General Public License
;; along with this program.  If not, see <https://www.gnu.org/licenses/>.

;;; Commentary:

;; In-buffer SVG previews of LaTeX maths, tables and algorithms using a
;; long-running `calligrus-tex --math-preview' process per document.
;; Never runs TeX and never writes files next to the document.
;;
;; Works in `latex-mode', `LaTeX-mode' (AUCTeX) and `tex-mode', with no
;; dependency on AUCTeX, math-preview or `calligrus.el'.
;;
;; Keybindings mirror AUCTeX's `preview-map' under `calligrus-tex-preview-prefix'
;; (default "C-c $") when `calligrus-tex-preview-mode' is enabled.

;;; Code:

(require 'cl-lib)
(require 'subr-x)

;; Optional AUCTeX variables and functions (declared to keep byte-compiler quiet).
(defvar TeX-master)
(defvar text-scale-mode-amount)
(defvar text-scale-mode-step)
(declare-function TeX-in-comment "tex")
(declare-function LaTeX-verbatim-p "latex")

;;; Customization

(defgroup calligrus-tex nil
  "In-buffer LaTeX previews using `calligrus-tex'."
  :group 'tex
  :prefix "calligrus-tex-")

(defcustom calligrus-tex-command '("calligrus-tex" "--math-preview")
  "Command and arguments used to start `calligrus-tex' in preview mode.
Either a list of strings (PROGRAM ARG...) or a single program string."
  :type '(choice (repeat string) string))

(defcustom calligrus-tex-text-width nil
  "Optional LaTeX length overriding the preamble text width (e.g. \"8.9cm\").
When nil, `calligrus-tex' computes the width from the document preamble
(falling back to 16 cm when unknown)."
  :type '(choice (const :tag "From preamble" nil) string))

(defcustom calligrus-tex-aux-directory nil
  "Optional directory where the document's .aux file is located.
When non-nil, overrides the default search (master directory, latexmkrc
$out_dir/$aux_dir, build/, out/, _build/)."
  :type '(choice (const :tag "Auto-detect" nil) directory))

(defcustom calligrus-tex-scale 1.0
  "Scale multiplier for preview SVGs on top of the buffer font size."
  :type 'number)

(defcustom calligrus-tex-numbering-mode "ams"
  "Automatic equation numbering mode sent to `calligrus-tex' (none, ams, all)."
  :type '(choice (const "none") (const "ams") (const "all")))

(defcustom calligrus-tex-preview-auto nil
  "When non-nil, automatically re-render an edited preview once point leaves it."
  :type 'boolean)

(defcustom calligrus-tex-preview-auto-delay 0.6
  "Idle delay in seconds before re-rendering an edited preview."
  :type 'number)

(defcustom calligrus-tex-preview-face 'default
  "Face whose foreground colour is used for rendered previews."
  :type 'face)

(defcustom calligrus-tex-preview-slice-threshold 0.75
  "Slice a tall block preview when its height exceeds this fraction of the window.
Measured against the body height of the window showing the buffer (or the
selected window).  Set to nil to disable slicing and always use one image."
  :type '(choice (const :tag "Disable slicing" nil) number))

(defcustom calligrus-tex-preview-slice-min-lines 2
  "Minimum height of each sliced preview strip, in default text lines."
  :type 'integer)

(defcustom calligrus-tex-preview-fit t
  "When non-nil, scale table and algorithm previews to fit the window width.
Every table and algorithm in a buffer shares one factor: window body width
divided by the document's \\textwidth, so table* fills the window, column
floats keep their true proportion, and maths previews stay at text size."
  :type 'boolean)

(defcustom calligrus-tex-preview-fit-max-scale 3.0
  "Maximum zoom factor for `calligrus-tex-preview-fit' relative to non-fit size."
  :type 'number)

(defconst calligrus-tex--fit-min-scale 0.5
  "Minimum zoom factor for `calligrus-tex-preview-fit' so text stays legible.")

(defconst calligrus-tex--fit-resize-threshold-px 16
  "Minimum window width change in pixels before refitting table/algo previews.")

(defconst calligrus-tex--fit-margin-px 12
  "Safety margin in pixels subtracted from available width for cursor/fringe.")

(defface calligrus-tex-preview-error-face
  '((t :underline (:color "red" :style wave)))
  "Face placed over LaTeX source that failed to render."
  :group 'calligrus-tex)

(defface calligrus-tex-preview-error-badge-face
  '((t :inherit error :weight bold))
  "Face for the short error badge shown after a failed preview."
  :group 'calligrus-tex)

;;; Keymaps

(defvar calligrus-tex-preview-map
  (let ((map (make-sparse-keymap)))
    ;; Mirror AUCTeX's preview-map key for key, plus plain-letter forms and C-l.
    (define-key map (kbd "C-p") #'calligrus-tex-preview-at-point)
    (define-key map (kbd "p")   #'calligrus-tex-preview-at-point)
    (define-key map (kbd "C-l") #'calligrus-tex-preview-at-point)
    (define-key map (kbd "l")   #'calligrus-tex-preview-at-point)
    (define-key map (kbd "C-r") #'calligrus-tex-preview-region)
    (define-key map (kbd "r")   #'calligrus-tex-preview-region)
    (define-key map (kbd "C-e") #'calligrus-tex-preview-environment)
    (define-key map (kbd "e")   #'calligrus-tex-preview-environment)
    (define-key map (kbd "C-s") #'calligrus-tex-preview-section)
    (define-key map (kbd "s")   #'calligrus-tex-preview-section)
    (define-key map (kbd "C-b") #'calligrus-tex-preview-buffer)
    (define-key map (kbd "b")   #'calligrus-tex-preview-buffer)
    (define-key map (kbd "C-d") #'calligrus-tex-preview-document)
    (define-key map (kbd "d")   #'calligrus-tex-preview-document)
    (define-key map (kbd "C-f") #'calligrus-tex-preview-reload-preamble)
    (define-key map (kbd "f")   #'calligrus-tex-preview-reload-preamble)
    (define-key map (kbd "C-i") #'calligrus-tex-preview-help)
    (define-key map (kbd "i")   #'calligrus-tex-preview-help)
    (define-key map (kbd "C-w") #'calligrus-tex-preview-copy-svg)
    (define-key map (kbd "w")   #'calligrus-tex-preview-copy-svg)
    ;; Clearing and restart under C-c (and plain c)
    (define-key map (kbd "C-c C-p") #'calligrus-tex-preview-clear-at-point)
    (define-key map (kbd "C-c p")   #'calligrus-tex-preview-clear-at-point)
    (define-key map (kbd "c p")     #'calligrus-tex-preview-clear-at-point)
    (define-key map (kbd "C-c C-r") #'calligrus-tex-preview-clear-region)
    (define-key map (kbd "C-c r")   #'calligrus-tex-preview-clear-region)
    (define-key map (kbd "c r")     #'calligrus-tex-preview-clear-region)
    (define-key map (kbd "C-c C-s") #'calligrus-tex-preview-clear-section)
    (define-key map (kbd "C-c s")   #'calligrus-tex-preview-clear-section)
    (define-key map (kbd "c s")     #'calligrus-tex-preview-clear-section)
    (define-key map (kbd "C-c C-b") #'calligrus-tex-preview-clear-buffer)
    (define-key map (kbd "C-c b")   #'calligrus-tex-preview-clear-buffer)
    (define-key map (kbd "c b")     #'calligrus-tex-preview-clear-buffer)
    (define-key map (kbd "C-c C-d") #'calligrus-tex-preview-clear-document)
    (define-key map (kbd "C-c d")   #'calligrus-tex-preview-clear-document)
    (define-key map (kbd "c d")     #'calligrus-tex-preview-clear-document)
    (define-key map (kbd "C-c C-f") #'calligrus-tex-preview-restart)
    (define-key map (kbd "C-c f")   #'calligrus-tex-preview-restart)
    (define-key map (kbd "c f")     #'calligrus-tex-preview-restart)
    map)
  "Keymap for `calligrus-tex-preview' commands, mirroring AUCTeX's `preview-map'.")

(defvar calligrus-tex-preview-mode-map (make-sparse-keymap)
  "Minor-mode keymap for `calligrus-tex-preview-mode'.")

(defun calligrus-tex--set-prefix (sym val)
  "Update `calligrus-tex-preview-mode-map' when SYM changes to VAL."
  (when (and (boundp sym) (symbol-value sym))
    (define-key calligrus-tex-preview-mode-map (kbd (symbol-value sym)) nil))
  (set-default sym val)
  (when (and val (not (string-empty-p val)))
    (define-key calligrus-tex-preview-mode-map (kbd val) calligrus-tex-preview-map)))

(defcustom calligrus-tex-preview-prefix "C-c $"
  "Prefix key for `calligrus-tex-preview-map' in `calligrus-tex-preview-mode'.
Applied immediately when changed.  Alternatives are \"C-c C-x\" or \"C-c C-p\"."
  :type 'string
  :set #'calligrus-tex--set-prefix)

(defvar calligrus-tex--overlay-map
  (let ((map (make-sparse-keymap)))
    (define-key map [mouse-1] #'calligrus-tex--toggle-overlay-click)
    (define-key map (kbd "RET") #'calligrus-tex--toggle-overlay-at-point)
    (define-key map (kbd "<return>") #'calligrus-tex--toggle-overlay-at-point)
    map)
  "Keymap active on a preview overlay.")

;;; Environment lists (kept in sync with src/latex/preamble.cpp and src/texmath/parse.cpp)

(defconst calligrus-tex--math-envs
  '("equation" "equation*" "align" "align*" "gather" "gather*" "multline" "multline*"
    "flalign" "flalign*" "alignat" "alignat*" "eqnarray" "eqnarray*"
    "displaymath" "math")
  "Display math environments supported by `calligrus-tex'.")

(defconst calligrus-tex--text-envs
  '("tabular" "tabular*" "tabularx" "table" "table*"
    "algorithm" "algorithm*" "algorithm2e" "procedure" "function" "algorithmic")
  "Table and algorithm environments routed to the text renderer.")

(defconst calligrus-tex--all-envs
  (append calligrus-tex--math-envs calligrus-tex--text-envs)
  "All previewable LaTeX environments.")

(defconst calligrus-tex--skip-envs
  '("verbatim" "verbatim*" "lstlisting" "minted" "comment")
  "Environments whose contents are never scanned for previews.")

;;; Internal state

(cl-defstruct calligrus-tex--session
  key              ; canonical master file path or buffer
  proc             ; process object
  partial          ; incomplete stdout string
  (next-id 1)      ; monotonically increasing JSON request id
  pending          ; hash-table: id -> job plist
  preamble-hash    ; sha1 of last sent preamble + aux labels
  aux-path         ; last read .aux file path
  aux-mtime        ; last read .aux file modification time
  aux-newlabels    ; cached \newlabel lines extracted from .aux
  textwidth-ex     ; document \textwidth in SVG ex units from preamble reply
  buffers          ; list of live buffers associated with this session
  cache            ; hash-table: cache-key -> svg string
  (request-count 0)) ; count of JSON requests sent (excluding preamble-only)

(defvar calligrus-tex--sessions (make-hash-table :test 'equal)
  "Map from document master key to `calligrus-tex--session'.")

(defvar calligrus-tex--svg-warned nil
  "Non-nil once the missing-SVG warning has been shown.")

(defvar calligrus-tex--force-no-svg nil
  "Internal test hook: when non-nil, pretend Emacs has no SVG support.")

(defvar-local calligrus-tex--auto-pending nil
  "List of (BEG-MARKER . END-MARKER) edited previews awaiting auto re-render.")

(defvar-local calligrus-tex--auto-timer nil
  "Idle timer for `calligrus-tex-preview-auto' in the current buffer.")

(defvar-local calligrus-tex--last-fit-width nil
  "Last window body width in pixels used for `calligrus-tex-preview-fit'.")

(defvar-local calligrus-tex--resize-timer nil
  "Idle timer for refitting table/algorithm previews after a window resize.")

(defvar-local calligrus-tex--refit-step-timer nil
  "Background timer stepping through off-screen previews during a refit pass.")

(defvar-local calligrus-tex--refit-gen 0
  "Generation counter used to cancel superseded refit passes.")

;;; Master file and preamble helpers

(defun calligrus-tex--magic-tex-root ()
  "Return the file named by a `%!TEX root = ...' comment in the first 20 lines."
  (save-excursion
    (goto-char (point-min))
    (let ((limit (save-excursion (forward-line 20) (point)))
          (case-fold-search t))
      (when (re-search-forward "^%[ \t]*![ \t]*TEX[ \t]+root[ \t]*=[ \t]*\\([^ \t\r\n]+\\)" limit t)
        (string-trim (match-string-no-properties 1))))))

(defun calligrus-tex--master-file (&optional buffer)
  "Return the canonical master file path for BUFFER, or BUFFER itself if unsaved.
Checks AUCTeX `TeX-master', then `%!TEX root = ...', then the file itself."
  (with-current-buffer (or buffer (current-buffer))
    (let ((dir (if buffer-file-name (file-name-directory buffer-file-name) default-directory))
          (root-rel nil))
      (cond
       ((and (boundp 'TeX-master) (stringp TeX-master))
        (setq root-rel TeX-master))
       ((setq root-rel (calligrus-tex--magic-tex-root))))
      (cond
       (root-rel
        (let ((cand (expand-file-name root-rel dir)))
          (cond
           ((file-exists-p cand) (file-truename cand))
           ((file-exists-p (concat cand ".tex")) (file-truename (concat cand ".tex")))
           (t cand))))
       (buffer-file-name (file-truename buffer-file-name))
       (t (current-buffer))))))

(defun calligrus-tex--latexmkrc-dirs (dir)
  "Return any $aux_dir / $out_dir directories from .latexmkrc or latexmkrc in DIR."
  (let ((dirs nil))
    (dolist (rc '(".latexmkrc" "latexmkrc"))
      (let ((path (expand-file-name rc dir)))
        (when (file-readable-p path)
          (with-temp-buffer
            (insert-file-contents path)
            (goto-char (point-min))
            (while (re-search-forward
                    "\\$\\(?:aux_dir\\|out_dir\\)[ \t]*=[ \t]*['\"]\\([^'\"]+\\)['\"]" nil t)
              (let ((d (string-trim (match-string-no-properties 1))))
                (unless (string-empty-p d)
                  (push (expand-file-name d dir) dirs))))))))
    (nreverse dirs)))

(defun calligrus-tex--find-aux-file (master)
  "Find the .aux file corresponding to MASTER file path (read-only), or nil."
  (when (stringp master)
    (let* ((dir (file-name-directory master))
           (aux-name (concat (file-name-base master) ".aux"))
           (candidates
            (if (and calligrus-tex-aux-directory (stringp calligrus-tex-aux-directory)
                     (not (string-empty-p calligrus-tex-aux-directory)))
                (list (expand-file-name aux-name (expand-file-name calligrus-tex-aux-directory dir)))
              (append (list (expand-file-name aux-name dir))
                      (mapcar (lambda (d) (expand-file-name aux-name d))
                              (calligrus-tex--latexmkrc-dirs dir))
                      (mapcar (lambda (sub) (expand-file-name aux-name (expand-file-name sub dir)))
                              '("build" "out" "_build"))))))
      (cl-find-if #'file-readable-p candidates))))

(defun calligrus-tex--read-aux-newlabels (aux-file &optional visited depth)
  "Read \\newlabel and \\bibcite lines from AUX-FILE and \\@input .aux files."
  (let ((seen (or visited (make-hash-table :test 'equal)))
        (d (or depth 0))
        (out nil))
    (when (and aux-file (< d 8) (file-readable-p aux-file))
      (let ((canon (file-truename aux-file)))
        (unless (gethash canon seen)
          (puthash canon t seen)
          (let ((aux-dir (file-name-directory canon)))
            (with-temp-buffer
              (insert-file-contents canon)
              (goto-char (point-min))
              (while (not (eobp))
                (let ((line (buffer-substring-no-properties
                             (line-beginning-position) (line-end-position))))
                  (cond
                   ((or (string-prefix-p "\\newlabel{" line)
                        (string-prefix-p "\\bibcite{" line))
                    (push line out))
                   ((string-match "^\\\\@input{\\([^}]+\\)}" line)
                    (let* ((child-rel (string-trim (match-string 1 line)))
                           (child (expand-file-name child-rel aux-dir))
                           (sub (calligrus-tex--read-aux-newlabels child seen (1+ d))))
                      (when sub (push sub out))))))
                (forward-line 1)))))))
    (mapconcat #'identity (nreverse out) "\n")))

(defun calligrus-tex--extract-preamble (text)
  "Return the preamble of TEXT (everything before \\begin{document}), or nil."
  (when (string-match "\\\\begin{document}" text)
    (substring text 0 (match-beginning 0))))

(defun calligrus-tex--read-preamble (&optional buffer)
  "Read the preamble string for BUFFER's document (from master file if present)."
  (let* ((buf (or buffer (current-buffer)))
         (master (calligrus-tex--master-file buf)))
    (cond
     ((bufferp master)
      (with-current-buffer master
        (calligrus-tex--extract-preamble
         (buffer-substring-no-properties (point-min) (point-max)))))
     ((stringp master)
      (let ((mbuf (find-buffer-visiting master)))
        (cond
         (mbuf
          (with-current-buffer mbuf
            (calligrus-tex--extract-preamble
             (buffer-substring-no-properties (point-min) (point-max)))))
         ((file-readable-p master)
          (with-temp-buffer
            (insert-file-contents master)
            (calligrus-tex--extract-preamble
             (buffer-substring-no-properties (point-min) (point-max)))))
         (t
          (with-current-buffer buf
            (calligrus-tex--extract-preamble
             (buffer-substring-no-properties (point-min) (point-max))))))))
     (t nil))))

(defun calligrus-tex--document-buffers (&optional buffer)
  "Return all open buffers belonging to BUFFER's document in document order.
Includes master buffer and open buffers referenced by \\input or \\include."
  (let* ((buf (or buffer (current-buffer)))
         (master (calligrus-tex--master-file buf))
         (master-buf (cond
                      ((bufferp master) master)
                      ((stringp master) (or (find-buffer-visiting master) buf))
                      (t buf)))
         (seen (make-hash-table :test 'eq))
         (result nil))
    (cl-labels
        ((visit (b depth)
           (when (and (buffer-live-p b) (< depth 8) (not (gethash b seen)))
             (puthash b t seen)
             (push b result)
             (let ((dir (with-current-buffer b
                          (if buffer-file-name
                              (file-name-directory buffer-file-name)
                            default-directory))))
               (with-current-buffer b
                 (save-excursion
                   (goto-char (point-min))
                   (while (re-search-forward "\\\\\\(?:input\\|include\\){\\([^}]+\\)}" nil t)
                     (unless (calligrus-tex--in-comment-p (match-beginning 0))
                       (let* ((raw (string-trim (match-string-no-properties 1)))
                              (f1 (expand-file-name raw dir))
                              (f2 (if (string-suffix-p ".tex" f1) f1 (concat f1 ".tex")))
                              (child (or (find-buffer-visiting f1)
                                         (find-buffer-visiting f2))))
                         (when child (visit child (1+ depth))))))))))))
      (visit master-buf 0)
      (unless (gethash buf seen)
        (push buf result))
      (nreverse result))))

;;; Syntax and scanning

(defun calligrus-tex--escaped-p (pos)
  "Return non-nil if POS is preceded by an odd number of backslashes."
  (let ((n 0) (p (1- pos)))
    (while (and (>= p (point-min)) (eq (char-after p) ?\\))
      (setq n (1+ n) p (1- p)))
    (= (mod n 2) 1)))

(defun calligrus-tex--in-comment-p (pos)
  "Return non-nil if POS is inside a LaTeX % comment."
  (if (and (fboundp 'TeX-in-comment) (derived-mode-p 'LaTeX-mode))
      (save-excursion (goto-char pos) (TeX-in-comment))
    (save-excursion
      (goto-char pos)
      (let ((bol (line-beginning-position))
            (found nil))
        (goto-char bol)
        (while (and (not found) (search-forward "%" pos t))
          (unless (calligrus-tex--escaped-p (1- (point)))
            (setq found t)))
        found))))

(defun calligrus-tex--find-matching-end (env pos limit)
  "Find matching \\end{ENV} after POS up to LIMIT; return end position."
  (let ((open-re (concat "\\\\begin{" (regexp-quote env) "}"))
        (both-re (concat "\\\\\\(?:begin\\|end\\){" (regexp-quote env) "}"))
        (depth 1)
        (end nil))
    (save-excursion
      (goto-char pos)
      (while (and (> depth 0) (re-search-forward both-re limit t))
        (unless (calligrus-tex--in-comment-p (match-beginning 0))
          (if (string-match-p open-re (match-string-no-properties 0))
              (setq depth (1+ depth))
            (setq depth (1- depth))
            (when (= depth 0)
              (setq end (point)))))))
    end))

(defun calligrus-tex--body-bounds ()
  "Return (BEG . END) of the document body in the current buffer."
  (save-excursion
    (let ((beg (point-min))
          (end (point-max)))
      (goto-char (point-min))
      (while (re-search-forward "\\\\begin{document}" nil t)
        (unless (calligrus-tex--in-comment-p (match-beginning 0))
          (setq beg (point))
          (goto-char (point-max))))
      (goto-char (point-max))
      (when (re-search-backward "\\\\end{document}" beg t)
        (unless (calligrus-tex--in-comment-p (match-beginning 0))
          (setq end (match-beginning 0))))
      (cons beg end))))

(cl-defstruct calligrus-tex--item
  beg      ; buffer start position (inclusive)
  end      ; buffer end position (exclusive)
  payload  ; source string sent to calligrus-tex
  inline   ; non-nil for $...$ and \(...\)
  env)     ; environment name or nil for math delimiters

(defun calligrus-tex--scan-body ()
  "Scan the current buffer's document body for outermost previewable LaTeX items.
Respects comments, verbatim/lstlisting/minted/comment environments, \\verb,
escaped \\$, and outermost-environment nesting so nothing inside a previewed
table, algorithm or math environment is ever returned separately."
  (let* ((body (calligrus-tex--body-bounds))
         (scan-beg (car body))
         (scan-end (cdr body))
         (items nil)
         (pos scan-beg))
    (save-excursion
      (while (< pos scan-end)
        (goto-char pos)
        (let ((ch (char-after pos)))
          (cond
           ;; Comments: skip to end of line
           ((and (eq ch ?%) (not (calligrus-tex--escaped-p pos)))
            (forward-line 1)
            (setq pos (point)))

           ;; Backslash constructs: \verb, \begin{...}, \(...\), \[...\]
           ((eq ch ?\\)
            (cond
             ;; Escaped character like \$, \%, \\
             ((and (< (1+ pos) scan-end)
                   (not (<= ?a (char-after (1+ pos)) ?z))
                   (not (<= ?A (char-after (1+ pos)) ?Z))
                   (not (memq (char-after (1+ pos)) '(?\( ?\[))))
              (setq pos (+ pos 2)))

             ;; \verb|...| or \verb*|...|
             ((looking-at "\\\\verb\\*?\\([^[:space:]\n]\\)")
              (let ((delim (match-string-no-properties 1)))
                (goto-char (match-end 0))
                (if (search-forward delim (min scan-end (line-end-position)) t)
                    (setq pos (point))
                  (setq pos (min scan-end (line-end-position))))))

             ;; \( ... \)
             ((looking-at "\\\\(")
              (let ((start pos)
                    (inner (+ pos 2))
                    (found nil))
                (goto-char inner)
                (while (and (not found) (search-forward "\\)" scan-end t))
                  (unless (calligrus-tex--escaped-p (- (point) 2))
                    (setq found (point))))
                (if found
                    (progn
                      (push (make-calligrus-tex--item
                             :beg start :end found
                             :payload (buffer-substring-no-properties inner (- found 2))
                             :inline t :env nil)
                            items)
                      (setq pos found))
                  (setq pos (+ pos 2)))))

             ;; \[ ... \]
             ((looking-at "\\\\\\[")
              (let ((start pos)
                    (inner (+ pos 2))
                    (found nil))
                (goto-char inner)
                (while (and (not found) (search-forward "\\]" scan-end t))
                  (unless (calligrus-tex--escaped-p (- (point) 2))
                    (setq found (point))))
                (if found
                    (progn
                      (push (make-calligrus-tex--item
                             :beg start :end found
                             :payload (buffer-substring-no-properties inner (- found 2))
                             :inline nil :env nil)
                            items)
                      (setq pos found))
                  (setq pos (+ pos 2)))))

             ;; \begin{env}
             ((looking-at "\\\\begin{\\([^}]+\\)}")
              (let* ((env (string-trim (match-string-no-properties 1)))
                     (start pos)
                     (after-begin (match-end 0)))
                (cond
                 ;; Skipped verbatim/comment environments
                 ((member env calligrus-tex--skip-envs)
                  (let ((close (calligrus-tex--find-matching-end env after-begin scan-end)))
                    (setq pos (or close scan-end))))
                 ;; Previewable environment (outermost wins!)
                 ((member env calligrus-tex--all-envs)
                  (let ((close (calligrus-tex--find-matching-end env after-begin scan-end)))
                    (if close
                        (let ((payload (if (member env '("displaymath" "math"))
                                           (buffer-substring-no-properties
                                            after-begin (- close (+ 6 (length env))))
                                         (buffer-substring-no-properties start close))))
                          (push (make-calligrus-tex--item
                                 :beg start :end close
                                 :payload payload
                                 :inline (string= env "math")
                                 :env env)
                                items)
                          (setq pos close))
                      (setq pos after-begin))))
                 ;; Any other environment: step past \begin{...} and scan inside it
                 (t
                  (setq pos after-begin)))))

             ;; Other control word: advance past it
             (t
              (if (looking-at "\\\\[A-Za-z]+")
                  (setq pos (match-end 0))
                (setq pos (1+ pos))))))

           ;; Dollar maths: $$...$$ and $...$
           ((and (eq ch ?$) (not (calligrus-tex--escaped-p pos)))
            (let* ((dbl (and (< (1+ pos) scan-end) (eq (char-after (1+ pos)) ?$)))
                   (start pos)
                   (inner (+ pos (if dbl 2 1)))
                   (delim (if dbl "$$" "$"))
                   (found nil))
              (goto-char inner)
              (while (and (not found) (search-forward delim scan-end t))
                (let ((mstart (- (point) (length delim))))
                  (unless (or (calligrus-tex--escaped-p mstart)
                              (calligrus-tex--in-comment-p mstart))
                    (setq found (point)))))
              (if found
                  (let ((payload (buffer-substring-no-properties inner (- found (length delim)))))
                    (unless (string-empty-p (string-trim payload))
                      (push (make-calligrus-tex--item
                             :beg start :end found
                             :payload payload
                             :inline (not dbl) :env nil)
                            items))
                    (setq pos found))
                (setq pos inner))))

           ;; Ordinary character: jump quickly to next interesting character
           (t
            (skip-chars-forward "^%\\\\$" scan-end)
            (setq pos (point))))))
      (nreverse items))))

(defun calligrus-tex--scan-region (beg end)
  "Return outermost previewable LaTeX items overlapping region BEG..END.
Always scans from the document body so items inside a previewed table or
algorithm are never returned separately even when BEG..END starts inside one."
  (let ((lo (min beg end))
        (hi (max beg end)))
    (cl-remove-if-not
     (lambda (it)
       (let ((ib (calligrus-tex--item-beg it))
             (ie (calligrus-tex--item-end it)))
         (if (= lo hi)
             (and (<= ib lo) (<= lo ie))
           (and (< ib hi) (> ie lo)))))
     (calligrus-tex--scan-body))))

(defun calligrus-tex--item-at-point (&optional pos)
  "Return the outermost previewable item containing POS (default point), or nil."
  (let ((pt (or pos (point))))
    (cl-find-if (lambda (it)
                  (and (<= (calligrus-tex--item-beg it) pt)
                       (<= pt (calligrus-tex--item-end it))))
                (calligrus-tex--scan-body))))

(defun calligrus-tex--environment-at-point (&optional pos)
  "Return the outermost previewable environment around POS (default point), or nil."
  (let ((it (calligrus-tex--item-at-point pos)))
    (when (and it (calligrus-tex--item-env it))
      it)))

(defun calligrus-tex--section-bounds (&optional pos)
  "Return (BEG . END) of the LaTeX section containing POS."
  (let* ((pt (or pos (point)))
         (body (calligrus-tex--body-bounds))
         (levels '(("part" . 0) ("chapter" . 1) ("section" . 2)
                   ("subsection" . 3) ("subsubsection" . 4)))
         (sec-re "\\\\\\(part\\|chapter\\|section\\|subsection\\|subsubsection\\)\\*?\\(?:\\[[^]]*\\]\\)?{")
         (sec-beg (car body))
         (sec-level 2)
         (sec-end (cdr body)))
    (save-excursion
      (goto-char pt)
      (let ((found nil))
        (while (and (not found) (re-search-backward sec-re (car body) t))
          (unless (calligrus-tex--in-comment-p (match-beginning 0))
            (setq sec-beg (match-beginning 0)
                  sec-level (or (cdr (assoc (match-string-no-properties 1) levels)) 2)
                  found t))))
      (goto-char (if (> sec-beg (car body)) (1+ sec-beg) (car body)))
      (let ((done nil))
        (while (and (not done) (re-search-forward sec-re (cdr body) t))
          (unless (calligrus-tex--in-comment-p (match-beginning 0))
            (let ((lvl (or (cdr (assoc (match-string-no-properties 1) levels)) 2)))
              (when (<= lvl sec-level)
                (setq sec-end (match-beginning 0)
                      done t)))))))
    (cons sec-beg sec-end)))

;;; Process management and protocol v5

(defun calligrus-tex--command-list ()
  "Return the command list to invoke `calligrus-tex --math-preview'."
  (let* ((base (if (stringp calligrus-tex-command)
                   (list calligrus-tex-command "--math-preview")
                 (copy-sequence calligrus-tex-command)))
         (cfg (json-serialize `((tex . ((tags . ,calligrus-tex-numbering-mode)))))))
    (append base (list cfg))))

(defun calligrus-tex--get-session (&optional buffer)
  "Return or create the `calligrus-tex--session' for BUFFER's document."
  (let* ((buf (or buffer (current-buffer)))
         (key (calligrus-tex--master-file buf))
         (sess (gethash key calligrus-tex--sessions)))
    (unless sess
      (setq sess (make-calligrus-tex--session
                  :key key
                  :partial ""
                  :pending (make-hash-table :test 'eql)
                  :cache (make-hash-table :test 'equal)))
      (puthash key sess calligrus-tex--sessions))
    (unless (memq buf (calligrus-tex--session-buffers sess))
      (push buf (calligrus-tex--session-buffers sess))
      (with-current-buffer buf
        (add-hook 'kill-buffer-hook #'calligrus-tex--on-buffer-kill nil t)))
    sess))

(defun calligrus-tex--ensure-process (sess)
  "Ensure SESS has a live `calligrus-tex' process, restarting it if needed."
  (let ((proc (calligrus-tex--session-proc sess)))
    (unless (and proc (process-live-p proc))
      (let ((cmd (calligrus-tex--command-list)))
        (setq proc (make-process
                    :name "calligrus-tex"
                    :command cmd
                    :coding 'utf-8-unix
                    :noquery t
                    :connection-type 'pipe
                    :filter (lambda (_p chunk)
                              (calligrus-tex--process-filter sess chunk))
                    :sentinel (lambda (_p _event)
                                (calligrus-tex--process-sentinel sess))))
        (setf (calligrus-tex--session-proc sess) proc
              (calligrus-tex--session-partial sess) ""
              (calligrus-tex--session-preamble-hash sess) nil)))
    proc))

(defun calligrus-tex--kill-session (sess)
  "Stop SESS's process and remove SESS from the session table."
  (when sess
    (let ((proc (calligrus-tex--session-proc sess)))
      (when (and proc (process-live-p proc))
        (delete-process proc)))
    (setf (calligrus-tex--session-proc sess) nil)
    (clrhash (calligrus-tex--session-pending sess))
    (remhash (calligrus-tex--session-key sess) calligrus-tex--sessions)))

(defun calligrus-tex--on-buffer-kill ()
  "Remove current buffer from its session; kill process when last buffer closes."
  (let* ((buf (current-buffer))
         (key (calligrus-tex--master-file buf))
         (sess (gethash key calligrus-tex--sessions)))
    (when sess
      (setf (calligrus-tex--session-buffers sess)
            (cl-remove-if (lambda (b) (or (eq b buf) (not (buffer-live-p b))))
                          (calligrus-tex--session-buffers sess)))
      (when (null (calligrus-tex--session-buffers sess))
        (calligrus-tex--kill-session sess)))))

(defun calligrus-tex--process-sentinel (sess)
  "Clean up pending requests if SESS's process exits unexpectedly."
  (let ((proc (calligrus-tex--session-proc sess)))
    (unless (and proc (process-live-p proc))
      (clrhash (calligrus-tex--session-pending sess))
      (setf (calligrus-tex--session-preamble-hash sess) nil))))

(defun calligrus-tex--process-filter (sess chunk)
  "Accumulate CHUNK from SESS's process and dispatch complete JSON reply lines."
  (let ((data (concat (calligrus-tex--session-partial sess) chunk))
        (start 0))
    (while (string-match "\n" data start)
      (let ((line (string-trim (substring data start (match-beginning 0)))))
        (setq start (match-end 0))
        (unless (string-empty-p line)
          (calligrus-tex--handle-reply sess line))))
    (setf (calligrus-tex--session-partial sess) (substring data start))))

(defun calligrus-tex--handle-reply (sess line)
  "Parse one JSON reply LINE for SESS and apply it to the matching job."
  (condition-case nil
      (let* ((msg (json-parse-string line :object-type 'alist))
             (id (alist-get 'id msg))
             (type (alist-get 'type msg))
             (payload (alist-get 'payload msg))
             (job (and id (gethash id (calligrus-tex--session-pending sess)))))
        (when job
          (remhash id (calligrus-tex--session-pending sess))
          (let ((cb (plist-get job :callback)))
            (when cb
              (funcall cb type payload)))))
    (error nil)))

(defun calligrus-tex--send-request (sess payload inline &optional reset-numbering callback count-as-render is-preamble req-scale)
  "Send one protocol-v5 JSON request on SESS.
CALLBACK is called with (TYPE REPLY-PAYLOAD) when the reply arrives."
  (let* ((proc (calligrus-tex--ensure-process sess))
         (id (calligrus-tex--session-next-id sess))
         (sc (if (and (numberp req-scale) (> req-scale 0.0)) req-scale 1))
         (obj `((version . 5)
                (id . ,id)
                (em . 16)
                (ex . 8)
                (scale . ,sc)
                (inline . ,(if inline t :false))
                (containerWidth . 1000)
                (lineWidth . 1000)
                (payload . ,payload)
                (from . "tex")
                (to . "svg"))))
    (when is-preamble
      (push '(preamble . t) obj))
    (when reset-numbering
      (push '(reset_numbering . t) obj))
    (when (and calligrus-tex-text-width (stringp calligrus-tex-text-width)
               (not (string-empty-p calligrus-tex-text-width)))
      (push (cons 'textWidth calligrus-tex-text-width) obj))
    (setf (calligrus-tex--session-next-id sess) (1+ id))
    (when count-as-render
      (cl-incf (calligrus-tex--session-request-count sess)))
    (puthash id (list :callback callback) (calligrus-tex--session-pending sess))
    (process-send-string proc (concat (json-serialize obj) "\n"))
    id))

(defun calligrus-tex--sync-preamble (sess &optional buffer)
  "Ensure SESS has the current preamble and .aux labels for BUFFER."
  (let* ((buf (or buffer (current-buffer)))
         (pre (or (calligrus-tex--read-preamble buf) ""))
         (master (calligrus-tex--master-file buf))
         (aux-path (calligrus-tex--find-aux-file master))
         (aux-mtime (and aux-path (file-attribute-modification-time (file-attributes aux-path)))))
    ;; Re-read .aux only when its path or modification time changed.
    (when (or (not (equal aux-path (calligrus-tex--session-aux-path sess)))
              (not (equal aux-mtime (calligrus-tex--session-aux-mtime sess))))
      (setf (calligrus-tex--session-aux-path sess) aux-path
            (calligrus-tex--session-aux-mtime sess) aux-mtime
            (calligrus-tex--session-aux-newlabels sess)
            (if aux-path (calligrus-tex--read-aux-newlabels aux-path) "")))
    (let* ((aux-str (or (calligrus-tex--session-aux-newlabels sess) ""))
           (combined (if (string-empty-p aux-str) pre (concat pre "\n" aux-str)))
           (hash (secure-hash 'sha1 combined)))
      (calligrus-tex--ensure-process sess)
      (unless (equal hash (calligrus-tex--session-preamble-hash sess))
        (setf (calligrus-tex--session-preamble-hash sess) hash)
        (unless (string-empty-p (string-trim combined))
          (let* ((done nil)
                 (proc (calligrus-tex--session-proc sess))
                 (deadline (+ (float-time) 0.5)))
            (calligrus-tex--send-request
             sess combined nil nil
             (lambda (type reply)
               (when (and (string= type "svg") (stringp reply)
                          (string-match "data-calligrus-textwidth-ex=\"\\([0-9.+eE-]+\\)\"" reply))
                 (setf (calligrus-tex--session-textwidth-ex sess)
                       (string-to-number (match-string 1 reply))))
               (setq done t))
             nil t)
            (while (and (not done) (process-live-p proc) (< (float-time) deadline))
              (accept-process-output proc 0.02)))))
      hash)))

;;; Display: SVG colouring, sizing, baseline placement, overlays

(defun calligrus-tex--svg-available-p ()
  "Return non-nil if previews can be created (GUI SVG support or batch mode)."
  (cond
   (calligrus-tex--force-no-svg
    (unless calligrus-tex--svg-warned
      (setq calligrus-tex--svg-warned t)
      (message "calligrus-tex: this Emacs build has no SVG image support"))
    nil)
   ((or noninteractive (image-type-available-p 'svg)) t)
   (t
    (unless calligrus-tex--svg-warned
      (setq calligrus-tex--svg-warned t)
      (message "calligrus-tex: this Emacs build has no SVG image support"))
    nil)))

(defun calligrus-tex--font-scale ()
  "Compute SVG scale factor from buffer default face height and `text-scale-mode'."
  (let* ((base-h (face-attribute 'default :height nil 'default))
         (pt-factor (if (and (not noninteractive) (numberp base-h) (>= base-h 40))
                        (/ (float base-h) 110.0)
                      1.0))
         (ts-amount (if (and (boundp 'text-scale-mode-amount)
                             (numberp text-scale-mode-amount))
                        text-scale-mode-amount
                      0))
         (ts-step (if (and (boundp 'text-scale-mode-step)
                           (numberp text-scale-mode-step))
                      text-scale-mode-step
                    1.2))
         (ts-factor (expt (float ts-step) ts-amount)))
    (* pt-factor ts-factor)))

(defun calligrus-tex--buffer-scale ()
  "Compute SVG scale factor including `calligrus-tex-scale'."
  (* (float calligrus-tex-scale) (calligrus-tex--font-scale)))

(defun calligrus-tex--window-body-width-px (&optional buffer window)
  "Return the raw body width in pixels of WINDOW or the window showing BUFFER."
  (let* ((buf (or buffer (current-buffer)))
         (win (or window (get-buffer-window buf t) (selected-window))))
    (if (and (not noninteractive) win (fboundp 'window-body-width))
        (max 1 (window-body-width win t))
      (* (max 1 (if win (window-body-width win) 80)) 8))))

(defun calligrus-tex--line-number-width-px (win buf)
  "Return pixel width consumed by `display-line-numbers' in WIN showing BUF."
  (with-current-buffer buf
    (if (not (bound-and-true-p display-line-numbers))
        0
      (let ((px (if (and win (fboundp 'line-number-display-width))
                    (with-selected-window win
                      (if (eq (window-buffer win) buf)
                          (line-number-display-width t)
                        0))
                  0)))
        (if (> px 0)
            px
          ;; Fallback before initial redisplay or in batch mode.
          (let* ((min-w (if (and (boundp 'display-line-numbers-width)
                                 (integerp display-line-numbers-width))
                            display-line-numbers-width
                          0))
                 (digits (max 2 min-w
                              (length (number-to-string
                                       (max 1 (line-number-at-pos (point-max)))))))
                 (cols (+ digits 2))
                 (char-w (if (and (not noninteractive) win (fboundp 'frame-char-width))
                             (max 1 (frame-char-width (window-frame win)))
                           8)))
            (* cols char-w)))))))

(defun calligrus-tex--window-available-width-in-win (buf win)
  "Return usable text-area width in pixels for BUF inside WIN.
Subtracts `display-line-numbers' width and `calligrus-tex--fit-margin-px'.
Window margins (including `olivetti-mode', `writeroom-mode' and
`visual-fill-column-mode') are already excluded by `window-body-width'; when
such a mode is active before its margins are applied, cap to its body width."
  (let* ((body-w (calligrus-tex--window-body-width-px buf win))
         (margins (and win (fboundp 'window-margins) (window-margins win)))
         (no-margins (and (null (car margins)) (null (cdr margins))))
         (char-w (if (and (not noninteractive) win (fboundp 'frame-char-width))
                     (max 1 (frame-char-width (window-frame win)))
                   8)))
    (when no-margins
      (with-current-buffer buf
        (when (bound-and-true-p visual-fill-column-mode)
          (let* ((vfc (and (boundp 'visual-fill-column-width)
                           (symbol-value 'visual-fill-column-width)))
                 (col (if (numberp vfc) vfc fill-column)))
            (when (and (numberp col) (> col 0))
              (setq body-w (min body-w (round (* col char-w)))))))
        (when (bound-and-true-p olivetti-mode)
          (let ((ow (and (boundp 'olivetti-body-width)
                         (symbol-value 'olivetti-body-width))))
            (when (and (numberp ow) (> ow 0))
              (setq body-w (min body-w
                                (if (integerp ow)
                                    (* ow char-w)
                                  (round (* ow body-w))))))))
        (when (bound-and-true-p writeroom-mode)
          (let ((ww (and (boundp 'writeroom-width)
                         (symbol-value 'writeroom-width))))
            (when (and (numberp ww) (> ww 0))
              (setq body-w (min body-w
                                (if (integerp ww)
                                    (* ww char-w)
                                  (round (* ww body-w))))))))))
    (let ((ln-w (calligrus-tex--line-number-width-px win buf)))
      (max 1 (- body-w ln-w calligrus-tex--fit-margin-px)))))

(defun calligrus-tex--window-available-width-px (&optional buffer window)
  "Return usable text-area width in pixels for previews in BUFFER.
When WINDOW is nil and BUFFER is shown in several windows, return the narrowest
available width across all windows displaying BUFFER."
  (let* ((buf (or buffer (current-buffer)))
         (wins (if window
                   (list window)
                 (or (get-buffer-window-list buf nil t)
                     (list (selected-window))))))
    (apply #'min
           (mapcar (lambda (w) (calligrus-tex--window-available-width-in-win buf w))
                   wins))))

(defun calligrus-tex--fit-factor (sess &optional buffer)
  "Return the shared fit-to-window zoom factor for tables/algorithms in BUFFER."
  (if (not calligrus-tex-preview-fit)
      1.0
    (let* ((buf (or buffer (current-buffer)))
           (tw-ex (or (and sess (calligrus-tex--session-textwidth-ex sess))
                      (/ 45.5244 0.431)))
           (avail-w (calligrus-tex--window-available-width-px buf))
           (font-sc (with-current-buffer buf (calligrus-tex--font-scale)))
           (tw-px (max 1.0 (* tw-ex 8.0 font-sc)))
           (max-sc (if (and (numberp calligrus-tex-preview-fit-max-scale)
                            (> calligrus-tex-preview-fit-max-scale 0.0))
                       (float calligrus-tex-preview-fit-max-scale)
                     3.0))
           (raw (/ (float avail-w) tw-px))
           (clamped (max calligrus-tex--fit-min-scale (min max-sc raw))))
      (/ (floor (* clamped 1000.0)) 1000.0))))

(defun calligrus-tex--text-env-item-p (item)
  "Return non-nil if ITEM is a table or algorithm environment."
  (and item (member (calligrus-tex--item-env item) calligrus-tex--text-envs)))

(defun calligrus-tex--preview-foreground ()
  "Return the foreground colour string from `calligrus-tex-preview-face'."
  (let* ((face (or calligrus-tex-preview-face 'default))
         (fg (or (and (facep face) (face-foreground face nil 'default))
                 (face-foreground 'default nil 'default))))
    (if (and (stringp fg) (not (string= fg "unspecified")))
        fg
      "#000000")))

(defun calligrus-tex--colorize-svg (svg fg)
  "Replace `currentColor' in SVG with FG."
  (replace-regexp-in-string "currentColor" fg svg t t))

(defun calligrus-tex--svg-ascent (svg inline)
  "Compute Emacs image `:ascent' (0..100) from SVG's height and vertical-align."
  (if (not inline)
      'center
    (let ((h nil) (va 0.0))
      (when (string-match "height=\"\\([0-9.+eE-]+\\)ex\"" svg)
        (setq h (string-to-number (match-string 1 svg))))
      (when (string-match "vertical-align:[ \t]*\\([0-9.+eE-]+\\)ex" svg)
        (setq va (string-to-number (match-string 1 svg))))
      (if (and h (> h 0.0))
          (max 0 (min 100 (round (* 100.0 (/ (+ h va) h)))))
        'center))))

(defun calligrus-tex--make-image (svg _pos inline &optional scale-override)
  "Build an Emacs SVG image spec for SVG."
  (let* ((fg (calligrus-tex--preview-foreground))
         (colored (calligrus-tex--colorize-svg svg fg))
         (scale (or scale-override (calligrus-tex--buffer-scale)))
         (ascent (calligrus-tex--svg-ascent svg inline)))
    (create-image colored 'svg t
                  :scale scale
                  :ascent ascent
                  :pointer 'hand)))

(defun calligrus-tex--overlays-in (beg end)
  "Return all `calligrus-tex' overlays (previews and error markers) in BEG..END."
  (cl-remove-if-not (lambda (ov)
                      (or (overlay-get ov 'calligrus-tex-preview)
                          (overlay-get ov 'calligrus-tex-error)))
                    (overlays-in beg end)))

(defun calligrus-tex--overlay-at (&optional pos)
  "Return the `calligrus-tex' overlay at POS (default point), or nil."
  (let ((pt (or pos (point))))
    (or (car (calligrus-tex--overlays-in pt (min (point-max) (1+ pt))))
        (car (calligrus-tex--overlays-in (max (point-min) (1- pt)) pt)))))

(defconst calligrus-tex--preview-help-echo
  "calligrus-tex preview: mouse-1 or RET shows the source"
  "Fixed help-echo string for preview overlays (never contains raw LaTeX).")

(defun calligrus-tex--escape-help-echo (str)
  "Escape \\{, \\[, \\<, \\= in STR so `substitute-command-keys' leaves them literal."
  (replace-regexp-in-string "\\(\\\\[{<[=]\\)" "\\\\=\\1" (or str "") t))

(defun calligrus-tex--svg-width-ex (svg)
  "Extract the numeric width in ex from SVG, or nil."
  (when (string-match "width=\"\\([0-9.+eE-]+\\)ex\"" svg)
    (string-to-number (match-string 1 svg))))

(defun calligrus-tex--svg-height-ex (svg)
  "Extract the numeric height in ex from SVG, or nil."
  (when (string-match "height=\"\\([0-9.+eE-]+\\)ex\"" svg)
    (string-to-number (match-string 1 svg))))

(defun calligrus-tex--svg-safe-cuts-ex (svg)
  "Return the list of safe horizontal cut y positions in ex from SVG, or nil."
  (when (string-match "data-calligrus-cuts=\"\\([0-9.,+eE-]+\\)\"" svg)
    (mapcar #'string-to-number (split-string (match-string 1 svg) "," t))))

(defun calligrus-tex--image-size-px (svg img scale)
  "Return (WIDTH . HEIGHT) of IMG in whole device pixels."
  (if (and (not noninteractive) (fboundp 'image-size))
      (let ((sz (image-size img t)))
        (cons (max 1 (round (car sz))) (max 1 (round (cdr sz)))))
    (let ((w-ex (or (calligrus-tex--svg-width-ex svg) 4.0))
          (h-ex (or (calligrus-tex--svg-height-ex svg) 2.0)))
      (cons (max 1 (round (* w-ex 8.0 scale)))
            (max 1 (round (* h-ex 8.0 scale)))))))

(defun calligrus-tex--default-line-height-px ()
  "Return the buffer default line height in pixels."
  (if (and (not noninteractive) (fboundp 'default-font-height))
      (max 1 (default-font-height))
    16))

(defun calligrus-tex--window-body-height-px (&optional buffer)
  "Return the body height in pixels of the window showing BUFFER (or selected)."
  (let* ((buf (or buffer (current-buffer)))
         (win (or (get-buffer-window buf t) (selected-window))))
    (if (and (not noninteractive) win (fboundp 'window-body-height))
        (max 1 (window-body-height win t))
      (* (max 1 (if win (window-body-height win) 24))
         (calligrus-tex--default-line-height-px)))))

(defun calligrus-tex--compute-strip-slices (svg img scale n-lines &optional buffer)
  "Compute whole-pixel strip slices for a tall block preview, or nil for one image.
Returns (IMG-W IMG-H SLICES) where SLICES is a list of (Y-PX . H-PX) cons cells
cutting only at SVG-reported safe-cut positions, each strip at least
`calligrus-tex-preview-slice-min-lines' default text lines tall."
  (let ((thresh calligrus-tex-preview-slice-threshold))
    (when (and (numberp thresh) (> thresh 0.0) (> n-lines 1))
      (let* ((sz (calligrus-tex--image-size-px svg img scale))
             (img-w (car sz))
             (img-h (cdr sz))
             (win-h (calligrus-tex--window-body-height-px buffer)))
        (when (> img-h (* thresh (float win-h)))
          (let ((h-ex (calligrus-tex--svg-height-ex svg))
                (cuts-ex (calligrus-tex--svg-safe-cuts-ex svg)))
            (when (and h-ex (> h-ex 0.0) cuts-ex)
              (let* ((line-h (calligrus-tex--default-line-height-px))
                     (min-lines (max 1 (if (integerp calligrus-tex-preview-slice-min-lines)
                                           calligrus-tex-preview-slice-min-lines
                                         2)))
                     (min-px (* min-lines line-h))
                     (cuts-px nil)
                     (last-c 0))
                (dolist (cy cuts-ex)
                  (let ((yp (round (* (/ cy h-ex) (float img-h)))))
                    (when (and (> yp last-c) (< yp img-h))
                      (push yp cuts-px)
                      (setq last-c yp))))
                (setq cuts-px (nreverse cuts-px))
                (let ((prev 0)
                      (chosen nil))
                  (dolist (cp cuts-px)
                    (when (and (>= (- cp prev) min-px)
                               (>= (- img-h cp) min-px)
                               (< (1+ (length chosen)) n-lines))
                      (push cp chosen)
                      (setq prev cp)))
                  (setq chosen (nreverse chosen))
                  (when chosen
                    (let ((pts (append (list 0) chosen (list img-h)))
                          (slices nil))
                      (while (cdr pts)
                        (push (cons (car pts) (- (cadr pts) (car pts))) slices)
                        (setq pts (cdr pts)))
                      (list img-w img-h (nreverse slices)))))))))))))

(defun calligrus-tex--delete-group (ov)
  "Delete OV and all sibling strip and newline overlays in its preview group."
  (let ((grp (and ov (overlay-get ov 'calligrus-tex-group))))
    (if grp
        (progn
          (dolist (o (plist-get grp :overlays))
            (when (overlay-buffer o) (delete-overlay o)))
          (dolist (o (plist-get grp :nl-overlays))
            (when (overlay-buffer o) (delete-overlay o))))
      (when (and ov (overlay-buffer ov)) (delete-overlay ov)))))

(defun calligrus-tex--remove-overlays (beg end)
  "Delete all `calligrus-tex' overlays (and their full groups) in BEG..END."
  (dolist (ov (calligrus-tex--overlays-in beg end))
    (calligrus-tex--delete-group ov)))

(defun calligrus-tex--on-overlay-modified (ov after _beg _end &optional _len)
  "Remove preview overlay OV (and its whole strip group) when edited."
  (when (and after (overlay-buffer ov))
    (let* ((buf (overlay-buffer ov))
           (grp (overlay-get ov 'calligrus-tex-group))
           (beg (if grp (plist-get grp :beg) (overlay-start ov)))
           (end (if grp (plist-get grp :end) (overlay-end ov))))
      (calligrus-tex--delete-group ov)
      (when (and calligrus-tex-preview-auto (buffer-live-p buf) beg end)
        (with-current-buffer buf
          (let ((mb (copy-marker (min beg (point-max))))
                (me (copy-marker (min end (point-max)) t)))
            (push (cons mb me) calligrus-tex--auto-pending)
            (calligrus-tex--schedule-auto)))))))

(defun calligrus-tex--schedule-auto ()
  "Schedule idle re-rendering of edited previews."
  (when calligrus-tex--auto-timer
    (cancel-timer calligrus-tex--auto-timer))
  (let ((buf (current-buffer)))
    (setq calligrus-tex--auto-timer
          (run-with-idle-timer
           calligrus-tex-preview-auto-delay nil
           (lambda ()
             (when (buffer-live-p buf)
               (with-current-buffer buf
                 (setq calligrus-tex--auto-timer nil)
                 (calligrus-tex--flush-auto))))))))

(defun calligrus-tex--flush-auto ()
  "Re-render any edited regions that point has left."
  (let ((still nil))
    (dolist (pair calligrus-tex--auto-pending)
      (let ((b (marker-position (car pair)))
            (e (marker-position (cdr pair))))
        (cond
         ((or (null b) (null e))
          (set-marker (car pair) nil)
          (set-marker (cdr pair) nil))
         ((and (<= b (point)) (<= (point) e))
          (push pair still))
         (t
          (set-marker (car pair) nil)
          (set-marker (cdr pair) nil)
          (let ((it (calligrus-tex--item-at-point b)))
            (when it
              (calligrus-tex--render-items (list it) nil)))))))
    (setq calligrus-tex--auto-pending still)
    (when still (calligrus-tex--schedule-auto))))

(defun calligrus-tex--line-starts-in (beg end)
  "Return a list of non-empty (LINE-BEG . LINE-END) spans in BEG..END."
  (save-excursion
    (let ((spans nil)
          (p beg))
      (while (<= p end)
        (goto-char p)
        (let ((le (min end (line-end-position))))
          (when (< p le)
            (push (cons p le) spans))
          (if (< le end)
              (setq p (1+ le))
            (setq p (1+ end)))))
      (nreverse spans))))

(defun calligrus-tex--apply-group-display (grp)
  "Set the `display' property on every overlay in GRP (single or sliced strips).
On multi-strip groups, interior newline overlays receive `line-height' t and
`line-spacing' 0 so strips tile seamlessly even when `line-spacing' is set."
  (let* ((ovs (plist-get grp :overlays))
         (nl-ovs (plist-get grp :nl-overlays))
         (buf (and (car ovs) (overlay-buffer (car ovs)))))
    (when (buffer-live-p buf)
      (with-current-buffer buf
        (if (plist-get grp :hidden)
            (progn
              (dolist (o ovs)
                (when (overlay-buffer o) (overlay-put o 'display nil)))
              (dolist (o nl-ovs)
                (when (overlay-buffer o)
                  (overlay-put o 'line-height nil)
                  (overlay-put o 'line-spacing nil))))
          (let* ((svg (plist-get grp :svg))
                 (inline (plist-get grp :inline))
                 (pos (overlay-start (car ovs)))
                 (img-scale (or (plist-get grp :img-scale) (calligrus-tex--buffer-scale)))
                 (img (calligrus-tex--make-image svg pos inline img-scale))
                 (img-w (plist-get grp :img-w))
                 (slices (plist-get grp :slices))
                 (n (length ovs)))
            (if (or (= n 1) (null slices) (null img-w))
                (overlay-put (car ovs) 'display img)
              (let ((i 0))
                (dolist (o ovs)
                  (let ((sl (nth i slices)))
                    (when (and (overlay-buffer o) sl)
                      (overlay-put o 'display
                                   (list (list 'slice 0 (car sl) img-w (cdr sl)) img))))
                  (setq i (1+ i)))
                (dolist (o nl-ovs)
                  (when (overlay-buffer o)
                    (overlay-put o 'line-height t)
                    (overlay-put o 'line-spacing 0)))))))))))

(defun calligrus-tex--place-preview (buf beg end svg inline &optional hidden text-env req-sc base-req-sc)
  "Place a preview overlay (or safe-cut strips for tall blocks) over BEG..END."
  (when (and (buffer-live-p buf) (<= beg end) (<= end (with-current-buffer buf (point-max))))
    (with-current-buffer buf
      (calligrus-tex--remove-overlays beg end)
      (let* ((cur-req (max 0.001 (float (or req-sc 1.0))))
             (orig-req (max 0.001 (float (or base-req-sc req-sc 1.0))))
             (base-scale (* (calligrus-tex--buffer-scale) (/ cur-req orig-req)))
             (eff-scale base-scale)
             (img (calligrus-tex--make-image svg beg inline eff-scale))
             (sz (calligrus-tex--image-size-px svg img eff-scale))
             (img-w (car sz))
             (img-h (cdr sz)))
        ;; Per-preview overflow clamp: if a single table/algorithm still exceeds
        ;; the available window width (e.g. overfull table or text-scale-adjust),
        ;; shrink only this preview down to `calligrus-tex--fit-min-scale'.
        (when (and calligrus-tex-preview-fit text-env (not inline))
          (let ((avail-w (calligrus-tex--window-available-width-px buf)))
            (when (> img-w avail-w)
              (let* ((min-extra (min 1.0 (/ calligrus-tex--fit-min-scale cur-req)))
                     (needed-extra (/ (float (max 1 (- avail-w 0.5))) (float img-w)))
                     (extra (max min-extra (min 1.0 needed-extra))))
                (when (< extra 0.999)
                  (setq eff-scale (* base-scale extra)
                        img (calligrus-tex--make-image svg beg inline eff-scale)
                        sz (calligrus-tex--image-size-px svg img eff-scale)
                        img-w (car sz)
                        img-h (cdr sz)))))))
        (let* ((lines (unless inline (calligrus-tex--line-starts-in beg end)))
               (n-lines (length lines))
               (slice-info (unless inline
                             (calligrus-tex--compute-strip-slices svg img eff-scale n-lines buf)))
               (slices (caddr slice-info))
               (n-strips (if slices (length slices) 1))
               (ovs nil)
               (nl-ovs nil)
               (grp (list :overlays nil :nl-overlays nil
                          :beg beg :end end :svg svg :inline inline :text-env text-env
                          :req-sc cur-req
                          :base-req-sc orig-req
                          :img-scale eff-scale
                          :img-w img-w :img-h img-h :slices slices
                          :hidden hidden)))
          (if (= n-strips 1)
              (let ((ov (make-overlay beg end buf t nil)))
                (push ov ovs))
            (dotimes (i n-strips)
              (let* ((s-beg (car (nth i lines)))
                     (s-end (if (= i (1- n-strips))
                                end
                              (1- (car (nth (1+ i) lines)))))
                     (ov (make-overlay s-beg s-end buf t nil)))
                (push ov ovs)
                (when (and (< i (1- n-strips))
                           (< s-end end)
                           (eq (char-after s-end) ?\n))
                  (let ((nl-ov (make-overlay s-end (1+ s-end) buf t nil)))
                    (overlay-put nl-ov 'calligrus-tex-strip-nl t)
                    (overlay-put nl-ov 'calligrus-tex-group grp)
                    (overlay-put nl-ov 'modification-hooks (list #'calligrus-tex--on-overlay-modified))
                    (overlay-put nl-ov 'evaporate t)
                    (push nl-ov nl-ovs))))))
          (setq ovs (nreverse ovs))
          (setq nl-ovs (nreverse nl-ovs))
          (plist-put grp :overlays ovs)
          (plist-put grp :nl-overlays nl-ovs)
          (let ((idx 0)
                (total (length ovs)))
            (dolist (ov ovs)
              (overlay-put ov 'calligrus-tex-preview t)
              (overlay-put ov 'calligrus-tex-group grp)
              (overlay-put ov 'calligrus-tex-svg svg)
              (overlay-put ov 'calligrus-tex-inline inline)
              (overlay-put ov 'help-echo calligrus-tex--preview-help-echo)
              (overlay-put ov 'keymap calligrus-tex--overlay-map)
              (overlay-put ov 'modification-hooks (list #'calligrus-tex--on-overlay-modified))
              (when (> idx 0)
                (overlay-put ov 'insert-in-front-hooks (list #'calligrus-tex--on-overlay-modified)))
              (when (< idx (1- total))
                (overlay-put ov 'insert-behind-hooks (list #'calligrus-tex--on-overlay-modified)))
              (overlay-put ov 'evaporate t)
              (setq idx (1+ idx))))
          (calligrus-tex--apply-group-display grp)
          (car ovs))))))

(defun calligrus-tex--place-error (buf beg end message-text)
  "Place an error marker overlay over BEG..END in BUF without touching buffer text."
  (when (and (buffer-live-p buf) (<= beg end) (<= end (with-current-buffer buf (point-max))))
    (with-current-buffer buf
      (calligrus-tex--remove-overlays beg end)
      (let ((ov (make-overlay beg end buf t nil))
            (safe-msg (calligrus-tex--escape-help-echo message-text)))
        (overlay-put ov 'calligrus-tex-error t)
        (overlay-put ov 'calligrus-tex-error-message message-text)
        (overlay-put ov 'face 'calligrus-tex-preview-error-face)
        (overlay-put ov 'after-string
                     (propertize " [TeX error]"
                                 'face 'calligrus-tex-preview-error-badge-face
                                 'help-echo safe-msg))
        (overlay-put ov 'help-echo safe-msg)
        (overlay-put ov 'modification-hooks (list #'calligrus-tex--on-overlay-modified))
        (overlay-put ov 'evaporate t)
        ov))))

(defun calligrus-tex--toggle-overlay (ov)
  "Toggle OV (and its whole strip group) between SVG image and raw LaTeX source."
  (when (and ov (overlay-buffer ov) (overlay-get ov 'calligrus-tex-preview))
    (let ((grp (overlay-get ov 'calligrus-tex-group)))
      (when grp
        (plist-put grp :hidden (not (plist-get grp :hidden)))
        (calligrus-tex--apply-group-display grp)))))

(defun calligrus-tex--toggle-overlay-at-point ()
  "Toggle the preview overlay at point between image and source."
  (interactive)
  (calligrus-tex--toggle-overlay (calligrus-tex--overlay-at)))

(defun calligrus-tex--toggle-overlay-click (event)
  "Toggle the clicked preview overlay between image and source."
  (interactive "e")
  (let* ((posn (event-start event))
         (win (posn-window posn))
         (pt (posn-point posn)))
    (when (and win pt)
      (with-current-buffer (window-buffer win)
        (calligrus-tex--toggle-overlay (calligrus-tex--overlay-at pt))))))

(defun calligrus-tex--refresh-overlays-in-buffer (&optional buffer)
  "Re-colour and re-scale all live preview overlays in BUFFER."
  (let ((buf (or buffer (current-buffer))))
    (with-current-buffer buf
      (let ((seen (make-hash-table :test 'eq))
            (groups nil))
        (dolist (ov (calligrus-tex--overlays-in (point-min) (point-max)))
          (let ((grp (overlay-get ov 'calligrus-tex-group)))
            (when (and grp (not (gethash grp seen)))
              (puthash grp t seen)
              (push grp groups))))
        (dolist (grp groups)
          (let ((beg (plist-get grp :beg))
                (end (plist-get grp :end))
                (svg (plist-get grp :svg))
                (inline (plist-get grp :inline))
                (hidden (plist-get grp :hidden))
                (text-env (plist-get grp :text-env))
                (req-sc (plist-get grp :req-sc))
                (base-req-sc (plist-get grp :base-req-sc)))
            (when (and beg end svg (<= beg end) (<= end (point-max)))
              (calligrus-tex--place-preview
               buf beg end svg inline hidden text-env req-sc base-req-sc))))))))

(defun calligrus-tex--cancel-refit-pass (buf)
  "Cancel any pending or in-progress refit pass in BUF."
  (when (buffer-live-p buf)
    (with-current-buffer buf
      (setq calligrus-tex--refit-gen (1+ calligrus-tex--refit-gen))
      (when calligrus-tex--resize-timer
        (cancel-timer calligrus-tex--resize-timer)
        (setq calligrus-tex--resize-timer nil))
      (when calligrus-tex--refit-step-timer
        (cancel-timer calligrus-tex--refit-step-timer)
        (setq calligrus-tex--refit-step-timer nil)))))

(defun calligrus-tex--schedule-refit (buf)
  "Schedule an idle refit of all table/algorithm previews in BUF."
  (when (buffer-live-p buf)
    (calligrus-tex--cancel-refit-pass buf)
    (with-current-buffer buf
      (let ((target buf)
            (gen calligrus-tex--refit-gen))
        (setq calligrus-tex--resize-timer
              (run-with-idle-timer
               calligrus-tex-preview-auto-delay nil
               (lambda ()
                 (calligrus-tex--refit-all-previews target gen))))))))

(defun calligrus-tex--maybe-schedule-refit (buf)
  "Schedule a refit pass in BUF if available width changed by >= threshold."
  (when (and calligrus-tex-preview-fit (buffer-live-p buf))
    (with-current-buffer buf
      (when (and (bound-and-true-p calligrus-tex-preview-mode)
                 calligrus-tex--last-fit-width)
        (let ((w (calligrus-tex--window-available-width-px buf)))
          (when (>= (abs (- w calligrus-tex--last-fit-width))
                    calligrus-tex--fit-resize-threshold-px)
            (setq calligrus-tex--last-fit-width w)
            (calligrus-tex--schedule-refit buf)))))))

(defun calligrus-tex--on-text-scale-change ()
  "Refresh previews after `text-scale-adjust' and refit tables/algorithms."
  (calligrus-tex--refresh-overlays-in-buffer)
  (when calligrus-tex-preview-fit
    (calligrus-tex--schedule-refit (current-buffer))))

(defun calligrus-tex--on-line-numbers-change ()
  "Refit previews when `display-line-numbers-mode' toggles."
  (calligrus-tex--maybe-schedule-refit (current-buffer)))

(defun calligrus-tex--on-window-config-change ()
  "Refit previews when window configuration or margins change."
  (calligrus-tex--maybe-schedule-refit (current-buffer)))

(defun calligrus-tex--refit-one-group (buf grp new-fit-sc)
  "Rescale and re-place a single fitted preview group GRP in BUF to NEW-FIT-SC.
Keeps the original SVG untouched and scales the display image `:scale', so
librsvg renders vector-sharp output and session counters never increment."
  (when (and (buffer-live-p buf) grp)
    (let* ((ovs (plist-get grp :overlays))
           (first-ov (car ovs)))
      (when (and first-ov (overlay-buffer first-ov))
        (let* ((beg (plist-get grp :beg))
               (end (plist-get grp :end))
               (inline (plist-get grp :inline))
               (hidden (plist-get grp :hidden))
               (svg (plist-get grp :svg))
               (base-req-sc (max 0.001 (float (or (plist-get grp :base-req-sc)
                                                  (plist-get grp :req-sc)
                                                  1.0)))))
          (when (and beg end svg (<= beg end)
                     (<= end (with-current-buffer buf (point-max))))
            (calligrus-tex--place-preview
             buf beg end svg inline hidden t new-fit-sc base-req-sc)))))))

(defun calligrus-tex--refit-step (buf gen remaining new-fit-sc)
  "Process one off-screen preview from REMAINING in BUF if GEN is still current."
  (when (and (buffer-live-p buf) calligrus-tex-preview-fit)
    (with-current-buffer buf
      (setq calligrus-tex--refit-step-timer nil)
      (when (and (= gen calligrus-tex--refit-gen) remaining)
        (calligrus-tex--refit-one-group buf (car remaining) new-fit-sc)
        (when (cdr remaining)
          (setq calligrus-tex--refit-step-timer
                (run-at-time 0 nil #'calligrus-tex--refit-step
                             buf gen (cdr remaining) new-fit-sc)))))))

(defun calligrus-tex--refit-all-previews (buf &optional expected-gen)
  "Refit every table/algorithm preview in BUF to the current available width.
Updates visible previews immediately and steps through off-screen previews in
the background without blocking typing or incrementing session counters."
  (when (and (buffer-live-p buf) calligrus-tex-preview-fit)
    (with-current-buffer buf
      (when (or (null expected-gen) (= expected-gen calligrus-tex--refit-gen))
        (unless expected-gen
          (calligrus-tex--cancel-refit-pass buf))
        (setq calligrus-tex--resize-timer nil)
        (let* ((gen calligrus-tex--refit-gen)
               (sess (calligrus-tex--get-session buf))
               (new-fit-sc (calligrus-tex--fit-factor sess buf))
               (wins (get-buffer-window-list buf nil t))
               (vis-ranges (mapcar (lambda (w) (cons (window-start w) (window-end w t))) wins))
               (seen (make-hash-table :test 'eq))
               (visible nil)
               (offscreen nil))
          (setq calligrus-tex--last-fit-width (calligrus-tex--window-available-width-px buf))
          (dolist (ov (sort (calligrus-tex--overlays-in (point-min) (point-max))
                            (lambda (a b) (< (overlay-start a) (overlay-start b)))))
            (let ((grp (overlay-get ov 'calligrus-tex-group)))
              (when (and grp (plist-get grp :text-env) (not (gethash grp seen)))
                (puthash grp t seen)
                (let* ((gbeg (plist-get grp :beg))
                       (gend (plist-get grp :end))
                       (is-vis (or (null vis-ranges)
                                   (cl-some (lambda (r)
                                              (and (<= gbeg (cdr r)) (>= gend (car r))))
                                            vis-ranges))))
                  (if is-vis
                      (push grp visible)
                    (push grp offscreen))))))
          (dolist (grp (nreverse visible))
            (calligrus-tex--refit-one-group buf grp new-fit-sc))
          (setq offscreen (nreverse offscreen))
          (when offscreen
            (setq calligrus-tex--refit-step-timer
                  (run-at-time 0 nil #'calligrus-tex--refit-step
                               buf gen offscreen new-fit-sc))))))))

(defun calligrus-tex--refit-visible-previews (buf)
  "Refit all live table/algorithm previews in BUF (visible first, then rest)."
  (calligrus-tex--refit-all-previews buf))

(defun calligrus-tex--on-window-size-change (frame)
  "Schedule refitting of table/algorithm previews when a window width changes."
  (when calligrus-tex-preview-fit
    (let ((seen nil))
      (dolist (win (window-list frame 'no-mini))
        (let ((buf (window-buffer win)))
          (when (and (buffer-live-p buf) (not (memq buf seen)))
            (push buf seen)
            (calligrus-tex--maybe-schedule-refit buf)))))))

(add-hook 'window-size-change-functions #'calligrus-tex--on-window-size-change)

(defun calligrus-tex--on-theme-change (&rest _args)
  "Re-colour all `calligrus-tex' overlays across open buffers after a theme change."
  (dolist (buf (buffer-list))
    (when (buffer-live-p buf)
      (with-current-buffer buf
        (when (bound-and-true-p calligrus-tex-preview-mode)
          (calligrus-tex--refresh-overlays-in-buffer buf))))))

(add-hook 'enable-theme-functions #'calligrus-tex--on-theme-change)
(add-hook 'disable-theme-functions #'calligrus-tex--on-theme-change)

;;; Rendering pipeline

(defun calligrus-tex--cache-key (item preamble-hash seq &optional req-scale)
  "Build the in-memory cache key for ITEM given PREAMBLE-HASH and optional SEQ."
  (list (calligrus-tex--item-payload item)
        (calligrus-tex--item-inline item)
        preamble-hash
        calligrus-tex-text-width
        seq
        (or req-scale 1.0)))

(defun calligrus-tex--numbered-item-p (item)
  "Return non-nil if ITEM's appearance depends on session counters."
  (let ((env (calligrus-tex--item-env item)))
    (or (member env '("table" "table*" "algorithm" "algorithm*" "algorithm2e"
                      "procedure" "function" "equation" "align" "gather"
                      "multline" "flalign" "alignat" "eqnarray"))
        (and (not (calligrus-tex--item-inline item))
             (string= calligrus-tex-numbering-mode "all")))))

(defun calligrus-tex--render-items (items reset-numbering &optional buffer)
  "Render ITEMS in BUFFER (default current buffer) asynchronously.
When RESET-NUMBERING is non-nil, the first request resets session counters."
  (when (and items (calligrus-tex--svg-available-p))
    (let* ((buf (or buffer (current-buffer)))
           (sess (calligrus-tex--get-session buf))
           (pre-hash (calligrus-tex--sync-preamble sess buf))
           (cache (calligrus-tex--session-cache sess))
           (fit-sc (calligrus-tex--fit-factor sess buf))
           (need-reset reset-numbering)
           (seq 0))
      (when (cl-some #'calligrus-tex--text-env-item-p items)
        (with-current-buffer buf
          (setq calligrus-tex--last-fit-width (calligrus-tex--window-available-width-px buf))))
      (dolist (it items)
        (let* ((numbered (calligrus-tex--numbered-item-p it))
               (text-env (calligrus-tex--text-env-item-p it))
               (req-sc (if text-env fit-sc 1.0))
               (item-seq (when (and reset-numbering numbered) (cl-incf seq)))
               (ckey (calligrus-tex--cache-key it pre-hash item-seq req-sc))
               (cached (and (or (not numbered) reset-numbering)
                            (gethash ckey cache)))
               (beg (calligrus-tex--item-beg it))
               (end (calligrus-tex--item-end it))
               (inline (calligrus-tex--item-inline it)))
          (if cached
              (calligrus-tex--place-preview buf beg end cached inline nil text-env req-sc)
            (let ((mb (with-current-buffer buf (copy-marker beg)))
                  (me (with-current-buffer buf (copy-marker end t)))
                  (send-reset need-reset))
              (setq need-reset nil)
              (calligrus-tex--send-request
               sess
               (calligrus-tex--item-payload it)
               inline
               send-reset
               (lambda (type reply)
                 (unwind-protect
                     (when (and (buffer-live-p buf)
                                (marker-position mb)
                                (marker-position me))
                       (if (string= type "svg")
                           (progn
                             (when (or (not numbered) reset-numbering)
                               (puthash ckey reply cache))
                             (calligrus-tex--place-preview
                              buf (marker-position mb) (marker-position me) reply inline nil text-env req-sc))
                         (calligrus-tex--place-error
                          buf (marker-position mb) (marker-position me)
                          (or reply "TeX render error"))))
                   (set-marker mb nil)
                   (set-marker me nil)))
               t nil req-sc))))))))

;;; Interactive commands

;;;###autoload
(defun calligrus-tex-preview-at-point ()
  "Toggle preview of the LaTeX maths or environment at point.
If point is on an existing preview, remove it.  If point is on an error
marker, retry rendering it."
  (interactive)
  (let ((ov (calligrus-tex--overlay-at)))
    (cond
     ((and ov (overlay-get ov 'calligrus-tex-preview))
      (calligrus-tex--delete-group ov))
     (t
      (when (and ov (overlay-get ov 'calligrus-tex-error))
        (delete-overlay ov))
      (let ((it (calligrus-tex--item-at-point)))
        (if it
            (calligrus-tex--render-items (list it) nil)
          (message "calligrus-tex: nothing previewable at point")))))))

;;;###autoload
(defun calligrus-tex-preview-region (beg end)
  "Preview all LaTeX maths, tables and algorithms in region BEG..END."
  (interactive "r")
  (let ((items (calligrus-tex--scan-region beg end)))
    (if items
        (calligrus-tex--render-items items nil)
      (message "calligrus-tex: nothing previewable in region"))))

;;;###autoload
(defun calligrus-tex-preview-environment ()
  "Preview the innermost previewable LaTeX environment around point."
  (interactive)
  (let ((it (calligrus-tex--environment-at-point)))
    (if it
        (calligrus-tex--render-items (list it) nil)
      (message "calligrus-tex: no previewable environment at point"))))

;;;###autoload
(defun calligrus-tex-preview-section ()
  "Preview all LaTeX items in the current section and its subsections."
  (interactive)
  (let* ((bounds (calligrus-tex--section-bounds))
         (items (calligrus-tex--scan-region (car bounds) (cdr bounds))))
    (if items
        (calligrus-tex--render-items items nil)
      (message "calligrus-tex: nothing previewable in section"))))

;;;###autoload
(defun calligrus-tex-preview-buffer ()
  "Preview all LaTeX items in the current buffer in document order.
Resets session numbering before rendering."
  (interactive)
  (let ((items (calligrus-tex--scan-region (point-min) (point-max))))
    (if items
        (calligrus-tex--render-items items t)
      (message "calligrus-tex: nothing previewable in buffer"))))

;;;###autoload
(defun calligrus-tex-preview-document ()
  "Preview the whole document, including open \\input/\\include buffers.
Resets session numbering and renders every item in document order."
  (interactive)
  (when (calligrus-tex--svg-available-p)
    (let* ((bufs (calligrus-tex--document-buffers))
           (sess (calligrus-tex--get-session (car bufs)))
           (pre-hash (calligrus-tex--sync-preamble sess (car bufs)))
           (cache (calligrus-tex--session-cache sess))
           (need-reset t)
           (seq 0)
           (total 0))
      (dolist (b bufs)
        (when (buffer-live-p b)
          (let ((items (with-current-buffer b
                         (calligrus-tex--scan-region (point-min) (point-max))))
                (fit-sc (calligrus-tex--fit-factor sess b)))
            (when (cl-some #'calligrus-tex--text-env-item-p items)
              (with-current-buffer b
                (setq calligrus-tex--last-fit-width (calligrus-tex--window-available-width-px b))))
            (setq total (+ total (length items)))
            (dolist (it items)
              (let* ((numbered (calligrus-tex--numbered-item-p it))
                     (text-env (calligrus-tex--text-env-item-p it))
                     (req-sc (if text-env fit-sc 1.0))
                     (item-seq (when numbered (cl-incf seq)))
                     (ckey (calligrus-tex--cache-key it pre-hash item-seq req-sc))
                     (cached (gethash ckey cache))
                     (beg (calligrus-tex--item-beg it))
                     (end (calligrus-tex--item-end it))
                     (inline (calligrus-tex--item-inline it)))
                (if cached
                    (calligrus-tex--place-preview b beg end cached inline nil text-env req-sc)
                  (let ((mb (with-current-buffer b (copy-marker beg)))
                        (me (with-current-buffer b (copy-marker end t)))
                        (send-reset need-reset)
                        (target-buf b))
                    (setq need-reset nil)
                    (calligrus-tex--send-request
                     sess
                     (calligrus-tex--item-payload it)
                     inline
                     send-reset
                     (lambda (type reply)
                       (unwind-protect
                           (when (and (buffer-live-p target-buf)
                                      (marker-position mb)
                                      (marker-position me))
                             (if (string= type "svg")
                                 (progn
                                   (puthash ckey reply cache)
                                   (calligrus-tex--place-preview
                                    target-buf (marker-position mb) (marker-position me) reply inline nil text-env req-sc))
                               (calligrus-tex--place-error
                                target-buf (marker-position mb) (marker-position me)
                                (or reply "TeX render error"))))
                         (set-marker mb nil)
                         (set-marker me nil)))
                     t nil req-sc))))))))
      (when (zerop total)
        (message "calligrus-tex: nothing previewable in document")))))

;;;###autoload
(defun calligrus-tex-preview-clear-at-point ()
  "Clear the preview or error marker at point."
  (interactive)
  (let ((ov (calligrus-tex--overlay-at)))
    (when ov (calligrus-tex--delete-group ov))))

;;;###autoload
(defun calligrus-tex-preview-clear-region (beg end)
  "Clear all previews and error markers in region BEG..END."
  (interactive "r")
  (calligrus-tex--remove-overlays beg end))

;;;###autoload
(defun calligrus-tex-preview-clear-section ()
  "Clear all previews and error markers in the current section."
  (interactive)
  (let ((bounds (calligrus-tex--section-bounds)))
    (calligrus-tex--remove-overlays (car bounds) (cdr bounds))))

;;;###autoload
(defun calligrus-tex-preview-clear-buffer ()
  "Clear all previews and error markers in the current buffer."
  (interactive)
  (calligrus-tex--remove-overlays (point-min) (point-max)))

;;;###autoload
(defun calligrus-tex-preview-clear-document ()
  "Clear all previews and error markers in all open buffers of this document."
  (interactive)
  (dolist (b (calligrus-tex--document-buffers))
    (when (buffer-live-p b)
      (with-current-buffer b
        (calligrus-tex--remove-overlays (point-min) (point-max))))))

;;;###autoload
(defun calligrus-tex-preview-reload-preamble ()
  "Re-read the document preamble, send it to `calligrus-tex' and drop the cache."
  (interactive)
  (let ((sess (calligrus-tex--get-session)))
    (clrhash (calligrus-tex--session-cache sess))
    (setf (calligrus-tex--session-preamble-hash sess) nil)
    (calligrus-tex--sync-preamble sess)
    (message "calligrus-tex: preamble reloaded and cache cleared")))

;;;###autoload
(defun calligrus-tex-preview-restart ()
  "Restart the `calligrus-tex' process for the current document."
  (interactive)
  (let* ((key (calligrus-tex--master-file))
         (sess (gethash key calligrus-tex--sessions)))
    (when sess (calligrus-tex--kill-session sess))
    (calligrus-tex--ensure-process (calligrus-tex--get-session))
    (message "calligrus-tex: process restarted")))

;;;###autoload
(defun calligrus-tex-preview-copy-svg ()
  "Copy the raw SVG of the preview at point to the kill ring."
  (interactive)
  (let* ((ov (calligrus-tex--overlay-at))
         (svg (and ov (overlay-get ov 'calligrus-tex-svg))))
    (if svg
        (progn
          (kill-new svg)
          (message "calligrus-tex: copied SVG (%d bytes)" (length svg)))
      (message "calligrus-tex: no preview at point"))))

;;;###autoload
(defun calligrus-tex-preview-help ()
  "Show keybindings and commands for `calligrus-tex-preview-mode'."
  (interactive)
  (with-help-window "*calligrus-tex-preview help*"
    (princ (format "calligrus-tex-preview (prefix: %s)\n\n" calligrus-tex-preview-prefix))
    (princ "Preview:\n")
    (princ "  C-p / p / C-l   Preview or toggle at point\n")
    (princ "  C-r / r         Preview region\n")
    (princ "  C-e / e         Preview innermost environment\n")
    (princ "  C-s / s         Preview current section\n")
    (princ "  C-b / b         Preview buffer (resets numbering)\n")
    (princ "  C-d / d         Preview document (resets numbering)\n\n")
    (princ "Clear:\n")
    (princ "  C-c C-p / c p   Clear at point\n")
    (princ "  C-c C-r / c r   Clear region\n")
    (princ "  C-c C-s / c s   Clear section\n")
    (princ "  C-c C-b / c b   Clear buffer\n")
    (princ "  C-c C-d / c d   Clear document\n\n")
    (princ "Maintenance:\n")
    (princ "  C-f / f         Reload preamble and drop cache\n")
    (princ "  C-c C-f / c f   Restart calligrus-tex process\n")
    (princ "  C-w / w         Copy preview SVG at point\n")
    (princ "  C-i / i         This help\n")))

;;; Minor mode and auto-enable

;;;###autoload
(define-minor-mode calligrus-tex-preview-mode
  "Minor mode for in-buffer LaTeX previews using `calligrus-tex'."
  :lighter " CgTeX"
  :keymap calligrus-tex-preview-mode-map
  (if calligrus-tex-preview-mode
      (progn
        (add-hook 'text-scale-mode-hook #'calligrus-tex--on-text-scale-change nil t)
        (add-hook 'display-line-numbers-mode-hook #'calligrus-tex--on-line-numbers-change nil t)
        (add-hook 'window-configuration-change-hook #'calligrus-tex--on-window-config-change nil t))
    (remove-hook 'text-scale-mode-hook #'calligrus-tex--on-text-scale-change t)
    (remove-hook 'display-line-numbers-mode-hook #'calligrus-tex--on-line-numbers-change t)
    (remove-hook 'window-configuration-change-hook #'calligrus-tex--on-window-config-change t)
    (when calligrus-tex--auto-timer
      (cancel-timer calligrus-tex--auto-timer)
      (setq calligrus-tex--auto-timer nil))
    (calligrus-tex--cancel-refit-pass (current-buffer))))

(defun calligrus-tex--enable-mode ()
  "Enable `calligrus-tex-preview-mode' in LaTeX/TeX buffers."
  (calligrus-tex-preview-mode 1))

(defun calligrus-tex--set-auto-enable (sym val)
  "Hook or unhook `calligrus-tex-preview-mode' on LaTeX/TeX mode hooks."
  (set-default sym val)
  (dolist (hook '(latex-mode-hook LaTeX-mode-hook tex-mode-hook))
    (if val
        (add-hook hook #'calligrus-tex--enable-mode)
      (remove-hook hook #'calligrus-tex--enable-mode))))

(defcustom calligrus-tex-preview-auto-enable t
  "When non-nil, auto-enable `calligrus-tex-preview-mode' in LaTeX buffers."
  :type 'boolean
  :set #'calligrus-tex--set-auto-enable)

(provide 'calligrus-tex)
;;; calligrus-tex.el ends here
