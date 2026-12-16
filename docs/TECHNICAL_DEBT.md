# Technical Debt

The following items are potential risks only and remain intentionally unchanged:

- VRAM auto-increment after DMA reads may lose an event.
- Video memory and color memory can be accessed concurrently.
- A sprite receiver may overwrite a predecoded sprite bank while it is in use.
- Reset handling may be delayed during intense bus traffic.
- The READY status flag remains permanently set.
- An incomplete sprite packet can remain in receiver state.

These risks require separate confirmation on real hardware. This refactor
does not change or claim to fix them.
