;;; calligrus-tex-gui-test.el --- GUI image-decoding tests for calligrus-tex.el -*- lexical-binding: t; -*-

;;; Commentary:
;; Real GUI Emacs test suite that verifies librsvg actually decodes every
;; rendered and refitted SVG overlay (catching malformed XML / broken-image
;; placeholders that batch ERT cannot detect).
;;
;; Run from the repository root (opens a brief GUI frame and exits 0/1):
;;   emacs -Q -L editors/emacs -l editors/emacs/test/calligrus-tex-gui-test.el -f calligrus-tex-gui-test-run
;;
;; Optional: set environment variable CALLIGRUS_GUI_TEST_LOG=/path/to/log.txt
;; to also capture the summary on Windows where GUI emacs.exe detaches stdout.

;;; Code:

(require 'cl-lib)
(require 'calligrus-tex)

(defconst calligrus-tex-gui-test--root
  (expand-file-name
   "../../.."
   (file-name-directory (or load-file-name buffer-file-name default-directory)))
  "Calligrus repository root.")

(defun calligrus-tex-gui-test--find-exe ()
  "Locate the built `calligrus-tex' binary in the repository."
  (or (cl-find-if #'file-executable-p
                  (list (expand-file-name "build/Release/calligrus-tex.exe" calligrus-tex-gui-test--root)
                        (expand-file-name "build/calligrus-tex.exe" calligrus-tex-gui-test--root)
                        (expand-file-name "build-linux/calligrus-tex" calligrus-tex-gui-test--root)
                        (expand-file-name "build/calligrus-tex" calligrus-tex-gui-test--root)))
      (error "calligrus-tex binary not found")))

(defun calligrus-tex-gui-test--wait-idle (sess &optional timeout)
  "Wait until SESS has no pending requests (up to TIMEOUT seconds)."
  (let ((deadline (+ (float-time) (or timeout 10.0))))
    (while (and (> (hash-table-count (calligrus-tex--session-pending sess)) 0)
                (< (float-time) deadline))
      (accept-process-output (calligrus-tex--session-proc sess) 0.05)
      (sleep-for 0.01))
    (zerop (hash-table-count (calligrus-tex--session-pending sess)))))

(defun calligrus-tex-gui-test--drain-refit (&optional timeout)
  "Drain all background refit steps in the current buffer."
  (let ((deadline (+ (float-time) (or timeout 5.0))))
    (while (and calligrus-tex--refit-step-timer (< (float-time) deadline))
      (accept-process-output nil 0.02)
      (sleep-for 0.01))
    (null calligrus-tex--refit-step-timer)))

(defun calligrus-tex-gui-test--groups ()
  "Return unique preview groups in buffer order."
  (let ((seen (make-hash-table :test 'eq))
        (res nil))
    (dolist (o (sort (calligrus-tex--overlays-in (point-min) (point-max))
                     (lambda (a b) (< (overlay-start a) (overlay-start b)))))
      (let ((g (overlay-get o 'calligrus-tex-group)))
        (when (and g (not (gethash g seen)))
          (puthash g t seen)
          (push g res))))
    (nreverse res)))

(defun calligrus-tex-gui-test--check-images (label &optional check-fit)
  "Assert every overlay in the current buffer decodes via librsvg with real size.
When CHECK-FIT is non-nil, also assert every text-env preview fits within
`calligrus-tex--window-available-width-px'."
  (redisplay t)
  (let ((avail-w (calligrus-tex--window-available-width-px (current-buffer)))
        (groups (calligrus-tex-gui-test--groups)))
    (unless groups
      (error "%s: no preview overlays found" label))
    (dolist (g groups)
      (let* ((ovs (plist-get g :overlays))
             (text-env (plist-get g :text-env))
             (svg (plist-get g :svg)))
        (unless ovs
          (error "%s: group has no overlays" label))
        ;; Verify SVG XML starts cleanly and has no corrupted duplicate attributes.
        (when (string-match-p "datdata-calligrus-cuts" svg)
          (error "%s: corrupted data-calligrus-cuts attribute in SVG" label))
        (dolist (ov ovs)
          (let* ((disp (overlay-get ov 'display))
                 (sliced (and (consp disp) (consp (car disp)) (eq (caar disp) 'slice)))
                 (slice-spec (when sliced (car disp)))
                 (img (if sliced (cadr disp) disp)))
            (unless (and (consp img) (eq (car img) 'image))
              (error "%s: overlay display is not an image spec: %S" label disp))
            ;; Flush cache entry so librsvg actually decodes the SVG data now.
            (image-flush img)
            (let* ((sz (image-size img t))
                   (w (car sz))
                   (h (cdr sz)))
              ;; Emacs's broken-image placeholder is 30x30 (or 0x0 on failure).
              ;; A decoded table/algorithm is always > 60 px wide; maths is > 5x5.
              (unless (and (numberp w) (numberp h) (> w 4) (> h 4))
                (error "%s: image failed to decode (size=%S)" label sz))
              (when text-env
                (unless (and (> w 20) (> h 15))
                  (error "%s: text-env image looks like broken placeholder (size=%S)" label sz))
                ;; Cross-check against SVG aspect ratio (broken placeholder is 1:1 square 30x30).
                (let ((w-ex (calligrus-tex--svg-width-ex svg))
                      (h-ex (calligrus-tex--svg-height-ex svg)))
                  (when (and w-ex h-ex (> h-ex 0.0))
                    (let ((svg-aspect (/ w-ex h-ex))
                          (img-aspect (/ (float w) (float h))))
                      (when (> (abs (- svg-aspect img-aspect)) (* 0.25 (max 1.0 svg-aspect)))
                        (error "%s: decoded image aspect %.2f != SVG aspect %.2f (size=%S, likely broken placeholder)"
                               label img-aspect svg-aspect sz)))))
                (when check-fit
                  (when (> w avail-w)
                    (error "%s: text-env width %d exceeds available width %d" label w avail-w))))
              (when slice-spec
                (let ((sx (nth 1 slice-spec))
                      (sy (nth 2 slice-spec))
                      (sw (nth 3 slice-spec))
                      (sh (nth 4 slice-spec)))
                  (unless (and (>= sx 0) (>= sy 0) (> sw 0) (> sh 0)
                               (<= (+ sy sh) (+ h 1))
                               (<= (+ sx sw) (+ w 1)))
                    (error "%s: slice %S outside decoded image %dx%d" label slice-spec w h)))))))))))

(defun calligrus-tex-gui-test--log (msg)
  "Write MSG to stdout and optionally `CALLIGRUS_GUI_TEST_LOG'."
  (princ (concat msg "\n"))
  (let ((log-file (getenv "CALLIGRUS_GUI_TEST_LOG")))
    (when (and log-file (> (length log-file) 0))
      (write-region (concat msg "\n") nil log-file t 'silent))))

(defun calligrus-tex-gui-test-run ()
  "Run the GUI image-decoding and fit-to-window test suite, then exit."
  (when noninteractive
    (error "calligrus-tex-gui-test-run must be run in GUI Emacs (without --batch)"))
  (let ((log-file (getenv "CALLIGRUS_GUI_TEST_LOG")))
    (when (and log-file (> (length log-file) 0) (file-exists-p log-file))
      (delete-file log-file)))
  (let ((exit-code 0)
        (tmp-dir (make-temp-file "calligrus-gui-test-" t))
        (calligrus-tex-command (list (calligrus-tex-gui-test--find-exe) "--math-preview"))
        (calligrus-tex-preview-fit t)
        (calligrus-tex-preview-fit-max-scale 3.0)
        (calligrus-tex-preview-slice-threshold 0.75))
    (unwind-protect
        (condition-case err
            (let* ((tex-file (expand-file-name "calligrus-gui-fixture.tex" tmp-dir))
                   (buf nil))
              (unless (image-type-available-p 'svg)
                (error "This GUI Emacs build has no SVG image support"))
              ;; Create a made-up IEEEtran two-column fixture with:
              ;; inline math, an overfull table*, a normal column table,
              ;; a tall algorithm2e float, and off-screen tables.
              (with-temp-file tex-file
                (insert "\\documentclass[conference]{IEEEtran}\n"
                        "\\usepackage{booktabs}\n"
                        "\\usepackage[linesnumbered,ruled,vlined]{algorithm2e}\n"
                        "\\begin{document}\n"
                        "Inline maths $x_1, \\ldots, x_n$ here.\n\n"
                        "\\begin{table*}[htbp]\n\\caption{Overfull wide table}\n"
                        "\\begin{tabular}{cccccccccc}\n\\toprule\n"
                        "ColOne & ColTwo & ColThree & ColFour & ColFive & "
                        "ColSix & ColSeven & ColEight & ColNine & ColTen \\\\\n"
                        "\\midrule\n"
                        "1234.56 & 2345.67 & 3456.78 & 4567.89 & 5678.90 & "
                        "6789.01 & 7890.12 & 8901.23 & 9012.34 & 0123.45 \\\\\n"
                        "\\bottomrule\n\\end{tabular}\n\\end{table*}\n\n"
                        "\\begin{table}[htbp]\n\\caption{Column table}\n"
                        "\\begin{tabular}{@{}ll@{}}\\toprule\n"
                        "Method & Score \\\\\\midrule\n"
                        "Alpha & 0.91 \\\\\nBeta & 0.94 \\\\\\bottomrule\n"
                        "\\end{tabular}\n\\end{table}\n\n"
                        "\\begin{algorithm}[htbp]\n\\caption{Generic filter}\n"
                        "\\KwIn{sequence $x_1, \\ldots, x_n$}\n"
                        "\\KwOut{filtered $y_1, \\ldots, y_n$}\n"
                        "\\For{$i \\leftarrow 1$ \\KwTo $n$}{\n"
                        "  \\If{$x_i > 0$}{$y_i \\leftarrow x_i$\\;}\n"
                        "  \\Else{$y_i \\leftarrow 0$\\;}\n"
                        "}\n"
                        "\\Return{$y$}\\;\n"
                        "\\end{algorithm}\n\n")
                (dotimes (_ 120) (insert "Filler line to push later tables off-screen.\n"))
                (insert "\\begin{table}[htbp]\n\\caption{Off-screen table A}\n"
                        "\\begin{tabular}{ll}Foo & Bar\\\\\\end{tabular}\n\\end{table}\n\n")
                (dotimes (_ 80) (insert "More filler lines.\n"))
                (insert "\\begin{table}[htbp]\n\\caption{Off-screen table B}\n"
                        "\\begin{tabular}{ll}Baz & Qux\\\\\\end{tabular}\n\\end{table}\n"
                        "\\end{document}\n"))
              (setq buf (find-file-noselect tex-file))
              (switch-to-buffer buf)
              (set-frame-width (selected-frame) 100)
              (set-frame-height (selected-frame) 35)
              (redisplay t)
              (latex-mode)
              (calligrus-tex-preview-mode 1)

              ;; 1. Initial document preview.
              (calligrus-tex-preview-document)
              (let ((sess (calligrus-tex--get-session buf)))
                (unless (calligrus-tex-gui-test--wait-idle sess)
                  (error "Timed out waiting for initial preview"))
                (calligrus-tex-gui-test--check-images "initial-preview" t)
                (calligrus-tex-gui-test--log "PASS 1/6 initial-preview (all SVGs decoded & fitted)")

                (let ((req-cnt0 (calligrus-tex--session-request-count sess)))
                  ;; 2. Resize wider, then narrower, then wider again.
                  (dolist (cols '(130 85 115))
                    (set-frame-width (selected-frame) cols)
                    (redisplay t)
                    (calligrus-tex--refit-all-previews buf)
                    (unless (calligrus-tex-gui-test--drain-refit)
                      (error "Timed out draining refit at %d cols" cols))
                    (calligrus-tex-gui-test--check-images (format "resize-%d" cols) t)
                    (let ((f (calligrus-tex--fit-factor sess buf)))
                      (dolist (g (calligrus-tex-gui-test--groups))
                        (when (plist-get g :text-env)
                          (when (> (abs (- (plist-get g :req-sc) f)) 0.002)
                            (error "resize-%d: preview req-sc %.3f != shared %.3f"
                                   cols (plist-get g :req-sc) f))))))
                  (unless (= (calligrus-tex--session-request-count sess) req-cnt0)
                    (error "Session request count incremented during refit!"))
                  (calligrus-tex-gui-test--log "PASS 2/6 multi-resize (all visible+offscreen decoded, fitted, counters preserved)")

                  ;; 3. Mid-pass cancellation on a second resize.
                  (goto-char (point-min))
                  (redisplay t)
                  (set-frame-width (selected-frame) 140)
                  (redisplay t)
                  (calligrus-tex--refit-all-previews buf)
                  (let ((gen1 calligrus-tex--refit-gen))
                    (set-frame-width (selected-frame) 95)
                    (redisplay t)
                    (calligrus-tex--on-window-size-change (selected-frame))
                    (unless (> calligrus-tex--refit-gen gen1)
                      (error "Second resize did not cancel old refit pass"))
                    (when calligrus-tex--resize-timer
                      (cancel-timer calligrus-tex--resize-timer)
                      (setq calligrus-tex--resize-timer nil))
                    (calligrus-tex--refit-all-previews buf calligrus-tex--refit-gen)
                    (unless (calligrus-tex-gui-test--drain-refit)
                      (error "Timed out draining second refit pass"))
                    (calligrus-tex-gui-test--check-images "mid-pass-cancel" t))
                  (calligrus-tex-gui-test--log "PASS 3/6 mid-pass-cancel (cancelled cleanly & decoded)")

                  ;; 4. Toggle display-line-numbers on and off.
                  (display-line-numbers-mode 1)
                  (redisplay t)
                  (let ((ln-w (line-number-display-width t)))
                    (unless (> ln-w 0)
                      (error "Expected (line-number-display-width t) > 0 with line numbers on, got %S" ln-w)))
                  (calligrus-tex--refit-all-previews buf)
                  (calligrus-tex-gui-test--drain-refit)
                  (calligrus-tex-gui-test--check-images "line-numbers-on" t)
                  (display-line-numbers-mode -1)
                  (redisplay t)
                  (calligrus-tex--refit-all-previews buf)
                  (calligrus-tex-gui-test--drain-refit)
                  (calligrus-tex-gui-test--check-images "line-numbers-off" t)
                  (calligrus-tex-gui-test--log "PASS 4/6 display-line-numbers on/off (decoded & fitted)")

                  ;; 5. text-scale-adjust zoom-in and reset.
                  (setq-local text-scale-mode-amount 2)
                  (calligrus-tex--on-text-scale-change)
                  (when calligrus-tex--resize-timer
                    (cancel-timer calligrus-tex--resize-timer)
                    (setq calligrus-tex--resize-timer nil))
                  (calligrus-tex-gui-test--check-images "text-scale-zoom-in-immediate" t)
                  (calligrus-tex--refit-all-previews buf)
                  (calligrus-tex-gui-test--drain-refit)
                  (calligrus-tex-gui-test--check-images "text-scale-zoom-in-refit" t)
                  (setq-local text-scale-mode-amount 0)
                  (calligrus-tex--on-text-scale-change)
                  (when calligrus-tex--resize-timer
                    (cancel-timer calligrus-tex--resize-timer)
                    (setq calligrus-tex--resize-timer nil))
                  (calligrus-tex--refit-all-previews buf)
                  (calligrus-tex-gui-test--drain-refit)
                  (calligrus-tex-gui-test--check-images "text-scale-reset" t)
                  (calligrus-tex-gui-test--log "PASS 5/6 text-scale-adjust (decoded & fitted)")

                  ;; 6. Narrow window hitting min-scale (0.5).
                  (cl-letf (((symbol-function 'calligrus-tex--window-body-width-px)
                             (lambda (&optional _b _w) 200)))
                    (calligrus-tex--refit-all-previews buf)
                    (calligrus-tex-gui-test--drain-refit)
                    (calligrus-tex-gui-test--check-images "narrow-min-scale" nil)
                    (dolist (g (calligrus-tex-gui-test--groups))
                      (when (plist-get g :text-env)
                        (unless (= (plist-get g :req-sc) calligrus-tex--fit-min-scale)
                          (error "narrow-min-scale: expected req-sc 0.5, got %S" (plist-get g :req-sc))))))
                  (calligrus-tex-gui-test--log "PASS 6/6 narrow-window min-scale (decoded cleanly at 0.5)"))))
          (error
           (setq exit-code 1)
           (calligrus-tex-gui-test--log (format "FAIL: %S" err))))
      ;; Cleanup: kill all calligrus-tex sessions and temp dir.
      (maphash (lambda (_k sess)
                 (ignore-errors (calligrus-tex--kill-session sess)))
               calligrus-tex--sessions)
      (clrhash calligrus-tex--sessions)
      (sleep-for 0.1)
      (ignore-errors (delete-directory tmp-dir t)))
    (calligrus-tex-gui-test--log (if (zerop exit-code) "ALL GUI TESTS PASSED" "GUI TESTS FAILED"))
    (kill-emacs exit-code)))

(provide 'calligrus-tex-gui-test)
;;; calligrus-tex-gui-test.el ends here
