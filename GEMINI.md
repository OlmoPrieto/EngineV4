# GEMINI.md

## 1. Project profile

Replace the tokens in this section for each project. Keep the remaining instructions unchanged unless you explicitly want to revise the rules.

- **Language(s):** `[PROJECT_LANGUAGES]`
- **Project type:** `[PROJECT_TYPE]`
- **Project purpose:** `[PROJECT_PURPOSE]`
- **Target platforms:** `[TARGET_PLATFORMS]`
- **Technology stack / main dependencies:** `[TECH_STACK_AND_DEPENDENCIES]`
- **Architecture / relevant technical context:** `[ARCHITECTURE_AND_TECHNICAL_CONTEXT]`

Preserve the existing architecture and coding style unless there is a specific reason to change them.

---

## 2. General rules

- Inspect the existing code before making changes.
- Reuse existing functionality when appropriate.
- Do not introduce unnecessary abstractions.
- Do not perform unrelated refactors.
- Keep changes focused on the requested task.
- Preserve existing behaviour unless the task explicitly requires changing it.
- Do not delete or rewrite existing systems without a clear reason.
- Prefer simple, explicit solutions over unnecessarily complex designs.
- Use C++20.
- Prefer writing code comments in English.

If a task is ambiguous and the ambiguity could significantly affect the architecture or public API, ask before making a major decision.

---

## 3. C++ coding style

Follow the conventions below. If an established convention in the existing code differs, follow the existing project convention. Do not force Hungarian-style prefixes where they reduce readability or conflict with an established convention.

### 3.1. Naming

**Member variables**
- Prefix member variables with `m_`, even in structs.

```cpp
class CExample
{
public:
  void Update();

private:
  int m_iValue;
};
```

**Functions**
- Use UpperCamelCase.

```cpp
void Function();
```

**Classes**
- Prefix class names with `C`, followed by UpperCamelCase.

```cpp
class CExample
{
};
```

**Variables**
- Where practical, prefix variable names with a single lowercase letter representing their type.

```cpp
int iCount;
float fAlpha;
bool bEnabled;
char cCharacter;
double dValue;
std::vector<int> vctVector;
std::unordered_map<char, int> dctHash;
```

**Pointers**
- Use the `p` prefix where practical.

```cpp
CWidget* pWidget = nullptr;
```

**Function pointers**
- Use the `m_pfnc` prefix for function-pointer member variables, following this pattern.

```cpp
void (CClass::*m_pfncFunction)(void);
```

**Arrays**
- Where practical, prefix array names with `a` followed by the element type prefix.

```cpp
CVector2D av2Points[10];
int aiValues[10];
float afWeights[10];
```

### 3.2. Types

- Prefer fixed-width integer types when the integer size matters.

```cpp
uint32_t
int32_t
uint16_t
uint8_t
```

### 3.3. Formatting

- Use 2 spaces for indentation.
- Put opening braces on the following line.
- Keep formatting consistent with the surrounding code.

### 3.4. C++ design preferences

Prefer:
- Explicit ownership.
- Predictable lifetimes.
- Simple data structures.
- Minimal dynamic allocation.
- Cache-friendly layouts where relevant.
- Composition over unnecessary inheritance.
- Explicit dependencies.
- Deterministic behaviour.

Also:
- Avoid introducing virtual functions unless they provide a clear benefit.
- Avoid exceptions unless the existing project already relies on them.
- Do not introduce third-party libraries unless explicitly requested.

---

## 4. Build

When a build is required for verification:
- Always invoke the silent build/test wrapper instead of raw `cmake --build` / `ctest`:
  `python scripts/build_and_test.py -p debug --target <Target>`
- The wrapper resolves `/Applications/CMake.app/Contents/bin/cmake` (and `ctest`) automatically on macOS if `cmake` is not in `PATH`; do not compile tests manually with `clang++`.
- Do not pass `--configure` (or run `cmake --preset debug`) unless `build/debug` does not exist yet.
- Prefer building only the affected target (`--target <target>`) during development.

---

## 5. Implementation workflow and scope control

When asked to implement a feature or make a code change, follow this workflow:

1. Read `docs/API_INDEX.md` first and open ONLY the 1–2 relevant module files in `docs/api/.md` (alongside the relevantdocs/arch/.md) to inspect existing public APIs before using grep or opening source files.
2. Check `git status` and inspect the relevant diff before modifying files.
3. Identify the smallest reasonable set of files that need to be changed. Do not open `.cpp` files outside the assigned module unless a compiler error or failing test trace points directly to them.
4. Implement the requested change, reusing existing functionality where appropriate.
5. Build and run relevant tests via `scripts/build_and_test.py`.
6. Inspect compiler warnings and errors from the wrapper output first (read `.agent_logs/*.log` selectively only if the root error was truncated).
7. Fix errors caused by the changes.
8. If any public declaration in a `.h`/`.hpp` file was added, modified, or removed, regenerate `docs/API_INDEX.md` (`python scripts/generate_api_index.py`) and `docs/api/`.
9. Review the resulting Git diff.
10. Update `docs/PLAN.md` (mark the task `[x]`), update `docs/STATE.md`, include the updated `docs/API_INDEX.md` and `docs/api/` if headers changed, and create an atomic commit (`[TASK-ID] Short description`).
    - When marking a task `[x]` in `docs/PLAN.md`, check if it is the last pending task (`[ ]`) in its phase. If the entire phase is now complete:
      - Append `(Completada)` to the phase heading.
      - Compress each task in that phase to a single summary line (keep the task ID and a brief summary; remove detailed descriptions, *DoD* clauses, and sub-bullets, collapsing subtasks like `F2-03a/b/c` into `F2-03 (a/b/c)`).
      - Include this `docs/PLAN.md` compaction in the same atomic commit for that final task.
11. Report what changed and any remaining concerns.

Do not modify unrelated files simply because improvements are possible.

Do not explore the entire repository unnecessarily. Start with `docs/API_INDEX.md`, the relevant `docs/api/<module>.md`, and the files strictly relevant to the task. If broader investigation is required, expand the scope progressively.

---

## 6. Verification

Verify changes whenever practical using `scripts/build_and_test.py` (do NOT invoke `cmake --build` or `ctest` directly):

- During implementation (`cpp_dev`), build and run ONLY the target and tests relevant to the current task:
  `python scripts/build_and_test.py -p debug --target <TestTarget> -t "<TaskOrModulePattern>"`
- If the task has `[asan]` in `docs/PLAN.md` (or touches manual memory/concurrency), run `debug-asan` ONLY for the affected target and pattern:
  `python scripts/build_and_test.py -p debug --with-asan --target <TestTarget> -t "<TaskOrModulePattern>"`
- During final verification (`qa_agent`), run the full `debug` suite:
  `python scripts/build_and_test.py -p debug --all-tests`
  (add `--with-asan` on `--all-tests` only at phase-closing milestones; for mid-phase `[asan]` tasks, keep `debug-asan` scoped to `--target <TestTarget> -t "<TaskOrModulePattern>"`).
- Diagnose failures from the wrapper's stdout summary first; inspect `.agent_logs/build_<preset>.log` or `.agent_logs/test_<preset>.log` in partial line ranges only if details were truncated.
- Fix errors caused by the changes and inspect the Git diff.

If verification cannot be performed, explicitly state why.

Do not claim that something works if it has not been verified.

---

## 7. Communication and decision-making

- Before making substantial architectural changes, briefly explain the proposed approach.
- For small, straightforward changes, proceed directly.
- When encountering an unexpected problem:
  1. Investigate it.
  2. Determine whether it is directly related to the task.
  3. Fix it if the fix is small and clearly correct.
  4. Otherwise, stop and explain the issue.
- Do not silently expand the scope of the task.
- If a task is ambiguous and the ambiguity could significantly affect the architecture or public API, ask before making a major decision.

When a task is complete, provide a concise summary containing:
- Files changed.
- Functionality implemented.
- Tests/build performed.
- Known limitations or concerns.

---

## 8. Context management

- Keep tasks focused.
- Treat `docs/API_INDEX.md` (+ `docs/api/`) and `docs/ARCHITECTURE.md` as the primary lookup entry points instead of scanning the codebase.
- When the current conversation becomes large or the context window is significantly consumed, prefer starting a new session rather than continuing indefinitely.
- Treat the repository and its documentation as the source of truth, not the conversation history.

---

## 9. Existing user changes

- User changes may already exist in the working tree.
- Always inspect `git status` and the relevant diff before modifying files.
- Never revert or overwrite changes simply because they were not created by the current Gemini CLI session.

---

## 10. Subagent orchestration

- Before starting a task from `docs/PLAN.md`, check its architecture tag:
  - `[direct]`: Do NOT invoke `architect.md` or `architect_deep.md`. Go directly to `cpp_dev.md` and then `qa_agent.md`.
  - `[arch: std]`: Invoke `architect.md` first to design the `.h` files and update `docs/arch/<phase>.md`, then `cpp_dev.md`, and finally `qa_agent.md`.
  - `[arch: deep]`: Invoke `architect_deep.md` first (single turn, only `.h` files and the matching `docs/arch/<phase>.md`), then `cpp_dev.md`, and finally `qa_agent.md`.
- When a task requires a specific role, read the corresponding `.md` file in `.agents/agents/` (`architect.md`, `architect_deep.md`, `cpp_dev.md`, `qa_agent.md`, `asset_agent.md`), register it with `define_subagent`, and launch it with `invoke_subagent` explicitly passing the `Model` value specified in that file's `model:` field.
- For trivial or single-line changes, resolve them directly in the main session without spawning subagents.
- Always prioritize token quota efficiency: avoid launching redundant subagents or passing excessive context.
- If the exact model specified in the `.md` file fails or is unavailable, fall back to `inherit` and notify the user.
- When invoking `qa_agent.md`, pass the task ID, the exact `--target` / `-t` filter (only if `[asan]` applies), and the list of files to commit. Never instruct `qa_agent` to run sanitizers on unrelated legacy tests.
- Modular architecture docs: `docs/ARCHITECTURE.md` is a lightweight index only; never append full module specs to it. Read `docs/ARCHITECTURE.md` first and open ONLY the 1–2 files in `docs/arch/` strictly relevant to the current task. Write new architectural decisions into the matching `docs/arch/<phase>.md` (and add a 1-line row to `docs/ARCHITECTURE.md` only when creating a new phase file).
- Phase-level batch architecture: when starting a new phase, prefer a single upfront architecture pass (`architect_deep.md` / `architect.md`) to lock all `.h` contracts and `docs/arch/<phase>.md` for the phase before launching parallel implementation subtasks.
- Parallel `git worktree` isolation: when running multiple subtasks concurrently in separate worktrees, each agent may only create/edit files inside its assigned module directory. Shared files (`CMakeLists.txt` root, central system/asset registries, `docs/PLAN.md`, `docs/STATE.md`, `docs/API_INDEX.md`, and `docs/api/`) are updated only on the integration branch when merging the wave.
- Quota-aware routing: reserve high-tier models strictly for `[arch: deep]` / `[arch: std]`, RHI/GPU barriers, and memory/concurrency debugging; keep mechanical `[direct]` work (headless test boilerplate, flat struct serializers, repetitive bindings) on fast/lower-cost models.