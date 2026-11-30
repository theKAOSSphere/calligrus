# Sequence diagram with activations

```mermaid
sequenceDiagram
    autonumber
    participant E as Emacs
    participant C as Calligrus
    actor U as You
    E->>+C: {"type":"open"}
    loop every keystroke (150 ms)
        E-)C: {"type":"text"}
        C-->>C: re-layout
    end
    alt Ctrl+click
        U->>C: click line 42
        C-->>-E: {"type":"goto","line":42}
    else Esc
        U->>C: leave slides
    end
    Note over E,C: JSON lines on stdio
```
