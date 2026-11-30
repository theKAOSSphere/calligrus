# Async and cross messages

```mermaid
sequenceDiagram
    autonumber
    participant E as Emacs
    participant C as Calligrus
    participant S as Server
    E-)C: {"type":"open"}
    loop every keystroke (150 ms), a label long enough to reach past the tag
        C-)C: re-layout
    end
    loop every keystroke (150 ms)
        E--)C: {"type":"text"}
    end
    alt Ctrl+click on a link to another document section
        E-xC: cross, no reply
    else Esc
        E--xC: dashed cross
    end
    E-)+S: async, activates S
    S--)-E: async reply, closes S
```
