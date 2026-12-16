# 0116 — Saved baseline, close prompts, and User Library

- Status: accepted (1 November 2026)
- Extends: ADR 0112 (folder project bundles)

## Context

PhreeDaw previously relied on frequent autosaving to disk. However, when closing the window or navigating between projects via File → New or File → Open, there was no saved baseline check, risking lost or unintentional state overwrites. Furthermore, user samples and drum kits lacked a dedicated standard system folder, and bundling 520 factory sample WAVs inside the application repository inflated repo size.

## Decision

- **Saved Baseline and Dirty State Tracking**:
  - The session maintains a saved baseline state.
  - Model modifications mark the project dirty relative to the saved baseline.
  - Executing **Save**, **Save As**, or **Collect All and Save** writes the project bundle and establishes a new saved baseline.
- **Close and Project Transition Prompts**:
  - When closing the application window, opening an existing project (**Open**), or starting a new project (**New**), if unsaved changes exist relative to the saved baseline, the user is presented with a standard confirmation dialog:
    ```
    Save  |  Don't Save  |  Cancel
    ```
  - **Save**: Saves the current project bundle (prompting for location via Save As if untitled) and proceeds with the requested transition.
  - **Don't Save**: Discards changes made since the last baseline and proceeds.
  - **Cancel**: Aborts the operation entirely, remaining in the current project.
- **User Library**:
  - A standardized User Library folder is created at:
    `Documents\PhreeDaw\User Library\`
  - Provisions `Samples` and `Kits` subdirectories for user-managed content.
  - Exposed in the browser panel under a dedicated **USER LIBRARY** section with **Open folder** and **Refresh** actions.
- **Factory Samples Distribution**:
  - The factory sample pack leaves the source code repository.
  - Shipped as an external, separate CC0 download extracted by users into:
    `Documents\PhreeDaw\User Library\Factory Samples\`
  - Browser and project media lookup recognize this location automatically.

## Consequences

- Prevents accidental loss of work on close or project switch.
- Repository remains lightweight and code-focused without shipping binary audio libraries in Git.
- User content and factory libraries have a predictable, standard home across machines.
