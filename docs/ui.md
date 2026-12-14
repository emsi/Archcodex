# Initial UI design

Status: rudimentary layout requested by the user; interaction details below are
the design baseline. The [initial implementation](implementation.md) now delivers
the two-pane layout and records which refinements remain open.
Last updated: 2026-12-12.

## 1. Starting layout

Start with a familiar IDE arrangement: a narrow project navigator on the left
and a large terminal workspace on the right. Use ordinary native widgets and a
resizable divider. Keep the first version simple.

The left navigator has horizontal tabs above its content: **All**, **Active**, **Running**, **Unread**, **Opened**, then **Projects**. The first five tabs are views of the same
project/session data. Projects is a manually organized projection described in
[user projects](projects.md). Each view uses a predicate over the same session model.

Top-level rows group configurations by host: **Local** contains local
Codex servers and myCodex containers; each configured SSH host has its own group.
Every level, including hosts, sorts by its newest visible session's recency.
Server/container nodes within them keep backend routing explicit,
with short labels such as `Main` or the container name. Each expands into compact
folders and sessions ordered by recent use. No project creation is needed.
Group labels use discovery-provided host identity; configured SSH aliases are
the fallback until discovery reports the remote hostname. Terminal headers keep
the full server/container/host labels. Manual connection names are preserved.

The directory prefix common to visible sessions on a server is omitted and shown
in that server's details. This is calculated after applying the current view and
unsaved-entry filter, so hidden history cannot leave extra folder levels in Active,
Running or Unread. Counts and aggregate indicators also describe only the visible
sessions. Folder chains without sessions or branching are
collapsed into one label; folders containing sessions stay explicit. With one
working directory, its basename remains as a folder under the server. For example,
with common root `/home/alice`:

```text
Projects                             Terminal workspace
[All] [Active] [Running] [Unread] [Opened]
Search conversations…
Scope: All servers
v alice @ workstation
  v Main
    v git/team
      v alpha
          Refactor parser
      > beta
    > docs/notes
  > ~/.codex-work
> myCodex @ workstation
> myCodex @ remote-host
```

Names use configuration and user/host context, with a launch directory as a
fallback and numeric suffixes for otherwise identical automatic labels. PID,
full endpoint, executable, Codex home and cwd are details, not visible identity.
Manual connection names are preserved. Empty configured servers remain visible
in All, while filtered views show only matching branches.

The terminal owns the main workspace. There is no initial requirement for an
editor, file browser, dashboard, right-hand inspector, terminal splits or
customizable docking. These are not implied by the IDE resemblance.

## 2. Session views

The five global views share one model, one connection per backend and one set of pushed
state updates. Filtering never opens/closes a terminal or resumes/cancels work.
All is the initial view. Each tab retains its own query, scope, selection and
expansion state while the application is open; a displayed terminal takes priority
over remembered row selection. Search never changes the selected tab or disables
tab navigation.

Each of the five global tabs independently offers **Flat view** in View and in navigator
row, blank-area and heading/tab context menus. Tree mode is the default. Flat
mode projects the same eligible records directly into top-level session rows;
collapsed tree branches do not limit membership. All rows sort together by
`max(opened, recency)` descending and then stable session identity descending.
Labels and backend type never determine ordering.

Flat rows show `Location · Configuration/Instance — Session title`; Settings →
Application can enable the `Codex` or `myCodex` type component, initially hidden.
Configuration suffixes remain separate from parent attention counts. Equal row
labels gain working-directory and short-session-ID details; colliding short IDs
use the full ID, and shared IDs add the source identity. Tooltips and accessibility
descriptions retain full location/source/session details. SSH user/port and previous
connection context remain visible when present; otherwise the compact location is
Local or the configured SSH name. Otherwise identical locations receive
stable-order numeric suffixes.

Presentation toggles preserve the query, captured scope, selected session and
terminal focus. They neither start backend searches nor acknowledge unread
updates. Each tab retains its tree expansion/collapse choices while flat, including
across restarts. Auto-collapse stays configured but is disabled in flat mode;
switching back applies the existing tree policy. A presentation change rebuilds
display rows once; incoming batches/status changes update individual flat rows
and affected duplicate labels. Counts use the model's visible-session index, so
search progress does not scan every flat row on each batch.

Flat-view choices and tree navigation are stored under stable `projects/views/`
keys in window.ini. The backend-type preference is `projects/flatShowBackendType`.
Existing installations keep their tree defaults and legacy expansion fallback;
no database migration is needed. The Projects tab reuses the same canonical session records and backend-type
preference, but retains manually ordered explicit members and linked subtrees.
Flat view and auto-collapse are inactive there; see [user projects](projects.md).

| View | Membership |
| --- | --- |
| All | Saved history and visible live sessions, including disconnected cached rows and open terminals. |
| Active | Loaded sessions and open terminal views, including retained client errors and other runtime states. |
| Running | Confirmed active turn with no waiting flags. |
| Unread | Observed updates not yet visited, manually marked sessions, and unresolved blocking input/approval requests. |
| Opened | Every open GUI terminal view, including retained exited/error output; visibility settings do not hide these views. |
| Projects | User-managed collections with direct session bookmarks and linked directory/configuration subtrees; manual order at every level. |

Active includes server runtime presence and terminal views that the user has
opened. A retained exited/error client belongs to Active and Opened, even when the
server still advertises its thread as idle or running. A normal idle session is ready for a new prompt.
An approval is explicitly labelled as such in its status details. All confirmed
waiting states use green dots, including ordinary idle prompts, questions and
approvals. Running stays blue; errors stay red; saved history is neutral and
unknown/disconnected state has a hollow dot. A loaded server error stays in
Active without being misclassified as running or waiting. Unrecognized activity
flags also stay in Active and have an explicit other-activity label.

On disconnect, retain last-known Active membership with a hollow unknown dot.
Unknown rows never appear in Running. Unread retains observed markers and last-known
unresolved requests during a disconnection. See [Unread sessions](unread.md). At reconnect, the
complete loaded inventory reconciles cached rows outside the history page too;
partial/failed inventories do not falsely mark them unloaded. Pushed status and
closed events take priority over older snapshots. `thread/closed` moves a row to
saved history when no terminal is open; it does not delete it. No periodic status request is introduced.

Loaded does not prove that another terminal is attached: the server may retain
an unsubscribed idle thread for its unload grace period. This is the observable
runtime boundary, rather than a guess based on terminal output or process lists.

All and Active remember expanded groups; the first visit inherits the current
expansion state. Running, Unread and Opened expand every branch by default, including
new branches arriving through events. Explicitly collapsed branches are remembered
separately for those views across restarts and are not reopened by
updates or tab changes unless needed to reveal the displayed terminal. Matching
sessions retain selection through recompression
and search return. Switching views does not activate a terminal. The initial sidebar is wider to accommodate the
tab labels; existing saved window geometry remains respected.

Rows update only when their values change, with changed roles sent together.
Changes into running, idle/waiting or other loaded states advance recency using
the event receipt time. Duplicate status notifications, inventory refreshes and
thread-close events do not promote old history. A concurrent older metadata read
cannot roll recency back. Sorting uses the later of this activity timestamp and
the last terminal focus time, including at host level.
Tooltips are escaped plain metadata
rendered beside the navigator, anchored to the hovered row, and remain a stable
snapshot while visible. This prevents metadata bursts from continually replacing
hover text. Fresh status is available when the tooltip is opened again.

Right-click menus use the clicked row, independently of the selected terminal:

| Row | Actions |
| --- | --- |
| Session | Fork, New, Close |
| Directory | New, Expand All |
| Host group or server/container | Expand All |

New uses that backend and exact directory. Fork uses the selected backend's
native `thread/fork`, then opens its returned conversation ID; it does not infer
identity from a title or launch against a default server. The backend first
reads the source's metadata, and myCodex additionally requires execution evidence
for that container. Unsupported/failed forks report an error without a fallback.
Pending forks are not retried automatically after a timeout or disconnection.
Synthetic new-session terminals have no confirmed ID and cannot be forked.
Close releases only that row's open terminal, including retained exit output;
it is disabled for conversations without a terminal view. Expand All expands
the chosen subtree and records that expansion in the current view. Actions that
need a connection are disabled while disconnected and rechecked when invoked.

**Auto-collapse other servers** is a checkable option in the Projects heading,
tab-strip and tree context menus, and in View/the command palette. It defaults to
off, is remembered across restarts, and applies to the five global tabs. When enabled,
switching the displayed terminal collapses other Codex server/myCodex container
rows and reveals the current session. Host groups are never automatically
collapsed, so their server/container rows remain accessible. Routing uses the
server identity, independently of identical titles or directories.

You can temporarily expand another server to browse; it stays expanded through
background updates and tab changes until the next terminal switch. Expand All
still works. If a tab or search excludes the displayed session, automatic collapse
pauses for that view; filters and the selected terminal are not changed. Turning
the option off restores automatically collapsed servers without undoing manual
collapses. Automatic collapses are not saved as manual expansion preferences.
The option uses `projects/autoCollapseOtherServers` in `window.ini`; it requires no
data migration and can receive a shortcut in Settings, with none assigned by default.

## 3. Existing-session discovery

Opening the application automatically discovers the current user's host-visible
Codex servers and connects to their existing sessions. The startup/reconnect
inventory includes loaded threads independently of paginated history. Project
rows arise from session working directories; they disappear when no sessions
remain. Cached sessions still supply groups while disconnected.

The **Discover** action explicitly repeats host socket discovery. Linux inotify
events discover new normal Codex sockets during operation. Neither mechanism
infers session status; that is supplied by app-server events. Discovery does not
start servers, resume conversations, launch terminals or create directories.

Identical working-directory paths on separate servers stay separate. Their root
supplies backend identity, while folder/session rows retain it for exact routing.

**View → Hide unsaved sessions** defaults to on and is persisted in `window.ini`.
Saved means a non-ephemeral session with a rollout path or paginated history in
the server store. A null path alone does not prove absence. Known missing entries
are hidden after a server metadata read; unrelated errors do not mark them missing.
Older cached entries without persistence metadata remain until fresh evidence
arrives. An open terminal overrides this visibility filter so errors remain
reachable. Closing its view removes that exception. Terminal presence and exit
messages are never persisted as live state across application restarts.
Opened always exposes those terminal views, including ones excluded by myCodex's
WORKDIR filter in the other tabs. It opens expanded by default. Closing a view
removes its Opened entry without altering the underlying Codex conversation.

Manual connection configuration remains available for custom endpoints and
restricted discovery environments. It is not required for discoverable local
servers. Previous display-name metadata is retained, but an old empty manual
project no longer creates a standalone row. See [local discovery](discovery.md)
for what host visibility and event coverage mean.

## 4. Project and session rows

Each server/folder row has an expand/collapse control, a name and an aggregate
status indicator. Each session row has its title and its own
status indicator. Full paths, backend details and status descriptions can be
shown in tooltips and accessible text instead of occupying several columns.
The existing explorer ordering is unchanged: a session uses the newer of its
last activation and backend recency, and parent rows use their newest descendant.
Changed loaded-session status can advance backend recency; duplicate statuses
do not. Timestamps use whole seconds, so a transition need not visibly move a row.
Keyboard switchers freeze their own activation-only order during a gesture.

Host groups use this same rule, so Local is not pinned above remote
hosts. Background activity can promote a whole host without changing the active
terminal. Each tab/search computes parent recency from its visible sessions;
closing a terminal can lower its host in Opened, and hidden history cannot promote
that host there. Equal timestamps use stable node IDs, including empty groups,
rather than names or connection type. Whole-second ties and server clock skew
remain limitations of the existing session timestamps.

Explicit terminal activation reveals the selected row after updating recency,
so moving its host does not leave it outside the viewport. Reordering preserves
selection and expansion identities; background promotion does not itself scroll
to the active terminal. The existing event-driven model and metadata format are
unchanged.

Indicators distinguish running, waiting for approval/input, idle, failed and
unknown/disconnected states. Retained client errors stay in Active only. Do not communicate these differences through color
alone. Use accessible names and a supplementary symbol or text where necessary.
Choose actual colors from the desktop theme during visual refinement.

Expanded and collapsed ancestor dots use **error > running > waiting > history/other
> unknown** priority. An ordinary idle sibling must not conceal running work or
an error. This rule is shared by user Projects and the global navigator, including
incremental additions. The independent amber marker still propagates unread
updates and unresolved input requests, even when the status dot is blue or red.
Counts and tooltips retain individual state details; collapsing a row does not
change its aggregate status.

## 5. Opening a session and terminal behavior

One left click or Enter on a session row opens/focuses its Codex TUI in the main
workspace and passes the exact backend and thread identity to the terminal
service. This works independently of the desktop's single/double-click preference;
the second click of a double click does not open another client or record another
visit. Existing terminal views can be focused even while the backend is
disconnected. A new attachment first validates the session with its own server;
a failure displays that server error and does not fall back to another endpoint.
Selecting or expanding a folder does not launch a terminal.

Projects follows the displayed terminal by **backend ID and session ID**, including
committed recent-terminal/project switches, notification actions and restoration.
Tab/filter changes, delayed metadata and tree rebuilds reconcile the same identity;
the matching row and its ancestors are revealed. The current terminal takes
precedence over a tab's remembered selection. If its row is missing or excluded,
Projects clears its selection without changing the tab, query or captured scope.
The terminal header still identifies the conversation. Clearing a filter or
receiving the missing metadata selects the row again when it belongs in that view.
Closing the displayed view clears the selection and remembered row selections;
closing a background view leaves the foreground selection alone.

Synchronization never opens a client, moves keyboard focus or records a visit.
Background starts and title/status-only changes do not count as terminal switches.
Arrow keys and right clicks still select navigation/context-menu targets without
opening them; Enter commits keyboard navigation. When no terminal is displayed,
Projects retains normal browsing and search-scope selection. Selecting a session
with the mouse opens it and focuses its terminal.

Keep one visible terminal pane initially. Version 0.3.0 retains explicitly
opened terminal clients until closed, without a terminal tab strip. The
session-filter tabs are navigation views, not terminal tabs. Only explicitly opened
sessions may create terminal widgets, and changing a filter cannot detach or
cancel the current session.

The workspace header identifies the conversation, project and backend even when
the session is hidden by a navigation filter. It occupies one text row, sized by
the current font rather than a fixed pixel height. Long titles are elided in the
middle; hover for the complete title, server and working directory, or use the
label's **Copy Full Text** context action. Line separators in metadata display as
spaces in that row; accessibility text and the escaped tooltip retain the original.
Title changes therefore do not resize the PTY when switching or renaming sessions.

Each terminal page owns its pending/error banner. Switching to that page does not
change the space available to other terminals. Replacement views are laid out
before their client starts, preserving the previous output until validation and
component creation succeed. Window/sidebar resizing and font changes still reach
Konsole normally. Background restores initialize their nested terminal layout
beneath the selected page, with painting disabled, before the client starts;
selection and keyboard focus remain unchanged. Regression tests exercise the
actual window, Konsole component and PTY clients recording dimensions and
`SIGWINCH`, including Projects, held Ctrl+Tab, pending/retained errors, restoration
and reconnect.

Before any session is opened, show
a "Select an existing session" empty state and the Discover/custom-connection
actions. Application-wide discovery status belongs in the status bar.
Client exit retains the terminal buffer and displays an inline exit/crash message.
An explicit Restart client action revalidates an existing conversation against
its selected server and creates a terminal using the current connection profile.
The previous terminal and output remain until validation and component creation
succeed. A live client cannot be replaced through Restart client, and
Close terminal releases the view. Opening other sessions does not discard it.
The terminal's lifetime is separate from the server conversation's lifetime.
Ctrl+Tab opens a switcher over recently activated open terminals. Ctrl+Shift+Tab
reverses direction. The candidate list is frozen while the modifier is held;
only releasing it activates a terminal and records a visit. Escape or application
focus loss cancels. The terminal behind the switcher remains unchanged. Retained
exited/error views participate until closed. A disappearing candidate is removed;
new views join the next cycle. Switching never reconnects, resumes or queries a
server. Ordinary keyboard input remains with the TUI outside the switcher.

Ctrl+backtick uses the same mechanism for **projects with open terminals only**.
Each project is a backend ID plus a normalized working directory, independent of
compressed folder labels. The first terminal for each project in the existing
activation list is its representative. Shared paths on separate backends are not
merged. Closing a representative uses the next remaining terminal for that project
without reordering the frozen project list. No separate persistent project history
is introduced. The explorer's existing session/project sorting is unchanged.
A new-session launcher has no conversation ID until Codex creates it. It is
shown as **New session terminal** until explicitly closed; its independently
discovered conversation can also appear. Automatic correlation is not guessed
from titles, cwd or output. For an existing conversation, restart uses the same thread ID; for a new-session
launcher it repeats the new-session action. No automatic restart loop is used.
Status dots retain their colours when selected, focused or disabled; selection
highlighting must not invent a different session state. Closing a failed terminal
clears its client error and reveals the server state; this is not a reconnect.
A small packaged Konsole extension exposes hold-open and process-exit events;
Archcodex rejects a component lacking those capabilities with a clear error.

### Settings

**Settings → Configure Archcodex…** opens a modal with a category list and pages.
Application contains the saved-session visibility setting, synchronized with the
existing View menu shortcut. Backends contains myCodex's shared-history visibility
option: WORKDIR and its subdirectories only by default, with an explicit option
to show sessions outside it. This applies before tree compression and aggregation
in history/activity tabs and search results. Opened always lists open terminal
views. Hidden sessions are not discarded.
Apply saves without closing; OK saves and closes; Cancel discards unapplied edits.
These preferences use the existing application-specific `window.ini` file. Additional
backend or terminal pages can be added when they contain actual settings; no empty
pages, plugin ABI or generalized settings schema are introduced.

### Keyboard navigation and commands (0.7.0)

Commands have stable IDs in one `KActionCollection`. Menus, the command palette
and shortcut settings use that collection. Navigation bindings apply throughout
the main window, including Konsole, without desktop-wide shortcut registrations.
The KPart's native shortcut-override signal allows registered application bindings
through; conflicting KPart shortcuts are removed while claimed and restored when
unassigned. Each action is reconciled when its shortcuts change, including when
Konsole initializes its context menu. Newly inserted actions are registered, and
registrations end with their terminal. Reconfiguration preserves original bindings
and KDE defaults; temporary context-menu shortcut hints are not saved as defaults.
Other terminal input is unchanged. Held cycling is the only custom press/release
controller. Modal dialogs and shortcut recording retain their input.

| Default | Command |
| --- | --- |
| Alt+1 / Alt+2 / Alt+3 / Alt+4 / Alt+5 / Alt+6 | All / Active / Running / Unread / Opened / Projects; focus the tree without opening a session. |
| Alt+0 | Focus the current terminal. |
| Ctrl+Alt+P | Focus Projects in its current view. |
| Ctrl+Alt+F | Focus that view's search/filter field. |
| Ctrl+Shift+P | Command palette. |
| Ctrl+Shift+F | Search terminal scrollback. |
| F6 / Shift+F6 | Move between Projects and the terminal. |
| Ctrl+Tab / Ctrl+Shift+Tab | Next / previous recent terminal, committed on Ctrl release. |
| Ctrl+backtick / Ctrl+Shift+backtick | Next / previous recent project with open terminals. |
| Ctrl+Shift+W | Close the current terminal view. |
| Ctrl+Shift+, | Settings. |
| F10 | Focus the menu bar. |
| Ctrl+C / Ctrl+Shift+C / Ctrl+Insert | Copy terminal selection (terminal context). |
| Ctrl+Shift+V / Shift+Insert | Paste into the focused terminal or editable text field. |

Ctrl+C copies only when the terminal has selected text. Without a selection it
reaches Codex or the foreground program unchanged, preserving cancellation and
interrupts. Ctrl+Shift+C and Ctrl+Insert keep their existing Copy behavior. This
uses the configurable Terminal Copy action; removing its Ctrl+C binding restores
ordinary terminal Ctrl+C even with a selection. Text fields retain their own Copy
handling, including the terminal's scrollback search field.

Configured Paste bindings also work in native line edits and text editors belonging
to the application window and its dialogs. They paste into the focused editor,
including Projects and terminal scrollback search; read-only fields consume the
shortcut without sending clipboard text into the terminal. Editors retain their
standard Ctrl+V binding. The Terminal menu keeps the configured shortcut label;
Konsole's context menu can omit that label when its competing binding is suppressed.

Tree arrows navigate/expand/collapse, Enter opens a session or toggles a parent,
and Menu/Shift+F10 opens the selected row's context menu without using the pointer.
Tab and Shift+Tab retain normal widget focus traversal. Opening a session focuses
its terminal; changing a tab or moving the keyboard cursor does not. Terminal
switching never clears explorer filters. Menu mnemonics are distinct. Backtick/tilde and Tab/Backtab
are normalized for held-cycle matching; settings remain layout-aware Qt sequences.

The native KDE command palette lists actions by category. New/Fork/Restart and
Expand use the selected explorer target when invoked from Projects, or the current
terminal's session when invoked there. Palette proxies capture target identities
before focus moves, so changing rows while the palette is open cannot retarget an
operation. Availability and existing backend/provenance checks still apply.

**Settings → Keyboard Shortcuts** uses `KShortcutsEditor` on an inert draft
collection. Apply validates and saves all bindings; OK also closes; Cancel discards
unapplied edits. Restore Defaults changes the draft until applied. Overrides use
KDE's native configuration format in the app data directory's `shortcutsrc`,
separate from existing `window.ini` preferences. This follows the normal Flatpak
app-specific directory and the explicit `--data-dir` used by tests.

Ordinary actions support primary/alternate bindings. Only single combinations
are accepted; multi-step sequences and unmodified typing/navigation keys are
rejected. Function keys and the standard Shift+Insert paste binding are supported.
Held-cycle actions accept one combination per direction with one held modifier
(Ctrl, Alt or Meta), optionally Shift; both directions must share that modifier.
Duplicate bindings are rejected, including equivalent Tab/Backtab and
grave/tilde spellings. Invalid stored combinations fall back to defaults with a
status message. No global desktop shortcuts, terminal key-table format or plugin
command framework is introduced.

## 6. Search and connections

The search field has two explicit modes:

- **All:** search titles and full conversation text on connected servers when
  Enter is pressed. The results temporarily replace All's history tree. Clearing
  the query restores its tree and navigation. A submitted search may finish while
  another tab is selected; its results and errors belong only to All. New searches
  and clearing invalidate older replies. Partial/offline coverage remains visible.
- **Active, Running, Unread, Opened:** immediately filter the tab's existing
  members by **cached title, working-directory path or session ID**, using a
  case-insensitive literal substring. Conversation bodies are not searched in
  these views. Enter performs no additional action. There is no backend search,
  history loading, new connection or status polling. Load more history is available
  only in All, outside search results.

Each tab remembers its own query and scope during the current application run;
these transient states are not written to settings. Clearing one tab does not
clear any other tab. Membership still follows server and terminal events while a
filter is active, including retained exited clients in Opened. Existing unsaved
and myCodex WORKDIR visibility rules apply, with Opened's existing exceptions.

The scope selector offers all servers or the selected host group, server, folder
or session. Folder scope includes descendants on that backend; a session scopes
by its working directory. For local filtering, the selected scope is captured
when chosen (or on first typing) and stays anchored even if its row disappears.
To change it, choose All servers, select a row and choose the selected scope again.
A missing selection matches nothing and shows guidance; it never falls back to
all servers. Clearing the query restores the full tab membership. All captures
its selected scope on each explicit submission, as before.

Matching is applied before constructing compact folders and aggregate counts.
Host/server grouping and backend identity remain intact. Filtered branches expand
initially to reveal matches; manual collapses survive subsequent edits, events
and tab switches, except for ancestors revealed to identify the current terminal.
Clearing restores the expansion from before the query, where those nodes still
exist, then reveals/selects the current terminal when visible. Without a displayed
terminal, the remembered navigation selection is restored. Filtering never changes
the active terminal.
The field's placeholder and tooltip identify its current mode; local result
feedback names the cached fields and any selected scope.

Backend setup is reached through **Connections**, outside the project hierarchy.
Use a small connection summary in the status bar rather than an initial
connection dashboard. Connection status and session status remain different
concepts. A disconnected backend keeps its saved projects visible in All.

### Connections table

**Connections → Manage connections…** opens one nonmodal window. Opening it again
raises that window; terminals remain usable while it is open. Each row is a
backend connection, identified by its backend ID even when names are identical.

| Column | Meaning |
| --- | --- |
| Backend type | Codex or myCodex. |
| Configuration / instance | The native Codex configuration (for example Main or a shortened CODEX_HOME path), the myCodex container name, or the unchanged manual connection name. |
| Location | Local or the configured SSH host label. |
| Environment mode | The myCodex storage mode, such as Shared or Private; empty for native Codex. |
| Connection status | Disconnected, Connecting, Connected, or Waiting for host. |
| Status details | Additional connection feedback, such as loading history, more history available, or a failure explanation. |

The fields come from structured profile and connection state, not from parsing
display labels. A history warning can accompany a connected, usable backend.
Identical automatically generated names within the same context receive numeric
suffixes; full identity and endpoint information is available in **Details**.
Rows stay single-line. Resizable columns, horizontal scrolling, cell tooltips and
a bounded, selectable plain-text details area expose long values without expanding
rows or crowding out the table.

Click a column header to sort; its next click reverses the direction. The table's
context menu also offers sorting through the Menu key or Shift+F10. The default is
configuration ascending, with case-insensitive locale-aware comparisons and stable
location, configuration and backend-ID tie breakers. This presentation does not
change Projects ordering. Window geometry, column widths, sort and Details
visibility are saved in the `connectionsTable` group of `window.ini`.

Existing connection and discovery events update only changed rows and cells.
Background updates preserve the selected backend and viewport anchor; removing
the selected backend clears the selection. Selecting an explicit new sort brings
the selected row into view. Opening or leaving the window open performs no extra
backend requests.

**Add local…**, **Edit…** and removal confirmation are nonmodal too. Only one editor
or removal prompt per backend is opened. Save and Remove recheck the backend and
configuration after the user responds, rejecting stale targets rather than acting
on a replaced connection. Editing remains limited to native local endpoints;
remote and container configuration is managed through **Connections → Hosts…**.
Removal retains the existing behavior: discard Archcodex's local connection/cache,
close its terminal clients, and leave Codex conversations and server work intact.

### Discovery feedback

The explorer contains its controls and tree, plus search-result feedback only
while a search is active. Routine tab explanations stay in tab tooltips. Successful
discovery does not insert a server count or explanatory banner above the tree.
Connection readiness remains in the application status bar: “Connections ready”
when all profiles are connected, with counts only when partially connected.

The status bar exposes a compact, keyboard-accessible **Discovery limited** or
**Discovery failed** action when applicable. It also shows transient checking
state and an actionable no-local-servers state. A successful nonempty discovery
clears that action. **Connections → Discovery details…** always remains available.
No discovery event opens a window, steals focus, starts a toast timer or interrupts
terminal input automatically.

Clicking the action opens one native, nonmodal details window. It shows the time
of the last check, what failed, its effect and a useful next step. Each issue has
collapsed **Technical details** with exact paths, failed operations and OS errors.
Controls provide **Retry discovery**, **Add connection…**, **Copy report** and
**Close**; Escape closes the window. Retry is disabled while a requested check is
pending. Identical reports preserve expanded details and text selection. Updated
reports keep expanded sections by issue code; successful checks clear old issues.

Unidentified processes are distinguished from confirmed Codex processes. A denied
executable link does not prove that a Codex session is missing. If all expected
servers are listed, the user need not fix unrelated inaccessible processes.
Reports include bounded examples and explicitly state when further entries were
omitted; they are held in memory and copied only on the user's action.

## 7. First UI validation checklist

- The left pane offers All, Active, Running, Unread and Opened; all preserve project/session
  hierarchy and distinguish same-named projects on different backends.
- Existing sessions appear without project setup. Separate servers within host groups preserve
  routing even for identical working directories and thread IDs.
- MRU ordering and pagination keep large histories usable without moving the
  selected row unpredictably.
- Pushed events update row indicators and Active membership without recurring
  status requests. Reconnection handles unknown state explicitly.
- Collapse, filter changes and a session becoming idle cannot close the selected
  terminal or cancel a turn.
- Keyboard navigation, theme contrast, accessible status names and terminal
  focus work with the simple two-pane layout.

These are UI acceptance criteria. See [implementation and testing](implementation.md)
for current evidence, dependencies, packaging permissions and outstanding host
checks.
