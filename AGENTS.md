# Agent Guide for Telegram Desktop

Repository-wide instructions for coding agents. Codex reads only the first
32 KiB of this file, so keep it under 30 KiB: state each rule once, and put a
situational procedure in `.agents/shared/` behind a pointer that names its
trigger.

## AI Tasks

"Task" always means one work record in the sibling `ai-tdesktop` repository,
never a `TODO` comment, a checklist item or a unit of work invented in the
conversation. "The tasks", "the queue", "the board", "what's most pressing"
and a bare task slug all refer to that queue.

- The queue is `../ai-tdesktop`, one record per `tasks/YYYY/MM/DD/<slug>/`.
  That dated path, such as `2026/07/18/fix-community-forward`, is the task id
  and the only durable link between a source commit and its task. Linked slot
  worktrees live in `../ai-tdesktop-worktrees`. Read
  `../ai-tdesktop/AGENTS.md` before doing anything inside that repository.
- A record holds `task.md` (one `# ` title line, then one self-contained
  paragraph that is the task's description wherever it is summarized) and
  `state.yaml` (`status`, `type`, `depends_on`, `claimed_by`, dates). Open
  statuses are `todo`, `in-progress`, `blocked` and `split-required`;
  `approved` is completed history; `split.yaml` / `superseded.yaml` mark
  retired records.
- Browse by reading those files, not with `python3 ai.py`, a full-screen
  browser for the user's own terminal that refuses to run in a pipe. A
  compact open listing:

```bash
cd ../ai-tdesktop && for state in tasks/*/*/*/*/state.yaml; do
  status=$(sed -n 's/^status: //p' "$state")
  case "$status" in todo|in-progress|blocked|split-required)
    dir=$(dirname "$state")
    printf '%-14s %-70s %s\n' "$status" "${dir#tasks/}" \
      "$(sed -n '1s/^# //p' "$dir/task.md")";;
  esac
done | sort
```

- When ranking open work by urgency, use `in-progress`, then `blocked`, then
  `split-required`, then ready `todo` (no `claimed_by`, and every `depends_on`
  already `approved`), then `todo` still waiting on a dependency. Say who owns
  claimed work. This checkout's tag is the `Telegram/build/ai-machine-tag` value
  plus the checkout folder name, such as `macbook-tdesktop`, and work claimed by
  another checkout is never taken over without an explicit human reassignment.
- Browsing is read-only. Listing, summarizing, comparing, or recommending tasks
  never edits `state.yaml`, publishes a lifecycle commit, or starts
  implementation, no matter how small the task looks.
- Acting on an existing queue task goes through the workflow skills instead of
  by hand: `perform-task <slug or full id>` starts or resumes and performs
  exactly one known task, and `continue <batch specification>` runs the batch
  of tasks the specification selects. Source commits owned by a task use the
  three-line form described under `## Commits`.
- A request the user makes in conversation is ordinary work: do it directly in
  this checkout. Do not write it to the ignored `../ai-tdesktop/inbox/inbox.md`,
  and do not run `process-inbox` or `continue` over it, unless the user asks for
  that. The queue's planning, review and evidence campaign costs hours, so
  spending it on a request the user expected you to just do is a real error, not
  thoroughness.
- You may *offer* the queue when the work genuinely earns it: a large or
  ambiguous change, one whose correctness needs a substantial review campaign, or one
  that is safety-, security- or data-safety-critical. Make the offer in one
  line, say why, and route it only after the user approves. Absent approval,
  implement it directly and say what you skipped.
- Never guess between similarly named tasks. Report the matching full ids and
  let the user choose.

## Working from Codex on Windows + WSL

This checkout may be opened in Codex Desktop through the Windows UNC path `\\wsl.localhost\{distro}\home\{user}\Telegram\tdesktop`, while the real Linux path is `/home/{user}/Telegram/tdesktop`. Treat it as a WSL/Linux checkout first, not as a native Windows checkout.

- Prefer running repository-aware commands through WSL:

```powershell
wsl.exe -d {distro} --cd /home/{user}/Telegram/tdesktop -- <command>
```

- PowerShell can read and write files through the UNC path, but native Windows tools may see different ownership, path, executable, or line-ending behavior than Linux tools.
- Git from PowerShell over `\\wsl.localhost\...` can fail with `detected dubious ownership`. Use WSL Git instead. Do not change global Git `safe.directory` settings unless the user explicitly asks for that.
- Keep path styles matched to the shell. Use `/home/{user}/Telegram/tdesktop/...` with WSL commands, and quoted `\\wsl.localhost\{distro}\home\{user}\Telegram\tdesktop\...` paths with native Windows commands. Avoid passing UNC paths to Linux tools or Linux paths to native Windows tools unless the tool explicitly supports them.
- If a command behaves strangely from the PowerShell UNC working directory, retry the same command through `wsl.exe -d {distro} --cd /home/{user}/Telegram/tdesktop -- ...` before concluding the repository or command is broken.
- Recursive searches and repo inspection are usually faster and more faithful through WSL, for example `wsl.exe -d {distro} --cd /home/{user}/Telegram/tdesktop -- rg ...`.
- Existing build outputs may be Linux binaries, for example `out/Debug/Telegram` as an ELF executable, not `Telegram.exe`. Verify the build tree before assuming which platform produced it.
- Be careful with text file line endings. In a WSL/Linux checkout, files should remain LF-only unless the file already uses another convention. CRLF finishing applies only to native, non-WSL Windows runs/checkouts. Do not let PowerShell or Windows tools silently rewrite WSL files to CRLF. If a file becomes mixed, normalize it back to the convention appropriate for the current checkout, without adding a UTF-8 BOM.
- When using the local `perform-task` skill from this WSL checkout, keep external AI task artifacts and edited project text files LF-only. Treat its Windows text-normalization phase as not applicable to WSL, except to record that line endings were checked and kept LF/no-BOM. Run CRLF normalization only in a native, non-WSL Windows checkout.

## Build System Structure

The build system expects this directory layout:

```text
L:\Telegram\                    # BuildPath
L:\Telegram\tdesktop\           # Repository (you work here)
L:\Telegram\Libraries\          # 32-bit dependencies (Linux/macOS)
L:\Telegram\win64\Libraries\    # 64-bit dependencies (Windows)
L:\Telegram\ThirdParty\         # Build tools (NuGet, Python, etc.)
```

Dependencies are located relative to the repository: `../Libraries`, `../win64/Libraries`, or `../ThirdParty`.

## Dependency backports

For explicitly requested dependency updates and backports, use the dependency
repositories' `master` branches directly. Do not create `codex/*` or other topic
branches in `Libraries/patches`, `Libraries/tg_owt`, or `Libraries/tg_angle`.
The scheduled dependency monitor remains advisory and does not implement fixes.

- Before editing each dependency repository, inspect its working tree and
  current branch, fetch `origin`, and verify that the checkout is on `master`,
  tracks `origin/master`, and is synchronized with the fetched remote branch.
  Switch to `master` when necessary and fast-forward it when possible. Review
  divergence before integrating it; preserve unrelated edits, untracked library
  checkouts and local commits. Do not reset them away or publish unrelated local
  commits implicitly.
- Commit fixes to our copied dependencies, including WebRTC and ANGLE, directly
  in `tg_owt` and `tg_angle`. For external dependencies such as Qt and FFmpeg,
  commit patch files to `Libraries/patches` and apply them consistently through
  the applicable prepare, Docker and Snap recipes. Keep intentional differences
  between platform versions and do not add patch copies inside tdesktop.
- Keep each independent fix in a separate commit and retain its upstream
  provenance. Review applicability, prerequisites and patch interactions before
  committing. Compare the fully patched source with the upstream maintenance
  branch, including callers and ownership on each affected backend, as described
  in `.agents/skills/dependency-watch/references/release-trust.md`. Respect the
  requested validation scope; do not rebuild dependencies unless the user
  explicitly requests it.
- Push `master` to `origin/master` without force, fetch again and verify that
  every new dependency commit is reachable from the published `origin/master`.
  Only then update the applicable tdesktop revisions to those published SHAs.
  If integration changes a SHA, update every recipe that consumed the old one.
  A commit available only on a local or topic branch is not a finished update.

## Build Configuration

Dependencies sit beside the checkout: `../Libraries` (macOS, Linux, 32-bit
Windows), `../win64/Libraries` (64-bit Windows) and `../ThirdParty` (build
tools); "libraries not found" means the checkout is not beside them. `out/`
is the already configured build tree. `Telegram/build/version` holds the
version.

- **Windows:** Visual Studio 2022. Build from the Native Tools Command Prompt
  matching the target: x64 for `win64`, x86 for `win`, ARM64 for `winarm`.
- **Linux:** set the `QT` environment variable if needed.
- **macOS:** Xcode, with Qt in `../Libraries/local/Qt-*`. To configure a new
  `out/` tree, export `QT` as the version this checkout has
  (`export QT=6.11.1` for `../Libraries/local/Qt-6.11.1`; it names a
  directory, not a constant). To reconfigure an existing tree, do **not**
  export it: run `env -u QT cmake -S . -B out`.
  `cmake/external/qt/package.cmake` forces an exported `QT` into the
  `qt_requested` cache entry, and a value that disagrees with the tree fails
  the regeneration. The project then keeps its old source list: new sources
  are never compiled, which surfaces as undefined-symbol link errors, not a
  configure error, and new `.style` modules leave the generated `style_*.h`
  includes stale.

### Build Commands

Every configure, build or compile an agent starts in this checkout, of `out/`
or any other tree, runs the build-reservation wait on the line before it:
`python3 .agents/skills/process-inbox/scripts/workspace.py build-wait` (with
`python` where that is the host's Python 3). It returns at once, silently,
when no build reservation is held on this host; otherwise it waits until the
timing leg holding one (`.agents/shared/test-loop.md`) releases it or it
expires, at most 20 minutes, and it always exits 0. Allow for that in a
foreground command's timeout, or run the guarded sequence in the background.

From the repository root:

```bash
python3 .agents/skills/process-inbox/scripts/workspace.py build-wait
cmake --build out --config Debug --target Telegram
```

The result is `out/Debug/Telegram.exe` (`Telegram.app` on macOS). In a native
Windows shell that does not support `cd`, give both lines quoted absolute
paths: `"SOURCE_ROOT\.agents\skills\process-inbox\scripts\workspace.py"` and
`"SOURCE_ROOT\out"`. A WSL/Linux checkout replaces the `cmake` line with the
Linux Docker build `Telegram/build/docker/centos_env/build_debug.sh`, which
produces `out/Debug/Telegram`. On a Windows machine the build reservation is
the native Windows one: `build-wait` in a WSL checkout reaches it through the
`TDESKTOP_WINDOWS_BUILD_WAIT` shim that `.agents/shared/wsl-checkout.md` sets
up, and when that setting is missing or unusable or the shim fails, it prints
a diagnostic and goes on.

**On Linux, build with:**

```bash
source .env && bash ./scripts/build_debug.sh
```

The build requires `API_ID` and `API_HASH`. Before invoking the script, attempt
to inject them with `source .env`; export them directly if `.env` is
unavailable. Do not run this build script in a sandboxed environment.

**Important:** When running cmake from a shell that doesn't support `cd`, use quoted absolute paths:
```bash
cmake --build "l:\Telegram\tx64\out" --config Debug --target Telegram
```

**Never build Release** - it's extremely heavy and not needed for routine changes.

**On macOS, never run an Xcode clean against `out/`**: not `--target clean`,
not `--clean-first` with any target, not `xcodebuild ... clean` and not a
Clean in the Xcode app. Xcode's products folder for `Telegram` is
`out/Debug`, which also holds the portable account folders, and a clean can
delete it whole; ending `** CLEAN FAILED **` (exit 65) does not prove that it
survived. Never mark `out/Debug` deletable with
`xattr -w com.apple.xcode.CreatedByBuildSystem true`, as Xcode's refusal
suggests, and never move, rename or remove any `out/Debug` entry to make a
clean succeed. To force a full recompile, follow "## Procedure" in
`.agents/shared/macos-full-recompile.md` exactly as written, its precondition
and its checks before and after the rebuild included.

## Platform-Specific Requirements

### Windows
- Requires Visual Studio 2022
- Must run from appropriate Native Tools Command Prompt:
  - "x64 Native Tools Command Prompt" for `win64`
  - "x86 Native Tools Command Prompt" for `win`
  - "ARM64 Native Tools Command Prompt" for `winarm`
- Dependencies: `../win64/Libraries` (64-bit) or `../Libraries` (32-bit)

### macOS
- Requires Xcode
- Dependencies: `../Libraries/local/Qt-*`
- First-time configure of a new `out/` tree: set the `QT` environment variable
  to the Qt version this checkout actually has, for example `export QT=6.11.1`
  when `../Libraries/local/Qt-6.11.1` is the installed one. The value names a
  directory, so it is the checkout's version, not a constant.
- Reconfiguring an existing `out/` tree: do **not** export `QT`. Run
  `env -u QT cmake -S . -B out` instead. `cmake/external/qt/package.cmake`
  writes an exported `QT` into the `qt_requested` cache entry with `FORCE`, so
  it overwrites the version the tree was already configured with instead of
  being ignored. A value that disagrees with the configured tree then fails the
  regeneration, and the generated project keeps the source list it was last
  generated with: newly added sources are never compiled — which surfaces later
  as undefined-symbol link errors rather than as a configure error — and newly
  added `.style` modules leave the generated `style_*.h` includes stale.

### Linux
- Build dependencies in `../Libraries`
- Set `QT` environment variable if needed
- Use `source .env && bash ./scripts/build_debug.sh` for builds; run it
  outside the sandbox.

## Key Files

- **`Telegram/build/version`** - Version information
- **`out/`** - Build output directory

## Troubleshooting

### "Libraries not found"
Ensure the repository is in `L:\Telegram\tdesktop`. The build system requires `../win64/Libraries` to exist.

### Build fails with "wrong command prompt"
On Windows, use the correct Visual Studio Native Tools Command Prompt matching your target (x64/x86/ARM64).

### macOS crashes while reading the cached language pack

After an incremental Xcode build that regenerated `lang.strings` outputs, the
app can link a new generated key lookup with stale objects that still use an
older `kKeysCount`. The characteristic failure is:

- the Debug log stops immediately after
  `Lang Info: Loaded cached, keys: ...`;
- stderr and `tdata/working` may be empty;
- a fresh `~/Library/Logs/DiagnosticReports/Telegram-*.ips` shows `SIGABRT`
  from `std::vector<unsigned char>::operator[]`, then
  `Lang::Instance::applyValue()`, `fillFromSerialized()`, and
  `Local::readLangPack()`.

If this exact startup failure repeats twice, stop and report the failure. Do
not launch the app, alter portable data, or perform a clean rebuild as an
automated recovery step.

### Build output locks

Do not terminate a Telegram process or delete locked build output. Report the
exact locked path and ask the user to close the relevant Telegram/debugger
before rebuilding.

### WSL checkout opened from Windows

1. **Always use Debug builds** - Release builds are extremely heavy
2. **Don't build Release configuration** - it is unnecessary for routine changes

## Agent Validation Boundary

Agents must not create, modify, or run test cases, test harnesses, test
overlays, test data, probes, or test-only instrumentation. Agents must not
launch Telegram or any other GUI application, drive an interface, capture
runtime screenshots, or use Computer Use for validation. This applies even
when a queue task, a generated plan, or an existing workflow describes a
local validation path. Use code review, static inspection, and any
non-interactive build explicitly requested by the user; report runtime
behavior as unverified for the user to check.

## Harness documentation

Keep `Telegram/SourceFiles/test/README.md` a short mandatory guide, under
8 KiB, and follow `Telegram/SourceFiles/test/docs/adding-helpers.md` when
adding or changing a harness helper: it says where the index row, the
on-demand reference and the header contract go. Overlay work reads that
guide, the references the task selects and their headers; never require
reading every helper page.

## Text File Format

- In a native Windows checkout, keep project text files with CRLF line
  endings; in a WSL/Linux checkout keep them LF-only, unless a file already
  uses another convention.
- Save source, header, build/config, style and localization files as UTF-8
  without BOM. When rewriting a file for normalization, preserve its content
  otherwise and do not introduce a BOM.

## Commits

- Subject: one concise, plain-language line summarizing the change, ~50-60 characters, matching the style of recent `git log` subjects. This is usually the entire message.
- Decide the `[ai] ` prefix separately for each commit. Use it only when every
  retained change in that commit, and the commit's purpose, are exclusively
  about the AI workflow: skills, prompts, custom commands, or agent
  documentation. Typical qualifying paths include `.agents/`, `.claude/`, `.grok/`,
  `AGENTS.md`, `CLAUDE.md`, and `GROK.md`, but paths alone do not decide the
  prefix. Product-specific code and build-system integration do not qualify
  merely because agents use them for verification. Split mixed workflow and
  product work into separate commits when practical; otherwise the mixed commit
  must not use `[ai] `. Do not count external AI task artifacts. Every other commit must not contain `[ai]`
  anywhere.
- The prefix marks scope, never authorship: an AI-authored product fix takes
  a plain subject, and a workflow-only commit takes the prefix whoever wrote
  it.
- Never create backup branches or tags before a rebase, reorder, squash or
  other history rewrite: the branch reflog keeps the old tip, so report its
  sha as the undo path.

## Local Storage Serialization

App-level `Core::Settings` and session-level `Main::SessionSettings` are
serialized sequentially through `QDataStream`:

- Always append new fields at the **end** of the stream. A field inserted in
  the middle breaks reading data saved by older versions: its read consumes
  bytes that belong to the fields after it.
- Guard the read of each new field with `!stream.atEnd()` and give it a
  meaningful default.
- For simple flags and values prefer the generic KV prefs facility
  (`writePref<Type>` / `readPref<Type>`), which has no ordering problem.

# Development Guidelines

## Keep it simple

**DON'T OVERENGINEER.**
- Do the simplest thing that fully does what was asked, as good and fast as
  possible on the normal path.
- Add no abstraction, option, generality, defensive check or guarantee that
  nothing requires, and reuse what the codebase already has.
- Keep rare cases correct in principle with the simplest handling that heals
  by the next use, retry or restart.
- Go further only to prevent a crash, a logout, irreversible data loss, a
  security failure, wrong data presented as right, or a state that never
  recovers.
- Match the closest shipped feature.

The owner's rule, with examples and how each role applies it, is in
`.agents/shared/keep-it-simple.md`.

## Area maps

`Telegram/SourceFiles/AGENTS.md` is the source atlas: every area of the tree
with its paths and responsibility. A directory may also have its own
`AGENTS.md`: the map of that area's modules, placement rules, invariants and
things to leave alone. Before adding code, read the atlas entry of the area
you touch and the nearest map, and put new code where they say. A change that
needs a different shape amends the map in the same task. How the atlas and
maps are written and how changes are checked against them is in
`.agents/skills/code-health/SKILL.md`.

## Coding Style

Mechanical style and formatting rules (the empty line before a class's
closing brace, operators leading continuation lines, if-with-initializer and
others) are in `REVIEW.md`.

A comment is one line; two or three only when the block opens with `// WHY:`. A commit may add two comment lines plus one such exception, and a trailing comment is a line too; only `} // namespace X` closers and `#endif // X` labels are free. Say why, never what. Hooks enforce it.

Do not remove existing comments to satisfy this rule: keep them unless your
change makes them incorrect or truly obsolete, and move a useful comment with
its code. Inline comments that label positional arguments of generated or
schema-driven APIs (TL/MTP constructors) are useful, because the field names
are not visible in the call.

**Never cite line numbers** in comments, `README.md` files or other
checked-in text, for submodule, Qt and other third-party sources too: they
drift with every edit. Name the function, member, constant or type, and its
file when that helps: `Runner::finish()` in `test_runner.cpp`, not
`test_runner.cpp:NNN`. Quoted log or crash text stays verbatim.

**Never discard a result with a cast:** `static_cast<void>(...)` and
`(void)expr` are banned; instead of silencing `[[nodiscard]]`, fix the
design.

**Prefer `auto`** (or `const auto`, `const auto &`) to explicit types:
`auto title = tr::lng_settings_title(tr::now);`, not `QString title = ...`.

**`QString` literals** are `u"..."_q`, not `QStringLiteral("...")`.

**Trailing return types only when the normal form is too long.** Keep the
normal form while the opening line
`{attributes} {return-type} {class-name::}{function-name(}` fits comfortably,
in roughly 77 characters. Only when it would be too long, or would force the
return type onto its own line, use `auto` and put the arrow and the return
type on the next line. Never write a one-line trailing return type
(`auto ComputeTitle() -> QString;`) or put it after `)` on the same line.
This applies to declarations and definitions alike.

```cpp
// BAD:
not_null<HistoryView::Controls::ComposeAiButton*>
HistoryView::Controls::SetupCaptionAiButton(SetupCaptionAiButtonArgs &&args);

// GOOD:
auto HistoryView::Controls::SetupCaptionAiButton(
		SetupCaptionAiButtonArgs &&args)
-> not_null<HistoryView::Controls::ComposeAiButton*>;
```

**Platforms are Windows, macOS and all-other.** The all-other branch covers
Linux, the BSD variants and more, and is almost always the one you want.
Write it as `#if !defined Q_OS_WIN && !defined Q_OS_MAC` at compile time, or
as `Platform::IsLinux()` at runtime, which despite its name means exactly
that and not Linux alone. Never use `Q_OS_LINUX` in new code: it silently
excludes FreeBSD and the other non-Linux Unix platforms. It is only for the
rare path that is genuinely exactly Linux, as its existing uses in
`core/sandbox.cpp` and `platform/linux/specific_linux.cpp` are; those stay.

CMake `LINUX` is the same all-other branch:
`cmake/validate_special_target.cmake` sets it in the final `else()` after
checking `WIN32` and `APPLE`, so it means `NOT WIN32 AND NOT APPLE`, not
exactly Linux. Write the three-way split as `if (WIN32)` / `elseif (APPLE)` /
`else()`, and never add a fallback branch after `if (LINUX)`: no platforms
remain for it.

**All-other-platform GLib code uses cppgir.** For GLib, GObject and GIO,
prefer the generated C++ bindings under `gi::repository` to the raw `g_*`,
`g_object_*` and `g_io_*` C APIs, and give a D-Bus interface known at build
time typed bindings generated by `generate_dbus` instead of handwritten
`GDBusProxy` calls or stringly typed method and signal names. Read
`.agents/shared/glib-dbus.md` before writing either.

## API Usage

The schemes are [TL](https://core.telegram.org/mtproto/TL) files in
`Telegram/SourceFiles/mtproto/scheme/`: `mtproto.tl` (the MTProto protocol)
and `api.tl` (the Telegram API). Always take method signatures and return
types from `api.tl`. It comes from the in-development scheme endpoint:
refresh it with the `update-scheme` skill, and move the `layerN` branches
onto a new base, and the project branches with them, with the `update-layer`
skill (`.agents/skills/<name>/SKILL.md`).

```cpp
api().request(MTPnamespace_MethodName(
	MTP_flags(flags),
	MTP_inputPeer(peer),
	MTP_string(text),
	MTP_vector<MTPMessageEntity>()
)).done([=](const MTPResponseType &result) {
	result.match([&](const MTPDuser &data) {
		// data.vfirst_name().v
	}, [&](const MTPDuserEmpty &data) {
	});
}).fail([=](const MTP::Error &error) {
}).send();
```

- A result with a single constructor is read through `result.data()`. Instead
  of `.match()` you can check `result.type() == mtpc_user` and then call
  `result.c_user()`, which asserts on a type mismatch.
- To handle flood errors yourself, which is rare, add `.handleFloodErrors()`
  before `.send()` and test `MTP::IsFloodError(error)` in `.fail()`.
- HTTP 406 means "show nothing to the user": silently ignore it in UI. Guard
  toasts with `MTP::IgnoreError(error)`, or use
  `MTP::ShowErrorFallback(show, error)`, which shows `error.type()` as a toast
  unless the error should be ignored (both in `mtproto/mtproto_response.h`).

### API Request Callback Lifetime

`api().request(...)` callbacks are owned by the session, not by whatever
created them: a `.done()` / `.fail()` handler lives as long as the session,
so one that captured a widget, a box, a controller or other shorter-lived
state still runs after that state is gone. A plain `[=]` capture warns about
nothing, which makes this one of the easiest use-after-frees to write here.
Capturing only plain values or session-owned objects is fine; when anything
captured can die before the session does, pick one of three:

1. **Guard the callback with `crl::guard`** when the server must see the
   request and only the local reaction is optional. The request is always
   sent; the handler is skipped once the context is gone:
   `.done(crl::guard(this, [=](const MTPResult &result) { ... }))`. Accepted
   guards: a raw pointer or `not_null` to any `QObject`-derived type
   (widgets, boxes, controllers; passing `this` is the normal case) or to a
   `base::has_weak_ptr` type; `QPointer`, `QWeakPointer`, `QSharedPointer`;
   `base::weak_ptr`, `base::weak_qptr`; `std::weak_ptr`, `std::shared_ptr`;
   and `base::binary_guard`.
2. **Remember the `mtpRequestId` and cancel it** when the result stops being
   relevant and in the destructor: keep what `.send()` returns in
   `_requestId`, reset it with `_requestId = 0;` in the handlers, and cancel
   with `api().request(base::take(_requestId)).cancel();`. A request
   cancelled while still queued, or caught by a connectivity loss, is dropped
   and may never reach the server, so never use this when the call itself has
   to happen.
3. **Own an `MTP::Sender`**: a member `MTP::Sender _api;` initialized as
   `_api(&session->mtp())`, with requests sent as `_api.request(...)`. Its
   destructor cancels everything it sent that is still in flight, under the
   delivery caveat of (2). Use it when a request only matters while its owner
   is alive, and prefer it to (2) unless a single request does not justify
   the member.

## UI Styling

UI styles are defined in `.style` files, each generating a
`styles/style_<name>.h` header whose values are read as `st::name.field`:

```style
using "ui/basic.style";

MyButtonStyle {
	textPadding: margins;
	icon: icon;
	height: pixels;
}
defaultButton: MyButtonStyle {
	textPadding: margins(10px, 15px, 10px, 15px);
	icon: icon{{ "gui/icons/search", iconColor }};
	height: 30px;
}
primaryButton: MyButtonStyle(defaultButton) {
	icon: icon{{ "gui/icons/check", iconColor }};
}
```

- Built-in types: `int`, `bool`, `double`, `pixels` (`10px`), `color` (a name
  from `ui/colors.palette`), `icon`, `margins(left, top, right, bottom)`,
  `size(width, height)`, `point(x, y)`, `align(center)` and
  `font(14px semibold)`.
- A multi-part icon lists its layers bottom-up:
  `icon{ { "gui/icons/background", bgColor }, { "gui/icons/foreground", fgColor } }`.
- Borders are typically separate fields: `border: 1px;` for the width and
  `borderFg: defaultInputFieldBorder;` for the color.
- **Never hardcode sizes in code.** The app supports several interface
  scales: style `px` values are scaled at runtime, raw integers in code are
  not. Define every margin, padding, spacing, size, coordinate or other
  dimension in a `.style` file and use it through `st::`, as in
  `widget->setFixedHeight(st::myWidgetHeight)`, never `setFixedHeight(48)`.
- Animation durations do not go in `.style` files, which is a legacy
  approach: prefer `constexpr auto kName = crl::time(N);` in an anonymous
  namespace of the relevant `.cpp` file.

## Input Method Hints

A field for typed content tells the input method what it is for: call
`setInputMethodHints` right after creating it, with the combination that
`.agents/shared/input-method-hints.md` lists for its content (URL, e-mail,
phone, digits, formatted numbers, Latin identifiers, secrets). Free text
(names, titles, comments, search) gets no hints. Read that file before
choosing a hint it does not list: some, such as `Qt::ImhDate`, do nothing.

## Localization

Strings are defined in `Telegram/Resources/langs/lang.strings`:

```
"lng_settings_title" = "Settings";
"lng_confirm_delete_item" = "Are you sure you want to delete {item_name}?";
"lng_files_selected#one" = "{count} file selected";
"lng_files_selected#other" = "{count} files selected";
```

```cpp
// Immediate QString - tr::now first, then lt_tag_name, value pairs:
auto title = tr::lng_settings_title(tr::now);
auto text = tr::lng_confirm_delete_item(tr::now, lt_item_name, itemName);
auto files = tr::lng_files_selected(tr::now, lt_count, count);

// Reactive rpl::producer<QString> - no tr::now, producers moved in:
auto titleProducer = tr::lng_settings_title();
auto textProducer = tr::lng_confirm_delete_item(
	lt_item_name,
	std::move(itemNameProducer));
auto filesProducer = tr::lng_files_selected(
	lt_count,
	countProducer | tr::to_count());
```

- `{count}` takes an `int` in the immediate form and an
  `rpl::producer<float64>`, made with `| tr::to_count()`, in the reactive one.
- Every plural form, `#one` included, keeps `{count}`: many languages put
  more than 1 into their "one" category (Russian: 21, 31, ...), so a `#one`
  phrase written for exactly 1 is wrong for them. When exactly 1 deserves
  different wording, add a separate non-plural key and pick it in code, so
  every language gets that special case.
- Rich text: the `tr::` helpers work both as the **last argument**, a
  projector that makes the result `TextWithEntities`, and as wrappers of
  individual **placeholder values**. Always prefer them to `Ui::Text::Bold()`,
  `Ui::Text::RichLangValue` and the like; `REVIEW.md` has the full mapping.
  `tr::marked` converts `QString` to `TextWithEntities`; `tr::rich`
  interprets `**bold**` / `__italic__` markup in the string; `tr::bold`,
  `tr::italic` and `tr::underline` wrap text in that formatting; `tr::link`
  wraps it as a clickable link; `tr::url(u"https://..."_q)` returns a
  projection that turns text into a link to that URL, to pass to `rpl::map`
  or directly to a `tr::lng_...` call.

```cpp
auto title = tr::lng_export_progress_title(tr::now, tr::bold);
auto description = tr::lng_some_key(
	tr::now,
	lt_name,
	tr::bold(userName),
	tr::rich);
auto linked = tr::lng_settings_birthday_contacts(
	lt_link,
	tr::lng_settings_birthday_contacts_link(tr::url(link)),
	tr::marked);
```

## RPL (Reactive Programming Library)

An `rpl::producer<Type, Error = rpl::no_error>` is a stream of values over
time, and an `rpl::lifetime` owns subscriptions to it.

```cpp
std::move(counter) | rpl::on_next([=](int value) {
}, lifetime);

// Without the lifetime argument the returned lifetime MUST be stored:
auto subscription = std::move(counter) | rpl::on_next([=](int value) {
});

// rpl::combine - the latest value of each, unpacked into the arguments:
rpl::combine(
	std::move(countProducer),
	std::move(textProducer)
) | rpl::on_next([=](int count, const QString &text) {
}, lifetime);
```

- `rpl::single(value)` emits one value; `rpl::map` and `rpl::filter`
  transform a producer; `rpl::merge(std::move(sourceA), std::move(sourceB))`
  merges producers of the same type.
- Besides `rpl::on_next`, a pipeline starts with
  `rpl::on_error([=](Error &&e) { ... }, lifetime)`,
  `rpl::on_done([=] { ... }, lifetime)` or
  `rpl::on_next_error_done(nextCb, errorCb, doneCb, lifetime)`. Pass each a
  lifetime or store the one it returns.
- Explicitly `std::move` producers into pipelines; use
  `rpl::duplicate(producer)` to use one more than once.
- Combined values are unpacked into lambda arguments by `rpl::map` and
  `rpl::filter` as well as by `rpl::on_next`.

### Per-subscription state

`rpl::on_next` stores the handler by value. Each emission invokes a *copy* of
that stored handler, so a nested emit does not re-enter the running callable.
Writes a `mutable` lambda makes to its own captures land on the copy and are
discarded, so they never become per-subscription state.

```cpp
// BAD - compiles, runs, and grew is just value > 0 every time:
events | rpl::on_next([last = 0](int value) mutable {
	const auto grew = (value > last);
	last = value;
}, lifetime);

// GOOD - state lives beside the handler:
const auto last = lifetime.make_state<int>(0);
events | rpl::on_next([=](int value) {
	const auto grew = (value > *last);
	*last = value;
}, lifetime);
```

Keep per-subscription state in `lifetime.make_state<T>()`, behind a
`shared_ptr`, or on the object that owns the subscription. A `mutable` lambda
that is one-shot (`rpl::take(1)`, a self-destroying subscription, a
`crl::on_main` or `crl::async` callback, a `done` or `error` callback) is not
this trap.
