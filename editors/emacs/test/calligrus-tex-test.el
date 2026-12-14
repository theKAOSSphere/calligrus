;;; calligrus-tex-test.el --- ERT tests for calligrus-tex.el  -*- lexical-binding: t; -*-

;; Run:
;;   CALLIGRUS_TEX_EXE=/path/to/calligrus-tex \
;;     emacs --batch -Q -l editors/emacs/test/calligrus-tex-test.el -f ert-run-tests-batch-and-exit

(require 'ert)
(require 'cl-lib)

(defconst calligrus-tex-test--dir
  (file-name-directory (or load-file-name buffer-file-name)))

(load (expand-file-name "../calligrus-tex.el" calligrus-tex-test--dir) nil t)

(defconst calligrus-tex-test--repo
  (expand-file-name "../../.." calligrus-tex-test--dir))

(defconst calligrus-tex-test--exe
  (or (getenv "CALLIGRUS_TEX_EXE")
      (let ((win (expand-file-name "build/Release/calligrus-tex.exe" calligrus-tex-test--repo))
            (lin (expand-file-name "build-linux/calligrus-tex" calligrus-tex-test--repo)))
        (cond ((file-executable-p win) win)
              ((file-executable-p lin) lin)
              (t (executable-find "calligrus-tex"))))))

(defconst calligrus-tex-test--paper
  (expand-file-name "spec/tests/latex/paper.tex" calligrus-tex-test--repo))

(defun calligrus-tex-test--wait (pred &optional secs)
  "Wait up to SECS (default 5) for PRED to return non-nil."
  (let ((end (+ (float-time) (or secs 5.0))))
    (while (and (not (funcall pred)) (< (float-time) end))
      (accept-process-output nil 0.02))
    (funcall pred)))

(defun calligrus-tex-test--wait-idle (sess &optional secs)
  "Wait until SESS has no pending requests."
  (calligrus-tex-test--wait
   (lambda () (zerop (hash-table-count (calligrus-tex--session-pending sess))))
   (or secs 8.0)))

(defun calligrus-tex-test--kill-all-sessions ()
  "Stop every `calligrus-tex' session process and wait until all have exited."
  (let ((procs nil))
    (maphash (lambda (_k s)
               (let ((p (calligrus-tex--session-proc s)))
                 (when p
                   (push p procs)
                   (when (process-live-p p)
                     (ignore-errors (process-send-eof p))))))
             (copy-hash-table calligrus-tex--sessions))
    (dolist (p (process-list))
      (when (string-prefix-p "calligrus-tex" (process-name p))
        (unless (memq p procs) (push p procs))
        (when (process-live-p p)
          (ignore-errors (process-send-eof p)))))
    (when procs
      ;; Wait for clean EOF exit first so Windows releases cwd/file handles.
      (calligrus-tex-test--wait
       (lambda () (cl-every (lambda (p) (not (process-live-p p))) procs))
       2.0)
      (dolist (p procs)
        (when (process-live-p p)
          (ignore-errors (delete-process p))))
      (calligrus-tex-test--wait
       (lambda () (cl-every (lambda (p) (not (process-live-p p))) procs))
       2.0))
    (maphash (lambda (_k s) (calligrus-tex--kill-session s))
             (copy-hash-table calligrus-tex--sessions))
    (clrhash calligrus-tex--sessions)))

(defun calligrus-tex-test--delete-dir (dir)
  "Stop `calligrus-tex' processes, wait for exit, then delete temporary DIR."
  (calligrus-tex-test--kill-all-sessions)
  (when (file-directory-p dir)
    (let ((deadline (+ (float-time) 2.0))
          (deleted nil))
      (while (and (not deleted) (< (float-time) deadline))
        (condition-case nil
            (progn
              (delete-directory dir t)
              (setq deleted t))
          (file-error (sleep-for 0.02))))
      (unless deleted
        (delete-directory dir t)))))

(defmacro calligrus-tex-test--with-env (&rest body)
  "Run BODY with `calligrus-tex-command' pointed at the built binary and clean up sessions."
  (declare (indent 0))
  `(let ((calligrus-tex-command (list calligrus-tex-test--exe "--math-preview"))
         (calligrus-tex-text-width nil)
         (calligrus-tex-preview-auto nil)
         (calligrus-tex-preview-face 'default)
         (calligrus-tex-preview-slice-threshold 0.75)
         (calligrus-tex-preview-slice-min-lines 2)
         (calligrus-tex-preview-fit nil)
         (calligrus-tex-preview-fit-max-scale 3.0)
         (calligrus-tex--force-no-svg nil)
         (calligrus-tex--svg-warned nil))
     (should (and calligrus-tex-test--exe (file-executable-p calligrus-tex-test--exe)))
     (unwind-protect
         (progn ,@body)
       (calligrus-tex-test--kill-all-sessions))))

(defconst calligrus-tex-test--small-doc
  "\\documentclass{article}
\\usepackage{booktabs}
\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}
\\newcommand{\\sq}[1]{#1^2}
\\begin{document}
\\section{Intro}
Inline math $\\sq{x} + 1$ and escaped \\$5. % comment $notmath$
Also \\verb|$notverb$| and \\(y^2\\).

\\begin{verbatim}
$skip_me$
\\begin{tabular}{c} nope \\end{tabular}
\\end{verbatim}

\\begin{table}
\\caption{Small table}
\\begin{tabular}{cc}
\\toprule
A & B \\\\
\\midrule
1 & $x$ \\\\
\\bottomrule
\\end{tabular}
\\end{table}

\\section{Algo}
\\begin{algorithm}
\\caption{Small algo}
$a \\leftarrow 1$\\;
\\end{algorithm}

Broken math: $\\frac{1$
\\end{document}
")

;;; Tests

(ert-deftest calligrus-tex-test-keymap-and-prefix ()
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-p")) #'calligrus-tex-preview-at-point))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "p")) #'calligrus-tex-preview-at-point))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-l")) #'calligrus-tex-preview-at-point))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-d")) #'calligrus-tex-preview-document))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-c C-d")) #'calligrus-tex-preview-clear-document))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-f")) #'calligrus-tex-preview-reload-preamble))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-c C-f")) #'calligrus-tex-preview-restart))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-w")) #'calligrus-tex-preview-copy-svg))
  (should (eq (lookup-key calligrus-tex-preview-map (kbd "C-i")) #'calligrus-tex-preview-help))
  (let ((orig calligrus-tex-preview-prefix))
    (unwind-protect
        (progn
          (calligrus-tex--set-prefix 'calligrus-tex-preview-prefix "C-c C-x")
          (should (eq (lookup-key calligrus-tex-preview-mode-map (kbd "C-c C-x C-d"))
                      #'calligrus-tex-preview-document))
          (should-not (commandp (lookup-key calligrus-tex-preview-mode-map (kbd "C-c $ C-d")))))
      (calligrus-tex--set-prefix 'calligrus-tex-preview-prefix orig))))

(ert-deftest calligrus-tex-test-small-fixture-overlays-errors-cache-edit-clear ()
  (calligrus-tex-test--with-env
    (with-temp-buffer
      (insert calligrus-tex-test--small-doc)
      (latex-mode)
      (let ((orig-text (buffer-string)))
        (calligrus-tex-preview-buffer)
        (let ((sess (calligrus-tex--get-session)))
          (should (calligrus-tex-test--wait-idle sess))
          ;; Expected 5 items (4 preview groups + 1 error): $\sq{x}+1$, \(y^2\), table, algorithm, broken math.
          (let* ((ovs (calligrus-tex--overlays-in (point-min) (point-max)))
                 (previews (cl-remove-if-not (lambda (o) (overlay-get o 'calligrus-tex-preview)) ovs))
                 (groups (cl-remove-duplicates
                          (mapcar (lambda (o) (overlay-get o 'calligrus-tex-group)) previews)
                          :test #'eq))
                 (errors (cl-remove-if-not (lambda (o) (overlay-get o 'calligrus-tex-error)) ovs)))
            (should (= (length groups) 4))
            (should (= (length errors) 1))
            ;; Buffer text must never be modified.
            (should (string= (buffer-string) orig-text))
            ;; Every preview has a valid SVG image spec (or sliced strip), safe help-echo, and sits over its source.
            (dolist (ov previews)
              (let ((disp (overlay-get ov 'display))
                    (svg (overlay-get ov 'calligrus-tex-svg))
                    (he (overlay-get ov 'help-echo)))
                (should (or (and (eq (car-safe disp) 'image)
                                 (eq (plist-get (cdr disp) :type) 'svg))
                            (and (consp (car-safe disp))
                                 (eq (caar disp) 'slice)
                                 (eq (car-safe (cadr disp)) 'image)
                                 (eq (plist-get (cdr (cadr disp)) :type) 'svg))))
                (should (string-match-p "<svg" svg))
                (should (string= (substitute-command-keys he) he))))
            ;; Error marker sits over $\frac{1$ and has help-echo.
            (let ((eov (car errors)))
              (should (string= (buffer-substring-no-properties (overlay-start eov) (overlay-end eov))
                               "$\\frac{1$"))
              (should (stringp (overlay-get eov 'help-echo))))
            ;; Verbatim, comments and \verb were skipped (no overlay inside verbatim).
            (save-excursion
              (goto-char (point-min))
              (search-forward "$skip_me$")
              (should-not (calligrus-tex--overlay-at (match-beginning 0)))
              (goto-char (point-min))
              (search-forward "$notmath$")
              (should-not (calligrus-tex--overlay-at (match-beginning 0)))
              (goto-char (point-min))
              (search-forward "$notverb$")
              (should-not (calligrus-tex--overlay-at (match-beginning 0))))

            ;; Copy SVG at point copies the raw SVG to kill ring.
            (goto-char (overlay-start (car previews)))
            (calligrus-tex-preview-copy-svg)
            (should (string-match-p "<svg" (current-kill 0 t)))

            ;; Cache check: re-running preview-buffer sends NO requests for the 4 cached valid items
            ;; (only the 1 broken item is not cached and gets retried).
            (let ((before-count (calligrus-tex--session-request-count sess)))
              (calligrus-tex-preview-buffer)
              (should (calligrus-tex-test--wait-idle sess))
              (should (= (calligrus-tex--session-request-count sess) (+ before-count 1))))

            ;; Editing inside a preview removes its overlay.
            (let ((first-ov (car (cl-remove-if-not (lambda (o) (overlay-get o 'calligrus-tex-preview))
                                                   (calligrus-tex--overlays-in (point-min) (point-max))))))
              (goto-char (1+ (overlay-start first-ov)))
              (insert " ")
              (should-not (overlay-buffer first-ov)))

            ;; Section clearing clears only the Algo section (leaving 2 preview groups in Intro).
            (goto-char (point-min))
            (search-forward "\\section{Algo}")
            (calligrus-tex-preview-clear-section)
            (let* ((remaining (calligrus-tex--overlays-in (point-min) (point-max)))
                   (rem-groups (cl-remove-duplicates
                                (delq nil (mapcar (lambda (o) (overlay-get o 'calligrus-tex-group)) remaining))
                                :test #'eq)))
              (should (= (length rem-groups) 2)))

            ;; Buffer clearing removes everything.
            (calligrus-tex-preview-clear-buffer)
            (should (null (calligrus-tex--overlays-in (point-min) (point-max))))))))))

(ert-deftest calligrus-tex-test-paper-document-numbering-and-no-files ()
  (calligrus-tex-test--with-env
    (let* ((dir (file-name-directory calligrus-tex-test--paper))
           (files-before (sort (directory-files dir) #'string<))
           (buf (find-file-noselect calligrus-tex-test--paper)))
      (unwind-protect
          (with-current-buffer buf
            (latex-mode)
            (calligrus-tex-preview-document)
            (let ((sess (calligrus-tex--get-session buf)))
              (should (calligrus-tex-test--wait-idle sess 12.0))
              (let* ((ovs (sort (calligrus-tex--overlays-in (point-min) (point-max))
                                (lambda (a b) (< (overlay-start a) (overlay-start b)))))
                     (errors (cl-remove-if-not (lambda (o) (overlay-get o 'calligrus-tex-error)) ovs))
                     (previews (cl-remove-if-not (lambda (o) (overlay-get o 'calligrus-tex-preview)) ovs)))
                (should (null errors))
                ;; paper.tex has 4 tables + 4 algorithms = 8 top-level environments.
                (let ((groups (cl-remove-duplicates
                               (mapcar (lambda (o) (overlay-get o 'calligrus-tex-group)) previews)
                               :test #'eq)))
                  (should (= (length groups) 8))
                  ;; Table 1..4 and Algorithm 1..4 all rendered distinct SVGs.
                  (let ((svgs (mapcar (lambda (g) (plist-get g :svg)) groups)))
                    (should (= (length (cl-remove-duplicates svgs :test #'string=)) 8))))
                ;; Second document run hits cache for all 6 items -> 0 new requests!
                (let ((before (calligrus-tex--session-request-count sess)))
                  (calligrus-tex-preview-document)
                  (should (calligrus-tex-test--wait-idle sess))
                  (should (= (calligrus-tex--session-request-count sess) before)))
                ;; Clearing document removes all overlays.
                (calligrus-tex-preview-clear-document)
                (should (null (calligrus-tex--overlays-in (point-min) (point-max)))))))
        (when (buffer-live-p buf)
          (let ((kill-buffer-query-functions nil))
            (kill-buffer buf))))
      ;; No files created next to paper.tex.
      (should (equal (sort (directory-files dir) #'string<) files-before)))))

(ert-deftest calligrus-tex-test-no-svg-warning ()
  (calligrus-tex-test--with-env
    (setq calligrus-tex--force-no-svg t)
    (with-temp-buffer
      (insert "\\begin{document}\n$x^2$\n\\end{document}\n")
      (latex-mode)
      (calligrus-tex-preview-buffer)
      (should calligrus-tex--svg-warned)
      (should (null (calligrus-tex--overlays-in (point-min) (point-max)))))))

(ert-deftest calligrus-tex-test-at-point-toggle-and-environment ()
  (calligrus-tex-test--with-env
    (with-temp-buffer
      (insert "\\begin{document}\n\\begin{table}\n\\caption{T}\n\\begin{tabular}{c}x\\end{tabular}\n\\end{table}\n\\end{document}\n")
      (latex-mode)
      (goto-char (point-min))
      (search-forward "tabular")
      ;; preview-environment previews the innermost tabular.
      (calligrus-tex-preview-environment)
      (let ((sess (calligrus-tex--get-session)))
        (should (calligrus-tex-test--wait-idle sess))
        (let ((ov (calligrus-tex--overlay-at)))
          (should (and ov (overlay-get ov 'calligrus-tex-preview)))
          ;; RET toggles display off and back on.
          (calligrus-tex--toggle-overlay-at-point)
          (should-not (overlay-get ov 'display))
          (calligrus-tex--toggle-overlay-at-point)
          (should (overlay-get ov 'display))
          ;; preview-at-point on an existing preview removes it.
          (calligrus-tex-preview-at-point)
          (should-not (overlay-buffer ov)))))))

(ert-deftest calligrus-tex-test-text-width-and-reload-preamble ()
  (calligrus-tex-test--with-env
    (with-temp-buffer
      (insert "\\documentclass{article}\n\\begin{document}\n"
              "\\begin{table}\\caption{A caption long enough to wrap differently at a narrow width.}"
              "\\begin{tabular}{c}x\\end{tabular}\\end{table}\n\\end{document}\n")
      (latex-mode)
      (calligrus-tex-preview-buffer)
      (let ((sess (calligrus-tex--get-session)))
        (should (calligrus-tex-test--wait-idle sess))
        (let ((svg-default (overlay-get (car (calligrus-tex--overlays-in (point-min) (point-max)))
                                        'calligrus-tex-svg)))
          ;; Override width via defcustom -> cache miss + different SVG width.
          (setq calligrus-tex-text-width "7cm")
          (calligrus-tex-preview-buffer)
          (should (calligrus-tex-test--wait-idle sess))
          (let ((svg-narrow (overlay-get (car (calligrus-tex--overlays-in (point-min) (point-max)))
                                         'calligrus-tex-svg)))
            (should-not (string= svg-default svg-narrow)))
          ;; reload-preamble clears cache so next run sends a fresh request.
          (let ((before (calligrus-tex--session-request-count sess)))
            (calligrus-tex-preview-reload-preamble)
            (calligrus-tex-preview-buffer)
            (should (calligrus-tex-test--wait-idle sess))
            (should (> (calligrus-tex--session-request-count sess) before))))))))

(ert-deftest calligrus-tex-test-help-echo-escaping ()
  ;; Backslashes with \{, \}, \[ and \< must never trigger substitute-command-keys warnings.
  (let* ((tricky "$T \\in \\{$FG, AS$\\}$ \\[foo\\] \\<global-map>")
         (escaped (calligrus-tex--escape-help-echo tricky)))
    (should (string= (substitute-command-keys escaped) tricky))
    (should-not (string-match-p "Uses keymap" (substitute-command-keys escaped)))
    (should (string= (substitute-command-keys calligrus-tex--preview-help-echo)
                     calligrus-tex--preview-help-echo))))

(ert-deftest calligrus-tex-test-aux-discovery-and-labels ()
  (calligrus-tex-test--with-env
    (let* ((tmp (make-temp-file "cg-aux-test" t))
           (build-dir (expand-file-name "build" tmp))
           (master (expand-file-name "main.tex" tmp))
           (child (expand-file-name "chap.tex" tmp))
           (aux-main (expand-file-name "main.aux" build-dir))
           (aux-chap (expand-file-name "chap.aux" build-dir)))
      (unwind-protect
          (progn
            (make-directory build-dir t)
            (with-temp-file master
              (insert "\\documentclass{article}\n\\begin{document}\n\\input{chap}\n\\end{document}\n"))
            (with-temp-file child
              (insert "%!TEX root = main.tex\n\\begin{table}\\caption{See \\ref{sec:iv} and \\cref{alg:c}}"
                      "\\begin{tabular}{c}x\\end{tabular}\\end{table}\n"))
            (with-temp-file aux-chap
              (insert "\\newlabel{alg:c}{{5}{2}{Algo}{algocf.5}{}}\n"))
            (with-temp-file aux-main
              (insert "\\newlabel{sec:iv}{{IV-B}{1}{Method}{section.4.2}{}}\n"
                      "\\@input{chap.aux}\n"))
            (let ((buf (find-file-noselect child)))
              (unwind-protect
                  (with-current-buffer buf
                    (latex-mode)
                    ;; %!TEX root resolves to main.tex and build/main.aux is found automatically.
                    (should (string= (calligrus-tex--master-file buf) (file-truename master)))
                    (should (string= (calligrus-tex--find-aux-file (file-truename master))
                                     (file-truename aux-main)))
                    (let ((nl (calligrus-tex--read-aux-newlabels aux-main)))
                      (should (string-match-p "sec:iv" nl))
                      (should (string-match-p "alg:c" nl)))
                    ;; Preview renders using .aux labels without error.
                    (calligrus-tex-preview-buffer)
                    (let ((sess (calligrus-tex--get-session buf)))
                      (should (calligrus-tex-test--wait-idle sess))
                      (let ((svg1 (overlay-get (car (calligrus-tex--overlays-in (point-min) (point-max)))
                                               'calligrus-tex-svg)))
                        (should (string-match-p "<svg" svg1))
                        ;; Updating .aux mtime invalidates cache and re-reads .aux.
                        (sleep-for 0.05)
                        (with-temp-file aux-main
                          (insert "\\newlabel{sec:iv}{{IX-A}{1}{Method}{section.9.1}{}}\n"
                                  "\\@input{chap.aux}\n"))
                        (set-file-times aux-main (time-add (current-time) 2))
                        (calligrus-tex-preview-buffer)
                        (should (calligrus-tex-test--wait-idle sess))
                        (let ((svg2 (overlay-get (car (calligrus-tex--overlays-in (point-min) (point-max)))
                                                 'calligrus-tex-svg)))
                          (should-not (string= svg1 svg2))))))
                (when (buffer-live-p buf)
                  (let ((kill-buffer-query-functions nil)) (kill-buffer buf))))))
        (calligrus-tex-test--delete-dir tmp)))))

(defun calligrus-tex-test--tall-algo-source (n-lines)
  "Return a generic algorithm2e document with N-LINES statements."
  (let ((body ""))
    (dotimes (i n-lines)
      (setq body (concat body (format "$v_{%d} \\leftarrow %d$\\;\n" (1+ i) (1+ i)))))
    (concat "\\documentclass{article}\n"
            "\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n"
            "\\begin{document}\n"
            "\\begin{algorithm}[H]\n"
            "\\caption{Long generic algorithm}\n"
            "\\KwIn{input vector $x$}\n"
            "\\KwOut{output vector $y$}\n"
            body
            "\\end{algorithm}\n"
            "\\end{document}\n")))

(defun calligrus-tex-test--tall-table-source (n-rows)
  "Return a generic booktabs table document with N-ROWS rows."
  (let ((rows ""))
    (dotimes (i n-rows)
      (setq rows (concat rows (format "Row %d & %.3f & %.3f \\\\\n" (1+ i) (* 0.01 (1+ i)) (* 0.02 (1+ i))))))
    (concat "\\documentclass{article}\n"
            "\\usepackage{booktabs}\n"
            "\\begin{document}\n"
            "\\begin{table}[htbp]\n"
            "\\caption{Tall generic table}\n"
            "\\begin{tabular}{lcc}\n"
            "\\toprule\n"
            "Item & Metric A & Metric B \\\\\n"
            "\\midrule\n"
            rows
            "\\bottomrule\n"
            "\\end{tabular}\n"
            "\\end{table}\n"
            "\\end{document}\n")))

(ert-deftest calligrus-tex-test-tall-preview-strips ()
  (calligrus-tex-test--with-env
    ;; 1. A short preview below calligrus-tex-preview-slice-threshold stays ONE overlay.
    (with-temp-buffer
      (insert (calligrus-tex-test--tall-algo-source 4))
      (latex-mode)
      (calligrus-tex-preview-buffer)
      (let ((sess (calligrus-tex--get-session)))
        (should (calligrus-tex-test--wait-idle sess))
        (let ((ovs (calligrus-tex--overlays-in (point-min) (point-max))))
          (should (= (length ovs) 1))
          (should (null (plist-get (overlay-get (car ovs) 'calligrus-tex-group) :slices))))))

    ;; 2. Setting calligrus-tex-preview-slice-threshold to nil disables slicing even for >40 lines.
    (let ((calligrus-tex-preview-slice-threshold nil))
      (with-temp-buffer
        (insert (calligrus-tex-test--tall-algo-source 44))
        (latex-mode)
        (calligrus-tex-preview-buffer)
        (let ((sess (calligrus-tex--get-session)))
          (should (calligrus-tex-test--wait-idle sess))
          (should (= (length (calligrus-tex--overlays-in (point-min) (point-max))) 1)))))

    ;; 3. A >40-line algorithm above threshold is sliced at safe cuts, >= min-lines each, whole pixels.
    (with-temp-buffer
      (insert (calligrus-tex-test--tall-algo-source 44))
      (latex-mode)
      (calligrus-tex-preview-buffer)
      (let ((sess (calligrus-tex--get-session)))
        (should (calligrus-tex-test--wait-idle sess))
        (let* ((ovs (sort (calligrus-tex--overlays-in (point-min) (point-max))
                          (lambda (a b) (< (overlay-start a) (overlay-start b)))))
               (grp (overlay-get (car ovs) 'calligrus-tex-group))
               (svg (plist-get grp :svg))
               (img-w (plist-get grp :img-w))
               (img-h (plist-get grp :img-h))
               (slices (plist-get grp :slices))
               (h-ex (calligrus-tex--svg-height-ex svg))
               (cuts-ex (calligrus-tex--svg-safe-cuts-ex svg))
               (cuts-px (mapcar (lambda (c) (round (* (/ c h-ex) (float img-h)))) cuts-ex))
               (min-px (* calligrus-tex-preview-slice-min-lines (calligrus-tex--default-line-height-px)))
               (n (length ovs)))
          (should (> n 1))
          (should (= n (length slices)))
          (should (= n (length (plist-get grp :overlays))))
          ;; Verify whole-pixel slices, safe-cut alignment, minimum height, and exact sum == img-h.
          (let ((y-sum 0))
            (dotimes (i n)
              (let* ((sl (nth i slices))
                     (y (car sl))
                     (h (cdr sl))
                     (disp (overlay-get (nth i ovs) 'display))
                     (spec (car disp)))
                (should (integerp y))
                (should (integerp h))
                (should (= y y-sum))
                (should (>= h min-px))
                (when (> i 0)
                  (should (memq y cuts-px)))
                (should (equal spec (list 'slice 0 y img-w h)))
                (setq y-sum (+ y-sum h))))
            (should (= y-sum img-h)))
          ;; No gaps between strips: strip i ends at line-end, strip i+1 starts at next line.
          (dotimes (i (1- n))
            (should (= (1+ (overlay-end (nth i ovs))) (overlay-start (nth (1+ i) ovs)))))
          ;; Cursor movement passes through the strips cleanly.
          (goto-char (overlay-start (car ovs)))
          (forward-line 1)
          (should (= (point) (overlay-start (nth 1 ovs))))
          ;; Toggle hides ALL strips together, then restores them.
          (calligrus-tex--toggle-overlay-at-point)
          (dolist (o ovs) (should-not (overlay-get o 'display)))
          (calligrus-tex--toggle-overlay-at-point)
          (dolist (o ovs) (should (overlay-get o 'display)))
          ;; Refresh (rescale/recolour) preserves group semantics.
          (calligrus-tex--refresh-overlays-in-buffer (current-buffer))
          (setq ovs (sort (calligrus-tex--overlays-in (point-min) (point-max))
                          (lambda (a b) (< (overlay-start a) (overlay-start b)))))
          (should (= (length ovs) n))
          ;; Editing inside strip 2 removes the ENTIRE group (including newline overlays).
          (goto-char (overlay-start (nth 1 ovs)))
          (insert " ")
          (should (null (calligrus-tex--overlays-in (point-min) (point-max))))
          (should (null (cl-remove-if-not (lambda (o) (overlay-get o 'calligrus-tex-strip-nl))
                                          (overlays-in (point-min) (point-max))))))))))

(ert-deftest calligrus-tex-test-strip-no-gaps-line-spacing ()
  (dolist (src (list (calligrus-tex-test--tall-algo-source 42)
                     (calligrus-tex-test--tall-table-source 30)))
    (dolist (ls '(0 0.2 4))
      (calligrus-tex-test--with-env
        (with-temp-buffer
          (setq-local line-spacing ls)
          (insert src)
          (latex-mode)
          (calligrus-tex-preview-buffer)
          (let ((sess (calligrus-tex--get-session)))
            (should (calligrus-tex-test--wait-idle sess))
            (let* ((ovs (sort (calligrus-tex--overlays-in (point-min) (point-max))
                              (lambda (a b) (< (overlay-start a) (overlay-start b)))))
                   (grp (overlay-get (car ovs) 'calligrus-tex-group))
                   (nl-ovs (plist-get grp :nl-overlays))
                   (slices (plist-get grp :slices))
                   (img-h (plist-get grp :img-h))
                   (min-px (* calligrus-tex-preview-slice-min-lines (calligrus-tex--default-line-height-px)))
                   (n (length ovs)))
              (should (> n 1))
              (should (= (apply #'+ (mapcar #'cdr slices)) img-h))
              (dolist (sl slices)
                (should (>= (cdr sl) min-px)))
              ;; Every interior newline between strips has line-height=t and line-spacing=0.
              (should (= (length nl-ovs) (1- n)))
              (dotimes (i (1- n))
                (let ((nl (nth i nl-ovs))
                      (s-end (overlay-end (nth i ovs))))
                  (should (= (overlay-start nl) s-end))
                  (should (= (overlay-end nl) (1+ s-end)))
                  (should (eq (char-after s-end) ?\n))
                  (should (eq (overlay-get nl 'line-height) t))
                  (should (eql (overlay-get nl 'line-spacing) 0))))
              ;; Toggling to source clears line-height/line-spacing; toggling back restores them.
              (goto-char (overlay-start (car ovs)))
              (calligrus-tex--toggle-overlay-at-point)
              (dolist (nl nl-ovs)
                (should-not (overlay-get nl 'line-height))
                (should-not (overlay-get nl 'line-spacing)))
              (calligrus-tex--toggle-overlay-at-point)
              (dolist (nl nl-ovs)
                (should (eq (overlay-get nl 'line-height) t))
                (should (eql (overlay-get nl 'line-spacing) 0))))))))))

(ert-deftest calligrus-tex-test-no-nested-math-inside-algo-or-table ()
  (calligrus-tex-test--with-env
    (with-temp-buffer
      (insert "\\documentclass{article}\n\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n\\begin{document}\n"
              "\\begin{algorithm}[H]\n"
              "\\caption{Nested math test}\n"
              "$x \\leftarrow 1$\\;\n"
              "$y \\leftarrow x + 2$\\;\n"
              "\\end{algorithm}\n\n"
              "\\begin{table}[htbp]\n"
              "\\caption{Table with $\\alpha$}\n"
              "\\begin{tabular}{ll}\n"
              "$a$ & $b$ \\\\\n"
              "\\end{tabular}\n"
              "\\end{table}\n"
              "\\end{document}\n")
      (latex-mode)
      ;; 1. Document/buffer scan returns ONLY the 2 outer environments, never inner $...$.
      (let ((items (calligrus-tex--scan-region (point-min) (point-max))))
        (should (= (length items) 2))
        (should (equal (mapcar #'calligrus-tex--item-env items) '("algorithm" "table"))))
      ;; 2. Region strictly inside the algorithm returns the enclosing algorithm, not inner $x$.
      (goto-char (point-min))
      (search-forward "$x \\leftarrow 1$")
      (let* ((mb (match-beginning 0))
             (me (match-end 0))
             (ritems (calligrus-tex--scan-region mb me)))
        (should (= (length ritems) 1))
        (should (equal (calligrus-tex--item-env (car ritems)) "algorithm"))
        ;; 3. At-point on inner $x$ returns the enclosing algorithm.
        (should (equal (calligrus-tex--item-env (calligrus-tex--item-at-point (+ mb 2))) "algorithm"))
        ;; 4. Stale inner overlay inside the algorithm is removed when the algorithm is previewed.
        (let ((stale (make-overlay mb me (current-buffer) t nil)))
          (overlay-put stale 'calligrus-tex-preview t)
          (calligrus-tex-preview-buffer)
          (let ((sess (calligrus-tex--get-session)))
            (should (calligrus-tex-test--wait-idle sess))
            (should-not (overlay-buffer stale))
            ;; Count distinct groups: must be exactly 2 (algorithm and table), 0 inline overlays.
            (let ((groups (make-hash-table :test 'eq)))
              (dolist (o (calligrus-tex--overlays-in (point-min) (point-max)))
                (should-not (overlay-get o 'calligrus-tex-inline))
                (puthash (overlay-get o 'calligrus-tex-group) t groups))
              (should (= (hash-table-count groups) 2))))))
      ;; 5. Environment-at-point inside tabular inside table returns table (outermost).
      (goto-char (point-min))
      (search-forward "$a$")
      (should (equal (calligrus-tex--item-env (calligrus-tex--environment-at-point (point))) "table")))))

(ert-deftest calligrus-tex-test-ieee-author-preamble-and-mbox-aux ()
  (calligrus-tex-test--with-env
    (let* ((tmp (make-temp-file "calligrus-ieee-" t))
           (tex-file (expand-file-name "main.tex" tmp))
           (aux-file (expand-file-name "main.aux" tmp)))
      (unwind-protect
          (progn
            (with-temp-file aux-file
              (insert "\\relax\n"
                      "\\newlabel{sec:sub}{{\\mbox  {II-D}}{4}{Sub}{subsection.2.4}{}}\n"))
            (with-temp-file tex-file
              (insert "\\documentclass[conference]{IEEEtran}\n"
                      "\\IEEEoverridecommandlockouts\n"
                      "\\pdfminorversion=4\n"
                      "\\title{Generic Paper}\n"
                      "\\author{\\IEEEauthorblockN{A. Author$^{1}$, B. Author$^{1,*}$}\\\\\n"
                      "\\IEEEauthorblockA{$^{1}$Dept., University\\\\\n"
                      "City, Country}}\n"
                      "\\begin{document}\n"
                      "\\begin{table}[htbp]\n"
                      "\\caption{See Sec.~\\ref{sec:sub}.}\n"
                      "\\begin{tabular}{ll}a & b \\\\\\end{tabular}\n"
                      "\\end{table}\n"
                      "\\end{document}\n"))
            (let ((buf (find-file-noselect tex-file)))
              (unwind-protect
                  (with-current-buffer buf
                    (latex-mode)
                    (calligrus-tex-preview-buffer)
                    (let ((sess (calligrus-tex--get-session buf)))
                      (should (calligrus-tex-test--wait-idle sess))
                      (let ((ovs (calligrus-tex--overlays-in (point-min) (point-max))))
                        (should (> (length ovs) 0))
                        (dolist (o ovs)
                          (should-not (overlay-get o 'calligrus-tex-error))))))
                (when (buffer-live-p buf)
                  (let ((kill-buffer-query-functions nil)) (kill-buffer buf))))))
        (calligrus-tex-test--delete-dir tmp)))))

(ert-deftest calligrus-tex-test-preview-colour-face ()
  (calligrus-tex-test--with-env
    (with-temp-buffer
      (insert "\\documentclass{article}\n\\begin{document}\n"
              "Plain $x + 1$ here.\n\n"
              "\\begin{table}[htbp]\n\\caption{T}\n\\begin{tabular}{ll}a & b\\\\\\end{tabular}\n\\end{table}\n"
              "\\end{document}\n")
      ;; Explicitly put a blue keyword face on \begin{table} to simulate font-lock.
      (goto-char (point-min))
      (search-forward "\\begin{table}")
      (put-text-property (match-beginning 0) (match-end 0) 'face 'font-lock-keyword-face)
      (let* ((dummy-svg "<svg fill=\"currentColor\"></svg>")
             (img-plain (calligrus-tex--make-image dummy-svg (point-min) t))
             (img-kw (calligrus-tex--make-image dummy-svg (match-beginning 0) nil)))
        ;; Both must get the exact same foreground colour (from calligrus-tex-preview-face, default 'default).
        (should (equal (plist-get (cdr img-plain) :data)
                       (plist-get (cdr img-kw) :data)))
        ;; Changing calligrus-tex-preview-face changes the rendered SVG colour.
        (let ((orig-fg (face-foreground 'default nil 'default)))
          (ignore orig-fg)
          (let ((calligrus-tex-preview-face 'error))
            (let ((img-err (calligrus-tex--make-image dummy-svg (match-beginning 0) nil)))
              (when (and (face-foreground 'error nil 'default)
                         (not (equal (face-foreground 'error nil 'default)
                                     (face-foreground 'default nil 'default))))
                (should-not (equal (plist-get (cdr img-err) :data)
                                   (plist-get (cdr img-kw) :data)))))))))))

(ert-deftest calligrus-tex-test-citations-from-aux ()
  (calligrus-tex-test--with-env
    (let* ((tmp (make-temp-file "calligrus-cite-" t))
           (tex-file (expand-file-name "main.tex" tmp))
           (aux-main (expand-file-name "main.aux" tmp))
           (aux-chap (expand-file-name "chap.aux" tmp)))
      (unwind-protect
          (progn
            (with-temp-file aux-chap
              (insert "\\bibcite{jones2025}{2}\n"))
            (with-temp-file aux-main
              (insert "\\relax\n"
                      "\\bibcite{smith2024}{1}\n"
                      "\\@input{chap.aux}\n"))
            (with-temp-file tex-file
              (insert "\\documentclass{article}\n\\begin{document}\n"
                      "\\begin{table}[htbp]\n"
                      "\\caption{Compare \\cite{smith2024, jones2025}, \\citep[p.~4]{smith2024}, and \\cite{unknown99}.}\n"
                      "\\begin{tabular}{ll}a & b\\\\\\end{tabular}\n"
                      "\\end{table}\n"
                      "\\end{document}\n"))
            ;; Verify both main and chapter \bibcite lines are collected read-only.
            (let ((aux-lines (calligrus-tex--read-aux-newlabels aux-main)))
              (should (string-match-p "\\\\bibcite{smith2024}{1}" aux-lines))
              (should (string-match-p "\\\\bibcite{jones2025}{2}" aux-lines)))
            (let ((buf (find-file-noselect tex-file)))
              (unwind-protect
                  (with-current-buffer buf
                    (latex-mode)
                    (calligrus-tex-preview-buffer)
                    (let ((sess (calligrus-tex--get-session buf)))
                      (should (calligrus-tex-test--wait-idle sess))
                      (let ((ovs (calligrus-tex--overlays-in (point-min) (point-max))))
                        (should (> (length ovs) 0))
                        (dolist (o ovs)
                          (should-not (overlay-get o 'calligrus-tex-error))))))
                (when (buffer-live-p buf)
                  (let ((kill-buffer-query-functions nil)) (kill-buffer buf))))))
        (calligrus-tex-test--delete-dir tmp)))))

(ert-deftest calligrus-tex-test-aux-caption-numbers-and-class-styles ()
  (calligrus-tex-test--with-env
    (let* ((tmp (make-temp-file "calligrus-cap-" t))
           (tex-file (expand-file-name "main.tex" tmp))
           (aux-file (expand-file-name "main.aux" tmp)))
      (unwind-protect
          (progn
            (with-temp-file aux-file
              (insert "\\relax\n"
                      "\\newlabel{tab:five}{{V}{6}{Bench}{table.5}{}}\n"
                      "\\newlabel{alg:three}{{3}{5}{Algo}{algocf.3}{}}\n"))
            (with-temp-file tex-file
              (insert "\\documentclass[conference]{IEEEtran}\n"
                      "\\usepackage{booktabs}\n"
                      "\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n"
                      "\\begin{document}\n"
                      "\\begin{table}[htbp]\n"
                      "\\caption{Benchmark summary.}\n"
                      "\\label{tab:five}\n"
                      "\\begin{tabular}{ll}a & b\\\\\\end{tabular}\n"
                      "\\end{table}\n\n"
                      "\\begin{algorithm}[H]\n"
                      "\\caption{Generic procedure.}\n"
                      "\\label{alg:three}\n"
                      "$x \\leftarrow 1$\\;\n"
                      "\\end{algorithm}\n"
                      "\\end{document}\n"))
            (let ((buf (find-file-noselect tex-file)))
              (unwind-protect
                  (with-current-buffer buf
                    (latex-mode)
                    (calligrus-tex-preview-buffer)
                    (let ((sess (calligrus-tex--get-session buf)))
                      (should (calligrus-tex-test--wait-idle sess))
                      (let* ((ovs (calligrus-tex--overlays-in (point-min) (point-max)))
                             (groups (make-hash-table :test 'eq)))
                        (should (> (length ovs) 0))
                        (dolist (o ovs)
                          (should-not (overlay-get o 'calligrus-tex-error))
                          (puthash (overlay-get o 'calligrus-tex-group) t groups))
                        (should (= (hash-table-count groups) 2)))))
                (when (buffer-live-p buf)
                  (let ((kill-buffer-query-functions nil)) (kill-buffer buf))))))
        (calligrus-tex-test--delete-dir tmp)))))

(ert-deftest calligrus-tex-test-fit-to-window ()
  (calligrus-tex-test--with-env
    (let ((mock-win-w 1200))
      (cl-letf (((symbol-function 'calligrus-tex--window-body-width-px)
                 (lambda (&optional _buf _win) mock-win-w)))
        (with-temp-buffer
          (insert "\\documentclass[conference]{IEEEtran}\n"
                  "\\usepackage{booktabs}\n"
                  "\\begin{document}\n"
                  "Inline $x + 1$ here.\n\n"
                  "\\begin{table*}[htbp]\n\\caption{Wide starred table}\n"
                  "\\begin{tabular}{@{}p{0.9\\textwidth}@{}}Wide row\\\\\\end{tabular}\n\\end{table*}\n\n"
                  "\\begin{table}[htbp]\n\\caption{Column table}\n"
                  "\\begin{tabular}{@{}p{0.9\\columnwidth}@{}}Col row\\\\\\end{tabular}\n\\end{table}\n\n"
                  "\\begin{tabular}{ll}a & b\\\\\\end{tabular}\n"
                  "\\end{document}\n")
          (latex-mode)
          (calligrus-tex-preview-mode 1)
          ;; 1. With fit=nil, capture baseline widths of math, table*, table, narrow tabular.
          (let ((calligrus-tex-preview-fit nil))
            (calligrus-tex-preview-buffer)
            (let ((sess (calligrus-tex--get-session)))
              (should (calligrus-tex-test--wait-idle sess))
              (should (= (calligrus-tex--fit-factor sess (current-buffer)) 1.0))
              (let* ((ovs (sort (calligrus-tex--overlays-in (point-min) (point-max))
                                (lambda (a b) (< (overlay-start a) (overlay-start b)))))
                     (get-w (lambda (idx)
                              (calligrus-tex--svg-width-ex (overlay-get (nth idx ovs) 'calligrus-tex-svg))))
                     (w-math-nofit (funcall get-w 0))
                     (w-star-nofit (funcall get-w 1))
                     (w-col-nofit (funcall get-w 2))
                     (w-nar-nofit (funcall get-w 3)))
                ;; 2. Enable fit=t at mock-win-w = 1200 px.
                (let ((calligrus-tex-preview-fit t)
                      (calligrus-tex-preview-fit-max-scale 3.0))
                  (let ((f1 (calligrus-tex--fit-factor sess (current-buffer))))
                    (should (> f1 1.0))
                    (should (<= f1 3.0))
                    ;; Max cap: huge window caps at calligrus-tex-preview-fit-max-scale.
                    (setq mock-win-w 9000)
                    (should (= (calligrus-tex--fit-factor sess (current-buffer)) 3.0))
                    ;; Min cap: tiny window clamps at calligrus-tex--fit-min-scale (0.5).
                    (setq mock-win-w 50)
                    (should (= (calligrus-tex--fit-factor sess (current-buffer)) 0.5))
                    (setq mock-win-w 1200)
                    (calligrus-tex-preview-buffer)
                    (should (calligrus-tex-test--wait-idle sess))
                    (let* ((ovs2 (sort (calligrus-tex--overlays-in (point-min) (point-max))
                                       (lambda (a b) (< (overlay-start a) (overlay-start b)))))
                           (seen (make-hash-table :test 'eq))
                           (groups nil))
                      (dolist (o ovs2)
                        (let ((g (overlay-get o 'calligrus-tex-group)))
                          (when (and g (not (gethash g seen)))
                            (puthash g t seen)
                            (push g groups))))
                      (setq groups (nreverse groups))
                      (should (= (length groups) 4))
                      (let ((w-math-fit (calligrus-tex--svg-width-ex (plist-get (nth 0 groups) :svg)))
                            (w-star-fit (calligrus-tex--svg-width-ex (plist-get (nth 1 groups) :svg)))
                            (w-col-fit  (calligrus-tex--svg-width-ex (plist-get (nth 2 groups) :svg)))
                            (w-nar-fit  (calligrus-tex--svg-width-ex (plist-get (nth 3 groups) :svg))))
                        ;; Maths is unaffected by fit-to-window.
                        (should (< (abs (- w-math-fit w-math-nofit)) 0.01))
                        ;; table*, table, and narrow tabular all scaled by the SAME factor f1!
                        (should (< (abs (- (/ w-star-fit w-star-nofit) f1)) 0.02))
                        (should (< (abs (- (/ w-col-fit w-col-nofit) f1)) 0.02))
                        (should (< (abs (- (/ w-nar-fit w-nar-nofit) f1)) 0.02))
                        ;; Proportions preserved: narrow < column < starred.
                        (should (< w-nar-fit w-col-fit))
                        (should (< w-col-fit w-star-fit))))
                    ;; 3. Simulated resize: <16 px delta does NOT schedule a refit; >=16 px schedules once.
                    (save-window-excursion
                      (switch-to-buffer (current-buffer))
                      (let ((before-cnt (calligrus-tex--session-request-count sess)))
                        (setq mock-win-w 1205)
                        (calligrus-tex--on-window-size-change (selected-frame))
                        (should-not calligrus-tex--resize-timer)
                        (setq mock-win-w 1600)
                        (calligrus-tex--on-window-size-change (selected-frame))
                        (should calligrus-tex--resize-timer)
                        (cancel-timer calligrus-tex--resize-timer)
                        (calligrus-tex--refit-visible-previews (current-buffer))
                        (should (calligrus-tex-test--wait-idle sess))
                        (let ((after-cnt (calligrus-tex--session-request-count sess))
                              (f2 (calligrus-tex--fit-factor sess (current-buffer))))
                          ;; Refit rescales SVGs without sending new RPCs (counters untouched).
                          (should (= after-cnt before-cnt))
                          ;; All 3 text-env previews now have the new factor f2; math is unchanged.
                          (let ((seen2 (make-hash-table :test 'eq))
                                (t-cnt 0)
                                (m-cnt 0))
                            (dolist (o (calligrus-tex--overlays-in (point-min) (point-max)))
                              (let ((g (overlay-get o 'calligrus-tex-group)))
                                (when (and g (not (gethash g seen2)))
                                  (puthash g t seen2)
                                  (if (plist-get g :text-env)
                                      (progn
                                        (setq t-cnt (1+ t-cnt))
                                        (should (< (abs (- (plist-get g :req-sc) f2)) 0.002)))
                                    (setq m-cnt (1+ m-cnt))))))
                            (should (= t-cnt 3))
                            (should (= m-cnt 1)))
                          ;; Calling resize handler again at same width does NOT trigger a loop.
                          (calligrus-tex--on-window-size-change (selected-frame))
                          (should-not calligrus-tex--resize-timer))))))))))))))

(ert-deftest calligrus-tex-test-fit-never-overflows ()
  "Verify fit-to-window accounts for display-line-numbers, overfull tables,
narrow windows, resize, and text-scale-adjust without overflowing or looping."
  (calligrus-tex-test--with-env
    (let ((mock-win-w 900))
      (cl-letf (((symbol-function 'calligrus-tex--window-body-width-px)
                 (lambda (&optional _buf _win) mock-win-w)))
        (with-temp-buffer
          (insert "\\documentclass[conference]{IEEEtran}\n"
                  "\\usepackage{booktabs}\n"
                  "\\begin{document}\n"
                  "\\begin{table*}[htbp]\n\\caption{Overfull wide table}\n"
                  "\\begin{tabular}{cccccccccc}\n\\toprule\n"
                  "ColumnOne & ColumnTwo & ColumnThree & ColumnFour & ColumnFive & "
                  "ColumnSix & ColumnSeven & ColumnEight & ColumnNine & ColumnTen \\\\\n"
                  "\\midrule\n"
                  "123456.78 & 234567.89 & 345678.90 & 456789.01 & 567890.12 & "
                  "678901.23 & 789012.34 & 890123.45 & 901234.56 & 012345.67 \\\\\n"
                  "\\bottomrule\n\\end{tabular}\n\\end{table*}\n\n"
                  "\\begin{table}[htbp]\n\\caption{Normal column table}\n"
                  "\\begin{tabular}{ll}Alpha & Beta\\\\\\end{tabular}\n\\end{table}\n"
                  "\\end{document}\n")
          (latex-mode)
          (calligrus-tex-preview-mode 1)
          (let ((calligrus-tex-preview-fit t)
                (calligrus-tex-preview-fit-max-scale 3.0)
                (sess (calligrus-tex--get-session)))
            (calligrus-tex--sync-preamble sess (current-buffer))
            ;; 1. display-line-numbers off vs on: available width and fit factor shrink.
            (setq-local display-line-numbers nil)
            (let ((avail-off (calligrus-tex--window-available-width-px (current-buffer)))
                  (fac-off (calligrus-tex--fit-factor sess (current-buffer))))
              (should (< avail-off mock-win-w))
              (setq-local display-line-numbers t)
              (let ((avail-on (calligrus-tex--window-available-width-px (current-buffer)))
                    (fac-on (calligrus-tex--fit-factor sess (current-buffer))))
                (should (< avail-on avail-off))
                (should (< fac-on fac-off))
                ;; 2. Render with display-line-numbers ON:
                ;; overfull table* must shrink individually to <= avail-on,
                ;; while normal table keeps the shared factor (img-scale = buffer-scale).
                (calligrus-tex-preview-buffer)
                (should (calligrus-tex-test--wait-idle sess))
                (let* ((ovs (sort (calligrus-tex--overlays-in (point-min) (point-max))
                                  (lambda (a b) (< (overlay-start a) (overlay-start b)))))
                       (seen (make-hash-table :test 'eq))
                       (groups nil))
                  (dolist (o ovs)
                    (let ((g (overlay-get o 'calligrus-tex-group)))
                      (when (and g (not (gethash g seen)))
                        (puthash g t seen)
                        (push g groups))))
                  (setq groups (nreverse groups))
                  (should (= (length groups) 2))
                  (let* ((g-wide (nth 0 groups))
                         (g-norm (nth 1 groups))
                         (w-wide (plist-get g-wide :img-w))
                         (w-norm (plist-get g-norm :img-w))
                         (sc-wide (plist-get g-wide :img-scale))
                         (sc-norm (plist-get g-norm :img-scale))
                         (base-sc (calligrus-tex--buffer-scale)))
                    ;; Neither preview overflows available width.
                    (should (<= w-wide avail-on))
                    (should (<= w-norm avail-on))
                    ;; Overfull table* was shrunk individually; normal table kept shared factor.
                    (should (< sc-wide sc-norm))
                    (should (< (abs (- sc-norm base-sc)) 0.001))
                    ;; Effective zoom stays >= min-scale.
                    (should (>= (* (plist-get g-wide :req-sc) (/ sc-wide base-sc))
                                (- calligrus-tex--fit-min-scale 0.01)))))
                ;; 3. text-scale-adjust zoom-in: immediate refresh must still not overflow avail-on.
                (setq-local text-scale-mode-amount 2)
                (calligrus-tex--on-text-scale-change)
                (when calligrus-tex--resize-timer
                  (cancel-timer calligrus-tex--resize-timer)
                  (setq calligrus-tex--resize-timer nil))
                (dolist (o (calligrus-tex--overlays-in (point-min) (point-max)))
                  (let ((g (overlay-get o 'calligrus-tex-group)))
                    (should (<= (plist-get g :img-w) avail-on))))
                (setq-local text-scale-mode-amount 0)
                ;; 4. Narrow window: fit factor hits min-scale (0.5) and does not shrink below it.
                (setq mock-win-w 200)
                (let ((f-narrow (calligrus-tex--fit-factor sess (current-buffer))))
                  (should (= f-narrow calligrus-tex--fit-min-scale))
                  (calligrus-tex-preview-buffer)
                  (should (calligrus-tex-test--wait-idle sess))
                  (dolist (o (calligrus-tex--overlays-in (point-min) (point-max)))
                    (let ((g (overlay-get o 'calligrus-tex-group)))
                      (should (= (plist-get g :req-sc) calligrus-tex--fit-min-scale))
                      (should (< (abs (- (plist-get g :img-scale) (calligrus-tex--buffer-scale)))
                                 0.001)))))
                ;; 5. Resize back to 1100 px: triggers refit once, no loop on repeat call.
                (save-window-excursion
                  (switch-to-buffer (current-buffer))
                  (setq mock-win-w 1100)
                  (calligrus-tex--on-window-size-change (selected-frame))
                  (should calligrus-tex--resize-timer)
                  (cancel-timer calligrus-tex--resize-timer)
                  (setq calligrus-tex--resize-timer nil)
                  (calligrus-tex--refit-visible-previews (current-buffer))
                  (should (calligrus-tex-test--wait-idle sess))
                  (let ((avail-1100 (calligrus-tex--window-available-width-px (current-buffer))))
                    (dolist (o (calligrus-tex--overlays-in (point-min) (point-max)))
                      (let ((g (overlay-get o 'calligrus-tex-group)))
                        (should (<= (plist-get g :img-w) avail-1100)))))
                  ;; Repeat at same width must NOT schedule another refit (no loop).
                  (calligrus-tex--on-window-size-change (selected-frame))
                  (should-not calligrus-tex--resize-timer))))))))))

(ert-deftest calligrus-tex-test-fit-refit-all-and-cancel ()
  "Verify resize refits visible and off-screen tables, cancels mid-pass on a
second resize, preserves session table numbers, and uses narrowest window."
  (calligrus-tex-test--with-env
    (let ((mock-win-w 900))
      (cl-letf (((symbol-function 'calligrus-tex--window-body-width-px)
                 (lambda (&optional _buf _win) mock-win-w)))
        (with-temp-buffer
          (insert "\\documentclass{article}\n"
                  "\\usepackage{booktabs}\n"
                  "\\begin{document}\n"
                  "Inline $a + b$ here.\n\n"
                  "\\begin{table}[htbp]\n\\caption{First table}\n"
                  "\\begin{tabular}{ll}A & 1\\\\\\end{tabular}\n\\end{table}\n\n")
          ;; Push remaining tables well off-screen (> 200 lines down).
          (dotimes (_ 120) (insert "Filler paragraph line.\n"))
          (insert "\\begin{table}[htbp]\n\\caption{Second table}\n"
                  "\\begin{tabular}{ll}B & 2\\\\\\end{tabular}\n\\end{table}\n\n")
          (dotimes (_ 120) (insert "More filler text.\n"))
          (insert "\\begin{table}[htbp]\n\\caption{Third table}\n"
                  "\\begin{tabular}{ll}C & 3\\\\\\end{tabular}\n\\end{table}\n\n"
                  "\\begin{table}[htbp]\n\\caption{Fourth table}\n"
                  "\\begin{tabular}{ll}D & 4\\\\\\end{tabular}\n\\end{table}\n"
                  "\\end{document}\n")
          (latex-mode)
          (calligrus-tex-preview-mode 1)
          (let ((calligrus-tex-preview-fit t)
                (calligrus-tex-preview-fit-max-scale 3.0)
                (sess (calligrus-tex--get-session)))
            (save-window-excursion
              (switch-to-buffer (current-buffer))
              (goto-char (point-min))
              (calligrus-tex-preview-buffer)
              (should (calligrus-tex-test--wait-idle sess))
              (let* ((get-groups
                      (lambda ()
                        (let ((seen (make-hash-table :test 'eq))
                              (res nil))
                          (dolist (o (sort (calligrus-tex--overlays-in (point-min) (point-max))
                                           (lambda (a b) (< (overlay-start a) (overlay-start b)))))
                            (let ((g (overlay-get o 'calligrus-tex-group)))
                              (when (and g (not (gethash g seen)))
                                (puthash g t seen)
                                (push g res))))
                          (nreverse res))))
                     (svg-body (lambda (s)
                                 (let ((p (string-match ">" s)))
                                   (if p (substring s (1+ p)) s))))
                     (initial (funcall get-groups))
                     (math-w0 (calligrus-tex--svg-width-ex (plist-get (nth 0 initial) :svg)))
                     (bodies0 (mapcar (lambda (g) (funcall svg-body (plist-get g :svg)))
                                      (cdr initial)))
                     (req-cnt0 (calligrus-tex--session-request-count sess)))
                (should (= (length initial) 5)) ; 1 math + 4 tables
                ;; Simulate first resize (900 -> 1300) with only first table visible.
                (let ((table1-end (plist-get (nth 1 initial) :end)))
                  (cl-letf (((symbol-function 'window-start) (lambda (&optional _w) (point-min)))
                            ((symbol-function 'window-end) (lambda (&optional _w _u) (+ table1-end 20))))
                    (setq mock-win-w 1300)
                    (calligrus-tex--refit-all-previews (current-buffer))
                    ;; Background step timer must be queued for the 3 off-screen tables.
                    (should calligrus-tex--refit-step-timer)
                    (let ((gen1 calligrus-tex--refit-gen))
                      ;; Before off-screen tables finish, trigger a SECOND resize (1300 -> 1500).
                      (setq mock-win-w 1500)
                      (calligrus-tex--on-window-size-change (selected-frame))
                      ;; Old pass must be cancelled and generation incremented.
                      (should (> calligrus-tex--refit-gen gen1))
                      (should-not calligrus-tex--refit-step-timer)
                      (should calligrus-tex--resize-timer)
                      (cancel-timer calligrus-tex--resize-timer)
                      (setq calligrus-tex--resize-timer nil)
                      ;; Run the second pass and drain all background steps.
                      (calligrus-tex--refit-all-previews (current-buffer) calligrus-tex--refit-gen)
                      (let ((deadline (+ (float-time) 2.0)))
                        (while (and calligrus-tex--refit-step-timer (< (float-time) deadline))
                          (accept-process-output nil 0.01)))
                      (should-not calligrus-tex--refit-step-timer))))
                ;; Verify every table (visible + off-screen) now has the 1500-px factor,
                ;; maths is untouched, session counters did not increment, and SVG paths
                ;; (including Table 1..4 numbers) are byte-for-byte identical.
                (let* ((f-1500 (calligrus-tex--fit-factor sess (current-buffer)))
                       (after (funcall get-groups))
                       (math-w1 (calligrus-tex--svg-width-ex (plist-get (nth 0 after) :svg)))
                       (bodies1 (mapcar (lambda (g) (funcall svg-body (plist-get g :svg)))
                                        (cdr after))))
                  (should (= (length after) 5))
                  (should (= (calligrus-tex--session-request-count sess) req-cnt0))
                  (should (< (abs (- math-w1 math-w0)) 0.001))
                  (should (equal bodies1 bodies0))
                  (dolist (g (cdr after))
                    (should (< (abs (- (plist-get g :req-sc) f-1500)) 0.002))))))
            ;; Multiple windows showing the same buffer: narrowest window wins.
            (let ((w-wide 'win-wide)
                  (w-narrow 'win-narrow))
              (cl-letf (((symbol-function 'get-buffer-window-list)
                         (lambda (&optional _b _m _f) (list w-wide w-narrow)))
                        ((symbol-function 'window-margins) (lambda (&optional _w) '(nil)))
                        ((symbol-function 'calligrus-tex--line-number-width-px)
                         (lambda (_w _b) 0))
                        ((symbol-function 'calligrus-tex--window-body-width-px)
                         (lambda (&optional _b w) (if (eq w w-narrow) 600 1400))))
                (should (= (calligrus-tex--window-available-width-px (current-buffer))
                           (- 600 calligrus-tex--fit-margin-px)))))))))))

(provide 'calligrus-tex-test)
;;; calligrus-tex-test.el ends here
