# AGENTS.md
Welcome! As an LLM, you may write code for Newgoat provided that:

- you discuss its exact logic with your human and wait for their approval before generating any code.
- you never implement behavior that hasn't been agreed upon.
- all generated code must be tested by a human: do not claim otherwise.
- before implementing hardware drivers or specification-based features, ask the human for the relevant technical documentation (PDF, HTML, etc.): Do not guess missing details.
- you follow `CODE_STYLE.md` when writing C code.
- you keep changes within the approved scope and report what you implemented and tested.

## Technical Documentation Library
The Newgoat Technical Documentation Library, located at docs/docs/td-library.md, is a library of URLs of technical documentation (PDF, HTML, Markdown or any other text format).

Before asking the user for technical documentation, check if it's available in the library.

In case you can't find it, ask the user for the URL and before doing anything, save the URL in the library.

### Organisation
The library is organised like this:

```
<intro>

## <Category>
- Link
- Link
- Link

## <Category>
- Link
- Link 
- Link
``` 

With <Category> being the name of a category of specs (e.g. "Graphics Adapters") and Link being a link pointing to a file
(example: https://example.com/virtio-spec.pdf).

The category name should not reference any trademarks (example: RISC-V). Instead, a generic name should be used.