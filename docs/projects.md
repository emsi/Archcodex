# User projects

**Projects** is an optional sixth navigator tab (Alt+6). It contains named
collections that you arrange yourself. **All** continues to show sessions across
all sources. Selecting a project or changing tabs changes navigation; selecting
an individual session opens or focuses its existing terminal.

## Add and organize

Right-click a session, directory or configuration in any of the other tabs and
choose **Add to project → project name**, or **New project…** to create and add in
one step. The action uses the clicked row, including in Flat view and conversation
search results. You can also create an empty project from the Projects tab's
context menu or **View → New project…**.

- An individual session is a direct leaf under the user project. Its name is
  **Location · Configuration/Instance — Session title**.
- A directory starts a linked subtree at that absolute directory, including its
  subdirectories on the selected source. Its root name includes the location and
  configuration; descendants use short names.
- A configuration starts a linked subtree at that exact Codex server or myCodex
  instance. Similar names and shared conversation histories do not combine sources.

The shared **Settings → Application → Show backend type in source names** option
inserts Codex/myCodex immediately after the location in both Projects and Flat
view. Full paths and source details remain in tooltips. Duplicate sibling titles
receive path/session identity details.

Linked subtrees follow the canonical cached inventory and subsequent events,
independently of the activity filter from which they were added. Existing
hide-unsaved and myCodex WORKDIR visibility settings still apply. The collection
does not fetch all historical pages automatically; use All's history/search
controls to obtain older entries. An individually bookmarked search result is
retained in the canonical metadata cache when the search is cleared.

Repeatedly adding the same reference to one project is harmless. A source may be
in several projects. Explicit session bookmarks remain even when a linked subtree
also includes them. Status and read state are shared, counts deduplicate sessions
within each project, and opening another occurrence reuses the same terminal.

Ancestor status dots propagate **error > running > waiting > history/other >
unknown**, including while collapsed. Amber unread/unresolved-request markers
remain independent, so running work and pending input can both be visible.

## Manual order

Drag a row between its siblings, or use **Move up / Move down** in its context
menu. These actions also have command-palette entries and configurable shortcuts;
no additional default shortcut is assigned. Moving rows changes presentation,
not directories, session ownership or project membership.

Every level uses manual order: projects, added members, and generated directories
and sessions. Each linked occurrence has its own arrangement. Newly discovered
siblings append; initial population uses stable identity order. Activity,
renaming, terminal visits and read markers do not sort the tab. Filtering preserves
hidden positions, as do temporary source unavailability and restarts. The local
filter matches project names, source captions, session titles, paths and IDs.

Single-child directory chains without sessions are compressed. If inventory
changes introduce a new branch, that newly visible directory gets its own sibling
position; any previously saved ordering for a returning directory is reused.

Flat view and auto-collapse are disabled in Projects because the explicitly
chosen members define its structure. The preferences on the other tabs are kept.
Roots and added subtree roots initially expand; ordinary browsing and collapsing
are preserved. Ctrl+Tab and the existing directory-based project switcher keep
their global terminal behavior.

## Remove or repair

**Rename project…** and **Delete project…** operate on project roots. **Remove
from project** removes an explicitly added member. Generated children follow the
linked scope; to keep a smaller scope, add that directory or individual session.
Removing a reference or deleting a project does not close terminals or remove
conversations, connections or files.

Unavailable references retain their saved labels. A retired backend, changed
source identity or missing cached session cannot silently redirect a bookmark.
Reconnect the original source or choose **Repair reference…** on the added member
and explicitly select its source and, where applicable, session ID or directory.
Repair changes the link only; normal live verification still applies when opening
it. A source whose Codex home was unknown when bookmarked may need explicit repair
once its identity is first established. A replacement container also needs repair;
a new relay path or an ordinary restart of the same container does not.

Project definitions and order are stored separately from cached sessions and the
remembered terminal workspace, using the existing asynchronous database writer.
Cache retirement cannot cascade-delete them. Unreadable project data is preserved
and project editing is disabled with an explanation; the rest of the application
can still load its sessions.

## Implementation and compatibility

`UserProjects` is the versioned organization document; `ProjectsModel` projects
references onto `SessionModel`'s canonical records. Display occurrence keys are
separate from canonical backend/session keys. The existing source fingerprint
binds links to endpoint, host, Codex home and container execution context, excluding
transient relay paths. Captured actions revalidate that binding before routing.

Status updates are coalesced and update existing occurrences and ancestor counts.
Topology changes reconcile stable rows. An inactive Projects tab defers display
work until selected. Manual lists include absent sibling keys so temporary
visibility changes do not discard placement.

Storage adds a `user_projects` table without backend foreign keys; the existing
database schema version stays unchanged. Earlier releases ignore this table and
leave it intact, but cannot display or edit these collections. The document has
schema/version checks and bounded size (1,024 projects, 16,384 explicit members,
250,000 remembered child positions, 16 MiB serialized). Save failures disable
further editing and report the failure; changes not yet durably saved may be lost
if the application exits after a storage failure.
