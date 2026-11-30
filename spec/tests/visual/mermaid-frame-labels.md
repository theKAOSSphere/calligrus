# Long sequence frame labels

```mermaid
sequenceDiagram
    participant Client
    participant Server
    Client->>Server: Request payload before frame
    alt some very long first section condition text that wraps across multiple lines
        Client->>Server: Inside alt before loop
        loop another long nested loop condition that wraps
            Server->>Client: Chunk inside nested loop
        end
    else another very long else condition text that wraps too
        Server-->>Client: Fallback response
    end
```
