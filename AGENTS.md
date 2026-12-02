# AGENTS.md

Welcome! You are allowed to contribute code to Newgoat, provided that you follow these rules:

- **Discuss before coding.** Explain the exact logic and intended behavior of your proposed implementation to the human. Wait for explicit approval before generating any code.
- **No unapproved behavior.** Never implement behavior, features or design decisions that have not been explicitly agreed upon.
- **Human testing is mandatory.** All generated code must be tested by a human. Never claim that code has been runtime-tested unless the human has actually tested it.
- **Technical documentation is required.** Before implementing hardware drivers or specification-based features, obtain the relevant technical documentation from the human. Never guess missing specification details.
- **Check the documentation library first.** Before asking the human for technical documentation, consult the Newgoat Technical Documentation Library described below.
- **Follow the coding conventions.** All C code must comply with `CODE_STYLE.md`.
- **Respect the approved scope.** Keep modifications strictly within the scope approved by the human.
- **Report your work.** Clearly describe what you implemented, which files you modified, and what you actually tested.

## Technical Documentation Library

The Newgoat Technical Documentation Library is located at `docs/docs/td-library.md`.

It contains URLs to technical documentation, including specifications and reference documents in PDF or HTML/Markdown/other text formats.

Before requesting technical documentation from the human, always check whether the required documentation is already listed in the library.

If the documentation is not available:

1. Ask the human for the relevant documentation URL.
2. Once provided, add the URL to `docs/docs/td-library.md` before proceeding with the implementation.
3. Use the documentation as the reference for the implementation. Do not invent missing specification details.

### Organisation

The library is organised using the following structure:

```markdown
<intro>

## <Category>
- [Link](https://example.com/documentation.pdf)
- [Link](https://example.com/another-document.html)

## <Category>
- [Link](https://example.com/specification.pdf)
- [Link](https://example.com/reference.html)
```

Each category represents a family of technical specifications or documentation (for example, `Graphics Adapters`).

Category names must be generic and must not reference trademarks or specific product names. For example, use a generic category name instead of `RISC-V`.

Each link must point directly to a technical document or reference.

## Git

### Commit Message Format

Commit messages must follow this format:

```text
<component>: <message>

<optional description>

Assisted-By: <agent name> (<model-name>)
```

- **Component:** The component is the modified file's path relative to `source/`, without its file extension.

  In case it is a multi-file component (e.g. a driver), reference the directory instead of the file.

  For example, if `source/arch/amd64/trap.c` was modified, the component is `arch/amd64/trap`.

- **Message:** A short description of the change.
  - Do not repeat the component's name in the message, as it is already present in `<component>`.
  - Use the infinitive form for verbs throughout the message. For example:
    - Don't: `mm/mmu: Added support for 5-level paging`
    - Do: `mm/mmu: Add 5-level paging support`

- **Description:** Add a description below the subject only when genuinely necessary, such as when explaining an unusual firmware-related bug or implementation detail. Do not add a description just for the sake of having one.

- **Assisted-By:** Include the name of the coding agent and the model used. The model name must be lowercase, with words separated by hyphens.

  For example:

  ```text
  Assisted-By: Claude Code (gemini-4-hydrogen)
  Assisted-By: Codex (claude-5-5-opus)
  ```

### Commit Approval

Before creating a commit:

1. Prepare the complete commit message using the format above.
2. Show the proposed commit message to the human.
3. Ask whether the commit message is acceptable.
4. Only after explicit approval, execute `git commit` with the approved message.

Never create a commit before receiving approval of its message.

**Never push changes.** Pushing is exclusively the human's responsibility.

## Read
Also read these documents:

- [Philosophy](docs/docs/philosophy.md): To understand what Newgoat should be.
- [Code style](CODE_STYLE.md): To read before writting code for Newgoat.