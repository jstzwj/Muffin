# Changelog

All notable changes to Muffin will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Optionally insert spaces between Chinese characters and English letters or numbers when typing or pasting. Use **Format → Normalize Chinese Text Spacing** to apply both rules to a selection or document. ([#72](https://github.com/jstzwj/Muffin/issues/72))
- Reopening a file now returns to its last reading position, even with “Always start fresh”. Turn this off in Files preferences to clear saved positions. ([#74](https://github.com/jstzwj/Muffin/issues/74))

### Fixed

- In code blocks, Tab now replaces spaces and tabs selected on one line with the configured number of spaces. ([#73](https://github.com/jstzwj/Muffin/issues/73))
- Keep short Markdown table columns readable alongside long text. Wide tables scroll horizontally in the editor and fit the page on export. ([#69](https://github.com/jstzwj/Muffin/issues/69))
- Smooth menu and other interface text on high-DPI Windows displays while preserving text size and spacing. ([#70](https://github.com/jstzwj/Muffin/issues/70))

## [0.7.21] - 2026-12-19

### Added

- Choose the installation folder in Windows Setup or the standalone MSI. Updates and repairs keep the existing folder. ([#66](https://github.com/jstzwj/Muffin/issues/66))

### Fixed

- Keep headings of the same level as siblings in the outline, even when the document skips one or more heading levels. ([#65](https://github.com/jstzwj/Muffin/issues/65))
- Bundle the Visual C++ runtime with Windows installers and portable archives so Muffin can start on systems with an older or missing runtime. ([#27](https://github.com/jstzwj/Muffin/issues/27))

## [0.7.20] - 2026-12-15

### Added

- Copy a code block's contents with the hover button in the editor or read-only preview. In a code block, Select All selects the code first and the whole document on the second press. ([#59](https://github.com/jstzwj/Muffin/issues/59))
- Follow a footnote reference to its definition and use the return arrow to jump back to the reference you followed. ([#51](https://github.com/jstzwj/Muffin/issues/51))

### Changed

- Remember the last selected Files or Outline tab across documents and restarts. ([#57](https://github.com/jstzwj/Muffin/issues/57))
- Use theme-aware file and folder icons, add space at the left of both sidebar trees and align the Preferences pages and scrollbar. ([#44](https://github.com/jstzwj/Muffin/issues/44))

### Fixed

- Keep clicks and drag selections in the side margins on the intended line of a wrapped paragraph. ([#60](https://github.com/jstzwj/Muffin/issues/60))
- Continue scrolling when dragging a selection past the top or bottom edge in rendered and source views. ([#37](https://github.com/jstzwj/Muffin/issues/37))
- Prevent repeated line endings and truncated selection highlights in paragraphs with indented continuation lines. ([#61](https://github.com/jstzwj/Muffin/issues/61))
- Keep bare email addresses and the text that follows them visible in the editor and preview. ([#58](https://github.com/jstzwj/Muffin/issues/58))
- Keep paragraphs from appearing twice when typing a footnote reference before its definition. ([#51](https://github.com/jstzwj/Muffin/issues/51))
- Keep Mermaid font resources on their owning threads to address a crash reported on Linux. ([#54](https://github.com/jstzwj/Muffin/issues/54))

## [0.7.19] - 2026-12-12

### Added

- Start each level-two heading on a new PDF page independently of the level-one setting. Both options can be enabled together. ([#52](https://github.com/jstzwj/Muffin/issues/52))

### Changed

- Center images that occupy a paragraph of their own. Inline images still flow with the surrounding text. ([#53](https://github.com/jstzwj/Muffin/issues/53))
- Wait for Enter before turning a typed `***` or `---` into a horizontal rule. You can keep typing to start bold italic text. ([#49](https://github.com/jstzwj/Muffin/issues/49))

### Fixed

- Render bold italic text without leaving an extra asterisk on either side. ([#48](https://github.com/jstzwj/Muffin/issues/48))
- Recognize emphasis ending in punctuation before Chinese text and keep trailing Chinese sentences out of bare links. ([#47](https://github.com/jstzwj/Muffin/issues/47))
- Display images with empty alt text and keep the caret between the brackets when entering a description. ([#46](https://github.com/jstzwj/Muffin/issues/46), [#56, item 4](https://github.com/jstzwj/Muffin/issues/56))
- Position emoji suggestions at the caret and dismiss them when switching applications. ([#50](https://github.com/jstzwj/Muffin/issues/50))
- Preserve both columns and their inline formatting in indented Markdown tables. ([#55](https://github.com/jstzwj/Muffin/issues/55))
- Paint table header and body backgrounds defined by themes, including GitHub and Newsprint. ([#45](https://github.com/jstzwj/Muffin/issues/45))
- Refresh changed translations during incremental builds so new settings such as the PDF page break option appear in the selected language. ([#52](https://github.com/jstzwj/Muffin/issues/52))

## [0.7.18] - 2026-12-05

### Added

- **Narrow content width (860 px)** - Content Width in Preferences → Appearance has a new choice between the theme default and Comfortable (1024 px), for long reading and writing sessions. ([#29](https://github.com/jstzwj/Muffin/issues/29))
- Open a folder directly from the empty file tree. The Files and Outline tabs share the sidebar header evenly. ([#41](https://github.com/jstzwj/Muffin/issues/41))
- Separate code-block line numbers from the code with a thin vertical divider. ([#42](https://github.com/jstzwj/Muffin/issues/42))

### Fixed

- Render pipe tables by default in Strict Mode. The separate Pipe Tables preference controls table syntax in either mode. ([#40](https://github.com/jstzwj/Muffin/issues/40))
- Keep the caret in a newly inserted table, including when redoing the insertion. Preserve the block boundary when saving and reopening Markdown. ([#36](https://github.com/jstzwj/Muffin/issues/36))
- Preserve empty task-list markers and improve editing at code-block boundaries, including removing the surrounding fence and navigating up into a code block.
- Keep inline code and math markers from overlapping during editing. Hide the empty-document prompt while composing text with an input method.
- Use a visible default background for highlights in themes without a `mark` background. Soften popup menu borders and separators. ([#43](https://github.com/jstzwj/Muffin/issues/43))
- Windows setup waits for exiting editor processes before deciding whether the installation is still in use.

## [0.7.17] - 2026-11-29

### Added

- Highlight the code of Mermaid blocks.
- Port erDiagram from Mermaid's own grammar, layout, styles and looks. `a[alias]`, attribute comments, direction, `classDef`, `class`, `style` and quoted names parse, and the renderer follows Mermaid's erBox and styles. The syntax the earlier port had invented (roles, `ENTITY "alias"`, unlabelled relationships, title, cssClass) is gone.
- Wait out the system's refusal in atomic writes. Windows can refuse a file for a moment while another process looks at it, an antivirus scanner, a search indexer or a sync client; a save, a rename with link updates, draft recovery and the exports now retry instead of failing with "Access is denied".

### Fixed

- Fit document images to the page and preserve fine detail: raster images are downsampled at the display's pixel density, and remote HTML images are retained during layout. ([#31](https://github.com/jstzwj/Muffin/issues/31))
- Keep the typewriter caret in its band at the document edges. With "always keep the caret in the middle" on, a new document and a jump back to the document start put the caret in the middle of the view; with it off, the caret on the last line no longer stays near the bottom. An edit that moves the caret out of the band is followed at once. ([#35](https://github.com/jstzwj/Muffin/issues/35))
- Scroll lines of text per wheel notch, not a quarter of the window. A notch covers as many lines as the system's lines-per-notch setting says, three by default, whatever the window size.
- Pair Markdown emphasis markers as CommonMark does, so `*staticField` keeps its asterisk instead of turning italic.
- Mermaid: measure labels as Blink does in every diagram family; break Dagre's alignment ties in upstream's order, so a graph whose branches tie gets the same layout every time; carry cluster relationships like Mermaid; close the class and state diagrams' geometry gaps against Mermaid 11.16.0; keep CSS colors in eight bits per channel.
- Keep plain Tab in the source editor instead of moving focus away, and preserve selected text when inserting a source-mode hyperlink.
- Restore the selected range and its direction when undoing text replacement or deletion in live editing, and keep those operations separate from neighbouring typing.
- Disable unsupported hyperlink and underline selections before invocation, explain formatting restrictions in menu hints, and enable inline formatting within individual table cells.
- Add continuous editing regression coverage for Chinese input, reverse selections, cross-paragraph cut/paste, list indentation, undo/redo, tab switching and deleting the entire document.
- Put the caret where a style or paragraph command leaves it in the visible text, not at its offset in the Markdown: behind a `**bold**` word it no longer lands too far right, and it is where undo brings it back to. Undoing a style command gives the selection it was applied to back.
- Apply an edit the incremental parser cannot take by re-parsing the document in every command. Style, paragraph and table commands used to do nothing in that case.
- Make a spelling replacement and the image path rewrite of Copy To, Move To, Upload and Delete Image undoable. They changed the text past the undo stack.
- Place the caret at the nearest visible caret position when clicking in bidirectional text. A click in a right-to-left run used to land at the start of the line.
- Keep `[TOC]` rows and link or footnote definitions aligned with their block when blocks above them are resized lazily.
- Follow the top-level rule for empty paragraphs inside block quotes: a math or HTML block, or a thematic break, followed by one empty quote line no longer leaves a clickable empty paragraph there.
- Fix the import filter spelling so MediaWiki files are offered as `*.mediawiki`.
- Keep other log output when `MUFFIN_PERF_LOG` is set: only performance messages go to the file.
- Report ER, pie and quadrant chart parse failures as a parse error with a position in the source, instead of a generic render failure.
- Wrap a long link-definition title or URL to the available width, and keep clicks, selections and typing on the wrapped rows tied to their source characters.
- Read a requirement diagram the way Mermaid does: an empty `accTitle:` or `accDescr:`, a `classDef` or `style` line without declarations, and text after a closing brace are parse errors, an empty quoted id no longer names a class, and a relationship to an undeclared node is reported instead of drawing a diagram without it.
- Size an exported Mermaid image to the nearest pixel of the diagram's canvas, as a browser does. ER, pie, quadrant, requirement, journey, kanban, packet, radar, sequence, timeline, XY chart and git-graph diagrams could come out a pixel too wide or too tall.
- Keep the caret on its text in a document with HTML containers, and after a jump into a part of a long document that had not been laid out yet. Each key typed in such a document laid it out again from estimated heights, and a block that was measured afterwards moved the text under the caret without moving the caret: the further down the document, the further the caret drifted above the line being typed. A typewriter-mode jump into such a part left the caret outside the window. ([#34](https://github.com/jstzwj/Muffin/issues/34))
- Keep the styles and the borrowed topology of a document with HTML containers from one key to the next, and the formatting signatures of the paragraphs an edit did not touch. Each key typed inside a container cleared every style cache and derived the topology again, which took longer the longer the document was. ([#34](https://github.com/jstzwj/Muffin/issues/34))
- Lay out only what a structural edit touches in a document with HTML containers. Enter, Backspace and paste used to lay the whole document out again and move the scrollbar. ([#34](https://github.com/jstzwj/Muffin/issues/34))
- Apply `text-indent` from a theme to the first line of a block the way a browser does: it is inherited, `em` takes the size of the font that declared it, a percentage takes the width of the containing block, and `hanging` and `each-line` are understood. A rule such as `#write > p.md-p { text-indent: 2em }` used to be ignored. A negative value is not taken yet; the theme audit reports it. ([#33](https://github.com/jstzwj/Muffin/issues/33))
- Give Markdown blocks the classes and the `mdtype` attribute that Typora themes select, and wrap an image in `span.md-image`. `p.md-p`, `p.md-end-block`, `p[mdtype="paragraph"]`, `li.md-list-item` and `ul.ul-list` matched nothing, so a theme that relied on them lost those rules. ([#33](https://github.com/jstzwj/Muffin/issues/33))

### Changed

- Move the column commands in tables to Ctrl+Alt+Shift+←/→. Their previous shortcuts, Alt+←/→, collided with navigating the edit history. Remove the "Switch Windows" command, which never ran.
- Read the project version from the newest version heading in this file, so a release builds with the version it documents. The release workflow refuses a tag without a heading here.
- Route every change of the document text through one session function and every user edit through one editor pipeline, and give each block controller the same refresh after an edit. The style and paragraph commands no longer carry their own copies of that pipeline.
- Derive every Mermaid parse error from one base class that reports its own diagnostic, which lets the renderer handle all of them in one place.

## [0.7.16] - 2026-11-20

### Fixed

- Keep input-method candidate windows anchored to the caret in both the rendered and source editors, including after scrolling, layout changes, window moves and composition changes.
- Keep Enter local to the edited Markdown block: navigate table cells without splitting their source, and leave a list, quote, table or code block into an editable paragraph. Both Ctrl+Enter keys insert a paragraph after the block, and Alt+Shift+Down keeps inserting a table row. ([#25](https://github.com/jstzwj/Muffin/issues/25))
- Reveal the source caret on the first jump when navigating to the start or end of the document, including wrapped lines and extended selections. ([#24](https://github.com/jstzwj/Muffin/issues/24))
- Collapse shared Markdown table borders and give GitHub alert cards vertical padding. ([#20](https://github.com/jstzwj/Muffin/issues/20))

## [0.7.15] - 2026-11-13

### Fixed

- Preserve caret and clipboard selection semantics: partial editable selections are exported without the block syntax around them, and copying matches what is rendered for quotes, nested structures and both selection directions. Covers copy formats, paste, cut and undo.
- Preserve signed inline source coordinates for indented paragraphs across projection, CSS lookup and selection serialization. ([#16](https://github.com/jstzwj/Muffin/issues/16))
- Preserve selections when pressing non-text keys.
- Initialize the caret when focusing an empty document.
- Linux: bundle Qt-compatible input method plugins, resolve plugin dependencies before relocation, and handle spaces in deployment dependency checks.

## [0.7.14] - 2026-11-08

### Added

- Add optional block handles with block menus, drag reordering and nested list actions, with source mappings and undo support.
- Add theme-aware typography preferences with localized font samples.

### Changed

- Place the new-tab button after the tabs and reserve space for overflow arrows.

### Fixed

- Stabilize HTML source activation and viewport anchors in nested containers.
- Make Mermaid number formatting compatible with macOS 13.
- Show Muffin consistently in the Windows "Open with" menu.
- Avoid a crash in OpenSSL on Windows ARM64.

## [0.7.13] - 2026-11-05

### Added

- Add configurable editing shortcuts with aliases, conflict handling in Preferences, paragraph alignment commands, table row commands, paired-symbol completion and platform-specific defaults.
- Add configurable source and preview split views with per-tab horizontal and vertical layouts, pane swapping, synchronized scrolling and session restoration.
- Reopen closed documents and add reusable export presets.
- Add portable profiles and an optional settings cleanup on uninstall.
- Add native macOS Quick Look Markdown previews.
- Support dragging selected text in source mode.

### Changed

- Externalize ICU data into official packages.

### Fixed

- Improve source selection and the theme contrast of export settings.
- Unify application fonts and chrome alignment.
- Center the new-tab button and add breathing room around tab close controls.

## [0.7.12] - 2026-11-01

### Changed

- Prepare document generations on worker threads and commit them with revision and history guards, keeping batch edits and history replay responsive on large documents. Preserve view state and active literal editors across replacements.

### Fixed

- Unify document history, and harden draft recovery and folder search and replace.

## [0.7.11] - 2026-10-31

### Fixed

- Allow the Windows update dialog to close after the installer handoff has been explicitly approved, so Qt can exit the old editor instead of leaving "Preparing to restart" visible until the installer times out.
- Keep restart guards active until process exit and restore editing when the installer handoff is canceled. Add isolated Qt process regressions for approved shutdown and canceled handoffs.

### Upgrade Notes

- Users running v0.7.9 or v0.7.10 should save their documents, close Muffin and manually run the v0.7.11 installer once. The running older editor still contains the exit-blocking behavior; downloading a fixed installer cannot change that process's shutdown code.

## [0.7.10] - 2026-10-31

### Added

- Add Lock Editing / Unlock Editing to document tab context menus and show a lock indicator beside the filename while editing is locked.
- Mirror the same GitHub-built release artifacts to CNB, verify public downloads before advancing the static update catalog, and preserve the existing Windows update signing key.

### Fixed

- Check static release catalogs from CNB with a GitHub static-asset fallback instead of calling the anonymous GitHub Releases API, avoiding its shared-IP API quota. ([#12](https://github.com/jstzwj/Muffin/issues/12))
- Revalidate cached update catalogs with ETag, honor source rate-limit cooldowns, back off automatic checks after failures, and show readable errors without reporting an offline cache as a fresh check.
- Retry failed CNB package and manifest downloads from the matching GitHub release, restarting from byte zero and preserving signature, size and SHA-256 checks.

## [0.7.9] - 2026-10-31

### Added

- Add **Lock Editing / Unlock Editing** to the Edit and editor context menus, with F12 as the default shortcut. Keep selection, copying, searching and scrolling available while preventing document edits. Choose per-tab or whole-window locking in Editor preferences. ([#10](https://github.com/jstzwj/Muffin/pull/10))
- Integrate locking with the existing keyboard shortcut preferences, including reassignment, clearing and restoring defaults. Localize the lock state, preferences and disabled-command explanations in all 14 translated languages.

### Fixed

- Preserve undo/redo history and caret positions when an edit is rejected while locked, and keep source mode read-only after asynchronous loading completes.
- Synchronize lock preferences across existing windows and preserve reading position when source-mode input is rejected. Keep locked notes searchable while excluding them from folder replacement and recovery.
- Correct the Windows in-app update installer handoff and allow safe restart retries when the installer is not ready.
- Prevent mouse-wheel scrolling over preference number fields from accidentally changing their values.

## [0.7.4] - 2026-10-21

### Added

- Add folder-wide file navigation with Ctrl+P, matching filenames and relative paths with space-separated terms and ordered-character fuzzy matching. Show paths to distinguish files with the same name. ([#6](https://github.com/jstzwj/Muffin/issues/6))
- Add recursive content search with Ctrl+Shift+F, case-sensitive and regular-expression options, and grouped results showing paths, line numbers and highlighted context. Include open unsaved buffers and navigate to matches in live editing where precise selection is possible.
- Add folder replacement with a file checklist and before/after preview, explicit confirmation, original-file backups and recovery. Skip unsaved or changed files instead of overwriting them.

### Changed

- Access folder search through a magnifier in the Files toolbar, preserving file-tree expansion, search results and the sidebar width when switching views.
- Make the sidebar replacement action easier to find and keep complete search results available after canceling the replacement preview.

### Fixed

- Remove the entire Markdown document when pressing Backspace or Delete after Select All, including mixed lists, links and literal blocks, while preserving undo/redo.
- Preserve precise reading position during sidebar resizing and lazy layout, avoiding accumulated viewport drift and small vertical jumps in long documents.
- Avoid rebuilding and highlighting an entire code block on caret clicks. Replace quadratic highlight normalization with a boundary sweep, limit source painting to visible paragraphs and prevent intermediate jumps to the end of a code block.

## [0.7.3] - 2026-10-19

### Added

- Add tab context-menu actions for closing other, right-hand, saved or all unpinned tabs; pinning tabs; copying paths; revealing files in the system file manager; and moving or copying a tab into a new window. Preserve pinned tabs across restarts.

### Changed

- Give source mode the full editor workspace independently of the rendered reading width. Prefer platform monospace fonts, keep headings at the body font size, and reduce line spacing and top padding.
- Reorganize file-opening protection into separate settings cards with editable extension chips. Support KB, MB and GB for the size threshold, retain existing limits, and remove unnecessary numeric spinner arrows.

### Fixed

- Render Mermaid diagrams after leaving the final code block in a new, unsaved document, without requiring a save to refresh the preview.
- Preserve ordered, unordered, task and nested list structure and caret positions during indentation and outdentation. Keep edits around list separators consistent with a full parse, including Backspace in source mode and undo/redo.
- Preserve nested content when removing empty paragraphs and retain table-cell source coordinates after prefix edits.
- Correct sidebar toolbar icon scaling on macOS Retina displays and prevent duplicate close buttons from appearing on tab hover with platform styles.
- Avoid overlapping file and directory watches on Windows, which can make atomic saves fail with access denied. Keep detection of external edits, replacement, deletion and recreation.

## [0.7.2] - 2026-10-18

### Added

- Restore the previous session by default, including open tabs, the active file, folder expansion, each tab's source/rendered mode, cursor, selection and reading position. Explicitly closed files and folders stay closed; Files preferences can also start every session fresh. ([#5](https://github.com/jstzwj/Muffin/issues/5))
- Add folder closing through the file-tree context menu and a compact toolbar with refresh, collapse-all and persistent sorting by natural filename, modification date, creation date, type or size. Refresh and sorting preserve expansion and selection, and folders stay first in either direction.
- Protect file opening with default-enabled extension and size checks. Edit the text-extension allowlist and the size threshold (100 MB by default) in Files preferences; confirm or cancel inside the loading view before the file is read or parsed. Include translations in all 14 application languages.

### Changed

- Use a parse-local paged allocator through public cmark APIs and release consumed storage during AST conversion.
- Skip pending-block marker recognition for paragraphs that cannot start a marker, reducing large-document preparation work while preserving source offsets and editing behavior.

### Fixed

- Render same-line `$$...$$` math inside paragraphs with display-style math, preserving the original delimiters, source positions and serialized HTML. ([#7](https://github.com/jstzwj/Muffin/issues/7))
- Restore syntax highlighting in code blocks.
- Preserve footnote definition labels while later definitions still reference them, and synchronize shared cmark extension state during concurrent document and image parsing.
- Keep natural numeric filename sorting in the `C` locale, where Qt otherwise ignores the numeric sorting option.

## [0.7.1] - 2026-10-17

### Added

- Extend imported CSS theme support with semantic content nodes and Markdown classes, `@supports` queries, generated content and scoped CSS counters.
- Support layered background resources, `space`/`round` tiling, blend modes, masks, filters and bounded positioning through shared native rendering. Add a theme compatibility report tool and pinned VLOOK/browser regression fixtures.
- Map local `@font-face` aliases, weights, italic faces and ordered multilingual fallbacks to isolated font identities, with fixed-font geometry coverage.

### Changed

- Reuse computed styles, interaction recipes, counter state and text layout during editing, resizing and theme changes. Defer hidden-tab theme and resource refreshes and merge them when the tab is activated.
- Preserve sharp glow and distant shadow effects while cropping transparent regions and caching static results.
- Share theme validation, variable calculations and font/resource SHA-256 work. Windows file and memory digests use the system backend with a Qt fallback.
- Write ordered recovery drafts asynchronously and share cursor-format queries during command refreshes.
- Prepare large-document ASTs, shared source text and indexes off the GUI thread. Reduce inline literal copies, coordinate scans and delimiter compaction while preserving decoded entities and escapes.
- Skip redundant footnote work for documents without footnotes and fuse autolink email candidate processing with text consolidation, backed by fixed upstream AST, HTML and source-coordinate oracles.

### Fixed

- Restrict Windows DLL exports to project interfaces and resource entry points, avoiding MSVC import-library limits on x64 and ARM64.
- Keep Mermaid font metrics deterministic when imported themes register fonts with overlapping family names.
- Refresh pending fonts and layout correctly when returning to a hidden document tab.
- Resolve CSS-wide background positions on both axes, preventing VLOOK grid textures from shifting as estimated document height changes.

## [0.7.0] - 2026-10-12

### Added

- Open multiple documents in tabs, with independent edits, undo history, cursor positions, scrolling, search and source/rendered modes. Reopening a file activates its existing tab; closing a modified tab prompts to save that document.
- Reorder tabs by dragging, create documents with Ctrl+N, switch tabs with Ctrl+Tab/Ctrl+Shift+Tab, and close tabs with Ctrl+W or the middle mouse button. The tab bar stays hidden when only one document is open.

### Changed

- Refine tab styling and close-button hover feedback, and add translated tooltips and accessibility labels for tab controls in all 14 application languages.
- Simplify the sidebar and source-mode status bar buttons, with hover feedback and translated hints. Folder rows toggle expansion with a single click anywhere on the row.
- Mermaid labels and editor measurements share the document text backend, including FlowLabel wrapping/prepared glyphs and Gantt/C4/Journey/Venn/Mindmap painting. Glyph positions, raw font sizes and decoration metrics use logical pixels; native rendering remains the default, with fractional-size, mixed-script, zoom and full/lazy layout regressions.
- Link and heading generated content share live pseudo styles and inline layout. Positioned decorations use stored used geometry and state snapshots; the link-icon, list-guide and paint-time pseudo positioning paths have been removed. Compiled selector subjects skip unrelated pseudo-state computation in long documents.
- CI compares bundled Newsprint/Night page, heading, baseline and component geometry with fixed-font browser references, alongside generated-link editing and full/lazy/incremental consistency checks.
- Viewport changes reuse compiled CSS selectors and theme projections while the active media rules and viewport-dependent values stay unchanged. Fixed-width prose columns retain their layout when only their horizontal position changes; lazy paragraph estimates share used-box and wrapping parameters within each pass.
- Images, font database changes and Mermaid results carry separate paint/geometry resource versions. Editor resource notifications update affected blocks, preserve same-size image layout and coalesce asynchronous completions.
- Incremental layout reuses nested native blocks and validates the measurements consumed by cached Flex/Grid track solutions. Equal contributions stop size invalidation at container boundaries; resource and real-theme regressions compare fresh and lazy rendering.
- Flex/Grid measurements carry explicit sizing phases, definite containing sizes and inherited tracks. Selected upstream WPT cases and browser fixtures cover nested percentage, aspect-ratio and subgrid dependencies.
- Inline Flex/Grid components participate in paragraph wrapping and baseline layout through the shared formatting engine, including native painting, links, source caret mapping and selection. Grid supports first/last baseline alignment.
- Root Flex/Grid edits reuse unchanged content measurements and allocated block layouts. Content, computed styles, projection state and size dependencies invalidate reuse; full refreshes retain resource invalidation.
- Markdown and HTML Flex containers share a formatting entry point for direction, wrapping, ordering, alignment, gaps, grow/shrink and basis. Text is measured at the allocated width, intrinsic minimums participate in sizing, and root Flex layouts use geometric hit testing.
- Grid containers use the same Markdown/HTML measurement and box geometry, with fixed, intrinsic and fractional tracks, numeric line placement and spans, implicit tracks, row/column auto-placement, dense packing, item alignment, `minmax()` and integer `repeat()`.
- Grid supports one- and two-axis `subgrid`, inherited/local line names, shared gap and edge geometry, and descendant contributions to parent tracks. Nested intrinsic sizing uses the shared Grid algorithm, including `fit-content()` and indefinite fractional tracks.
- Grid supports responsive `auto-fill`/`auto-fit`, case-sensitive named lines and repeated occurrences/spans, and rectangular `grid-template-areas`; resize, painting and editing retain shared allocated geometry.
- Flex/Grid sizing separates intrinsic measurement from final percentage resolution. Cyclic Grid tracks and gaps resolve against the frozen content size, and automatic repetition accounts for definite min/max-only size constraints.
- Images share natural-size, `aspect-ratio`, box-sizing and min/max calculations across Markdown, HTML, Flex and Grid. Allocated content boxes also determine image painting, including padding and borders.
- Document themes use one computed-style pipeline and shared box snapshots for paragraphs, headings, inline code/keyboard boxes, code fences and table cells. The mapper's separate cascade and the replaced component geometry fallbacks have been removed; legacy theme fields are converted to CSS at the input boundary.
- Native theme fonts are generated from the original WOFF/WOFF2 files in the build directory. Source and release builds no longer require duplicate committed TTF files.

### Fixed

- Clicking after the text on a wrapped line places the caret at that line's end, before its soft or hard Markdown break, instead of jumping to the next line.
- Toggling task checkboxes preserves the reading position after opening large documents. Showing or hiding the tab bar also preserves source-mode scrolling.
- Background document parsing uses a worker-owned parser so closing a loading tab cannot access a destroyed session. Changing Markdown preferences during an open reparses the pending file instead of the previous buffer.
- Wrapped source blocks include retained trailing-space caret advances in hit testing, preventing clicks outside the border box from snapping to another source row. Math and code regressions cover the overflow with both text backends.
- Fractional text layout preserves logical word spacing in base fonts, inline format ranges and selection painting. Absolute letter spacing rounds before Qt's fixed-point conversion; fixed-font regressions now enforce italic wrapping and advances, with representative Abyss/LaTeX page, component and editing checks.
- Document text uses a shared logical-pixel layout and font-metrics interface across paragraphs, headings, HTML, code blocks, generated content and source/IME rendering. The existing backend remains the default; an opt-in fractional-size backend shares shaping, painting and editing coordinates, with pinned Latin/Chinese font regressions and performance probes.
- Markdown and HTML share CSS font aliases, generic families and ordered fallback resolution. Code-block carets and selections consume shaped-line advances, preserving tabs and ligatures instead of measuring string prefixes independently.

- Pseudo selectors retain the originating element's attributes, structural position and active-state inheritance. Inline HTML link ranges survive format-data transfer, and generated link content preserves click targets and editable boundary coordinates.
- `currentColor` backgrounds use the computed foreground color, including inherited hover/focus pseudo styles.
- Generated heading `::before`/`::after` content participates in text measurement, wrapping, line boxes and overflow; painting, clicking and selection consume the same layout. The former heading-width reservation and guessed inline paint positions have been removed.
- Live pseudo selectors inherit from their originating element and share structural style invalidation. CSS font configuration compensates verified Windows synthetic-bold advance inflation without changing real bold faces or dropping bold ink.
- Heading theme selectors share Markdown host classes between prototypes and live nodes. Generated decorations resolve absolute offsets, percentages, translations and zoom from the common computed style; trailing SVG masks retain their own image size and use the allocated line box for top alignment.
- Shadow masks normalize raster subpixel precision, preventing floating-point accumulation noise from changing full/lazy pixels on imported themes with fractional page dimensions.
- Clicking the trailing edge of a collapsed inline formula or image maps to its full visible range, rather than the first source character inside the atom. Real theme regressions exercise original fonts, multiple text sizes, resizing, typing/deletion, caret/selection and full/lazy pixel consistency.
- The Gantt current-date marker regression constructs its date range in the same UTC date domain as date-only tasks, avoiding timezone-dependent CI failures near midnight.
- Document host styles supply heading/paragraph margins and an inherited base line height for imported themes. Markdown and HTML share CSS half-leading and inline box fragments; generated padding no longer creates line breaks, and wrapped formulas/images belong to their actual line.
- CSS gradients retain length/percentage and `calc()` stops until painting, including hard edges, omitted/backwards stops and radial ellipse extents. Abyss's 1px texture dots no longer become diffuse halos; browser references cover real theme typography, keyboard wrapping and gradient pixels.
- Resource layout pixel comparisons prime both Qt font raster paths before exact comparison, avoiding FreeType first-draw edge coverage differences for large headings. Geometry, caret and selection comparisons remain exact.
- Retained native text layouts keep their shaping snapshot for painting and caret queries. Fontconfig overrides for browser geometry comparisons apply only to the Flex/Grid oracle tests, preserving the font environment of existing raster references.
- CSS max-content widths use text advances rather than glyph ink overhang. Browser-reference tests share 96 logical DPI, and Timeline monospace fallback keeps the same metric and paint font hint for missing leading families.
- HTML explicit line heights can be smaller than the font's natural metrics; mixed text and inline Flex/Grid still contribute their own line boxes and baselines.
- Flex/Grid browser comparisons use verified bundled font files at 96 logical DPI. Linux tests locate the system Fontconfig configuration, and cross-paragraph caret assertions account for character-boundary snapping.
- Editing text inside paired inline HTML preserves parser source ranges, including entity spellings whose source and displayed lengths differ.
- Percentage gaps in auto-height Flex containers no longer acquire a circular height dependency; mixed `calc()` gaps retain their absolute component. HTML line breaks contribute separate lines during intrinsic measurement, and formatted containers no longer count padding twice.
- Grid intrinsic sizing applies zoomed constraints once and revisits image ratio contributions after definite row allocation. HTML image dimension attributes follow document zoom, and Markdown image sizing no longer imposes a hardcoded height limit outside the theme's CSS constraints.
- Tall inline formulas reserve their actual content height beyond KaTeX's outer strut, keeping math painting and selection inside the measured paragraph.
- Structural CSS changes after an edit invalidate affected materialized blocks, keeping incremental and lazy layouts consistent with a fresh layout. Mixed Markdown/HTML ancestry and local keyboard styles now participate in the document cascade.
- CSS values distinguish invalid declarations from valid zeros, reset omitted shorthand components, and preserve case-sensitive custom properties computed in their defining parent scope. Percentage and mixed `calc()` box lengths resolve against layout containers; HTML borders and box sizing participate in layout.
- Computed styles use generation-scoped snapshot caches, and live style projections no longer alias nodes with repeated IDs. Functional selector lists and modern media conditions follow their matching and specificity rules.
- CSS themes share computed font sizes, inheritance and shorthand/longhand cascading across prototype and live document nodes. Responsive media queries update with the editor viewport, including conditional custom properties.
- Bundled theme fonts load natively on Windows, macOS and Linux; imported local WOFF/WOFF2 fonts decode offline before registration.
- Document host styles, page box sizing, heading padding and borders, and inline code/keyboard spacing use consistent layout geometry for rendering and editing. HTML blocks consume the document theme cascade.

## [0.6.6] - 2026-10-08

### Changed

- Windows releases use high-compression MSI cabinets and complete solid LZMA2 `.7z` portable packages instead of ZIP archives. Fonts, dictionaries and translations remain bundled for offline use.

### Fixed

- Local image operations resolve relative paths against the document folder and decode file URLs consistently with rendering, preventing same-named files in the working directory from being moved or uploaded by mistake.
- File links and inserted images preserve filenames with spaces and special characters using valid Markdown destinations. Image copy, move and upload preserve bracketed paths and titles when rewriting destinations.
- Crash recovery retains the latest state after a modified document is cleared, and restores empty drafts instead of falling back to older content.
- Help pages now follow the resolved application language when using System Default or a regional language alias.
- Encoding menu labels and editor accessibility descriptions use the correct translation contexts; accessibility descriptions also update when switching languages.
- Filled missing entries and reviewed unfinished translations in all 14 application catalogs, including file and image operation errors and upload errors. Corrected terminology in Chinese help pages and added Vietnamese translations for common Qt dialog controls.

## [0.6.4] - 2026-08-28

### Added
- **Screen reader accessibility** - Both editing surfaces are exposed to accessibility clients through QAccessible adapters (text, caret, and selection with UTF-16 offsets, plus update events for caret/selection/text changes), and the main UI regions carry labels. Ctrl+Tab/Ctrl+Shift+Tab escape the editor and F6 cycles panes, so the app is navigable without a mouse
- **Richer caret navigation in rendered mode** - Word-level motion and deletion (Ctrl+Left/Right, Ctrl+Backspace/Delete), paragraph jumps (Ctrl+Up/Down), PageUp/PageDown, and Tab/Backtab moving between table cells

### Fixed
- **Stale rendering after programmatic refreshes** - Toggling spell check, smart punctuation, or code-fence line wrapping no longer leaves stale pixels: the visible-block refresh now force-rebuilds instead of trusting per-block stamps
- **Caret ghosting after structural undo/redo** - Refreshing a top-level range now dirties the caret rects, and the recorded caret rect is the one actually drawn (post-clamp), so hit tests and IME anchors stay aligned
- **Cross-cell table selections** - Selecting across table cells highlights both endpoint cells correctly and can no longer be misread as collapsed; mixed-cell ranges are guarded everywhere the old code assumed a single text node
- **Selection interactions** - The selection overlay derives from the theme instead of a hard-coded blue; a selection drag needs a small threshold before starting, double-click-drag extends by words, triple-click selects a block's text, dragging past the viewport auto-scrolls, and right-clicking inside a selection (including in nested blocks such as list items or quotes) preserves it instead of collapsing it
- **IME in both editors** - Rendered mode answers the full input-method context (surrounding text, cursor position, selection, font); composition is cleared on focus changes instead of leaking between the two editors; source mode draws the preedit string properly (background, emphasis formats, composition cursor, and the text after it) instead of a raw drawText overlay
- **Caret blinks in rendered mode** - The caret now blinks like the source editor's, resetting on movement and pausing during composition and drags
- **Mermaid label width for default-ignorable characters** - A label made only of baseless format characters (a standalone Mongolian free variation selector, variation selectors, ZWJ, bidi controls) no longer measures ~1em wide where Chromium renders zero advance
- **Exit crash on Windows ARM64** - A singleton's exit-time destructor tore down its QNetworkAccessManager inside DLL teardown under the loader lock, crashing the process at exit on Windows ARM64 (and aborting under glibc on Linux); the singleton is now intentionally leaked, and the crash was verified fixed on real ARM64 hardware

### Changed
- **Much smaller binaries** - MuffinCore and MuffinUi now build as shared libraries: Muffin.exe shrinks from ~110 MB to ~12 MB, muffin-mmdc from ~31 MB to a thin launcher, and the installer from ~70 MB to ~54 MB
- The About dialog shows 夏寒 as the author

## [0.6.3] - 2026-08-26

### Added
- **Mermaid PNG export** - The rendered-diagram context menu gains "Export Mermaid as PNG..." beside the SVG action, rasterizing at 2x with the same filename/confirmation flow
- **`muffin-mmdc` headless CLI** - A new console binary renders Mermaid sources to SVG/PNG through the native engine with an mmdc-compatible flag subset (`-i/-o/-t/-s/-C/-b`, stdin/stdout via `-`), extension-driven format, init-directive injection for theme/config precedence, and the lightbulb error diagram plus a structured stderr diagnostic and non-zero exit on invalid sources. Ships beside Muffin.exe in the Windows installer and inside the Linux archive; the macOS archive carries it next to Muffin.app

### Fixed
- **Double-clicked Markdown file opened blank on macOS** - Finder/LaunchServices deliver the file as an AppleEvent (Qt's QFileOpenEvent), which never appears in argv; Muffin only read positional arguments, so a double-clicked .md launched the app with an empty document. An application event filter now routes the event through the same open path as the command line, and also covers a second file opened while Muffin is already running (LaunchServices hands the event to the existing instance)
- **ER optional types and backtick attribute words** - `erDiagram` now accepts mermaid 11.16's optional-type marker (`string? nickname` — the `?` stays part of the type text, exactly as upstream concatenates it) and backtick-delimited attribute words (`` `string list` `favorite tags` `` — any characters except a backtick, usable for both the type and the name position)
- **Wider, easier-to-grab editor scrollbars on Windows** - The editor and source-mode scrollbars were 8px wide with a ~4px visible thumb — under 3 physical pixels at 150% display scaling. The hit area is now 14px (the gutter blends into the page background) with an ~8px visible rounded thumb, matching the slim-look-wide-target convention (VS Code default)
- **Unreadable selected rows in themed dialogs and sidebars** - A theme's selection tint is authored for prose text selection and may be translucent (newsprint: `rgba(32,43,51,.63)`); used directly as a chrome fill it composited against whatever sat underneath — inside the Windows 11 combo popup that band is unpainted black, so the selected dropdown item rendered black-on-black, and the active preferences tab was a washed-out gray with dark ink. Chrome surfaces now use a derived opaque pair: the tint flattened onto the surface, plus the best-contrasting text color (for newsprint, the white the theme itself ships for this tint) — across the combo popup, the preferences sidebar, and the file/outline trees
- **Undeletable marker-only ordered list item** - A line like `3423.` (marker at end-of-line, no trailing space) parses as an empty list item once a blank line follows, but the editor's own marker parser rejected it — so backspace below or inside such an item reported success forever while deleting nothing. Marker-only lines are now recognized as list lines (an empty item's fill/outdent/merge/renumber all work), and merging an empty paragraph into an empty item leaves the caret at the marker line's end instead of stranding it at the start where further backspaces would no-op
- **Single ARP entry for bundle installs** - Installing through the setup bundle no longer leaves two "Muffin" entries in Add/Remove Programs (one from the bundle, one from the wrapped MSI); the MSI's own entry is hidden when installed via the bundle, while the standalone MSI still shows its entry for silent enterprise deployments

## [0.6.2] - 2026-08-24

### Added
- **Modern setup bundle for Windows** - The release now also ships `Muffin-Setup-x.y.z-windows-x64.exe`, a Burn bundle wrapping the MSI behind a custom WPF bootstrapper application: a single modern window for install/update/repair/uninstall with Win11-style dark/light theming that follows the system, per-feature checkboxes (Explorer context menu, Markdown file associations), live progress with cancel, an open-log button on failure, and a launch-after-install button. The UI is localized into the same 15 languages as the app (auto-selected from the OS, switchable at runtime from the title bar), and quiet deployment still works: `Muffin-Setup.exe -install|-uninstall -quiet -norestart`. The bare MSI remains a release asset
- **Default-editor consent dialog** - After an install with file associations on, the first Muffin launch now asks "Make it your default editor now?" and only opens the Windows Default Apps page on consent, instead of jumping there unasked

### Changed
- The MSI now publishes `ARPINSTALLLOCATION` so the installed location is visible in Add/Remove Programs

## [0.6.1] - 2026-08-24

### Fixed
- **List splitting with Enter+Enter** - Pressing Enter twice on a middle list item now behaves as a split into two lists across every layer: the following ordered items renumber from 1, the display shows the authored source numbers (a literal `1.` no longer renders as `3.`), the blank line between the halves renders as a real editable line where the caret lands at normal height, and typing there splits the parse into two real lists. Tab on the item after a split nests it under the previous item again instead of silently doing nothing
- **Table cell caret with hidden markers** - Cells containing bold/code/link syntax in a table that does NOT start at the top of the document no longer misplace the caret; the inline-offset frame was only numerically correct for a table at offset 0
- **List merge data loss** - Merging adjacent list items (Delete and Backspace) keeps lazy continuation lines; the merge range no longer silently swallows them
- **Undo/redo history alignment** - A failed replay now restores the transaction to its original stack instead of silently swallowing it
- **Windows-1252 save round trip** - The five undefined bytes (0x81/0x8D/0x8F/0x90/0x9D) save back byte-identically via their C1 best-fit characters, matching the ICU decoder
- **Surrogate-pair deletion** - Backspace/Delete in code blocks removes a full code point, not half of a surrogate pair
- **Theme CSS @import cycles** - Mutual or chained imports no longer recurse forever
- **Leading-blank caret resolution** - Caret offsets in the leading blank region of a document resolve to the first block instead of jumping to the document end
- **HTML rowspan cell height** - A rowspan cell now spans the sum of its spanned rows' heights instead of keeping its starting row's height
- **Collapsed details hit-testing** - Hidden children of a collapsed `<details>` no longer intercept clicks
- **Stale selection overlay** - Programmatic multi-block selection changes (Ctrl+A, click-to-deselect, Shift+click) no longer leave stale highlight pixels
- **Mermaid SVG path robustness** - Unknown path commands are skipped instead of parsing garbage; a cluster CSS lookup no longer dereferences a missing entry

### Changed
- **Interaction regions for class and ER diagrams** - `click`/`href`/`tooltip` directives on class-diagram nodes and ER entities are honored: the linked boxes are clickable in the editor and export as SVG anchors, matching the other interactive families
- **Kanban ticket links** carry their screen-reader label into SVG export
- Internal consolidations with no behavior change: a shared seam for the per-family SVG arrow-marker replay and edge-polynomial stitching, a single CSS line-height formula for painted vs estimated heights, one implementation of the SVG whitespace-collapse and font-family-list helpers used by ~20 diagram families, a shared cascade-winner comparison, and a unified inline-offset frame accessor on the document core

## [0.6.0] - 2026-08-22

### Added
- **Native Mermaid diagram engine - all 38 diagram families** - Mermaid code blocks now render through a hand-written C++/Qt engine with pixel-level parity to mermaid 11.16.0 in Chromium, with no embedded browser, JavaScript runtime, or network access. Every diagram family is covered: flowchart (including ELK layouts and the neo and hand-drawn looks), sequence, class, state, ER, pie, quadrant, requirement, gantt, mindmap, kanban, packet, timeline, XY chart, radar, journey, treeView, info, event modeling, ishikawa, venn, sankey, treemap, cynefin, wardley, architecture, block, swimlane, gitGraph, C4, railroad, and the parse-error diagram. The engine honors `%%{init}%%` directives, `themeCSS`, all 11 built-in themes, `classDef`/`:::` node styles, `linkStyle`, MathML math labels, and gantt/kanban calendar semantics
- **Interactive Mermaid blocks with SVG export** - Diagram blocks support hover and click interactions with screen-reader labels, a block context menu, and an export-to-SVG action that reproduces the upstream SVG structure
- **Windows shell integration** - "Open with Muffin" Explorer context-menu verbs for Markdown files (.md, .markdown, .mdx, .mkd, .mdown) and for folders and folder backgrounds, plus file-association registration so Muffin appears in "Open with"; setting the default app redirects to the system Default Apps page (Windows guards UserChoice with a hash)
- **Adjustable content width** - A new preference controls the rendered document width, with responsive reflow when the window resizes

### Changed
- **Lower large-document overhead** - Definition-list parsing is linearized, AST node memory is reduced, and a large-document round-trip benchmark guards the gains
- **Leaner Mermaid scenes** - Off-screen diagram primitives are culled before painting, keeping wide or tall diagrams cheap to scroll

### Fixed
- **Dropdown popup black border on Windows 11** - The thick dark ring drawn around combo-box dropdown popups (and the translucent scrollbar trough) is gone; popups now match the theme chrome
- **Timezone-independent gantt rendering** - Gantt bar and axis positions no longer shift with the machine's timezone; date parsing mirrors the upstream dayjs wall-clock vs UTC semantics
- **Cross-platform release builds restored** - The Linux, macOS, and Windows ARM64 build-and-test pipeline was repaired (dependency closure, latent compile errors, timezone- and font-host-dependent goldens), so all four platforms can ship packages again

## [0.5.5] - 2026-07-12

### Added
- **Relaxed inline math parsing** - A new Markdown preference lets inline math delimiters tolerate surrounding spaces and tabs (e.g. `$ E = mc^2 $`), so formulas wrapped in whitespace now parse correctly. The default strict mode is preserved to avoid ambiguity with currency symbols
- **Windows-1252 encoding support** - Files in the Western European (Windows-1252) encoding are now decoded and encoded losslessly, with automatic detection on open, so legacy documents no longer arrive as mojibake or get re-saved in the wrong encoding
- **Configurable text file format** - A unified text-file format layer now governs encoding, line-ending style, and BOM handling, giving consistent round-trip behavior across mixed-format documents
- **CSS box-shadow rendering** - Imported themes that declare `box-shadow` on inline code, code blocks, and the page card now render real drop shadows through a shared decoration painter, instead of the shadow being silently dropped. The theme parser also gained absolute CSS length units, static media-query handling, and MathJax-style font-size/class selectors for math blocks
- **Batch image move with reference rewriting** - Moving referenced images now rewrites their Markdown and HTML sources in one atomic pass, and a file-path migration helper keeps links valid after a containing folder is renamed
- **Per-document draft recovery** - The draft recovery system now isolates each unsaved untitled document, so recovering after a crash or unsaved exit no longer conflates multiple drafts

### Changed
- **Virtual source editor** - The source-mode editor is rebuilt on a custom document-less widget backed directly by the PieceTable, replacing `QPlainTextEdit`. A compressed line-height index and streaming search over the PieceTable make scrolling and find/replace on very large documents dramatically smoother, with no full `QTextDocument` copy
- **Incremental outline, layout, and source-position indexes** - Outline generation, layout offsets, and source positions now update in O(log n) per edit through implicit-tree indexes instead of walking the whole document, and word counting uses the PieceTable's built-in counter - together eliminating full-tree traversals on every keystroke
- **Sparse structural CSS selector matcher** - Structural CSS selectors (`:nth-child`, `:has`, sibling combinators) are now resolved through a lazy sparse adapter that walks siblings on demand rather than pre-building the full document tree, speeding up rendering on long documents and removing the old stack-overflow path
- **Inline-tag-aware line splitting** - Splitting a text block or list item across inline formatting tags now auto-closes and re-opens the tags at the break through a dedicated `InlineSplit` utility, so bold/italic/code/link formatting is preserved across the split instead of being broken
- **Unified font rendering strategy** - Vertical-stroke hinting is now applied consistently across the editor, the rendered document text, and the chrome UI through a single shared helper, improving on-screen glyph sharpness and removing duplicated rendering setup
- **Theme-driven chrome contrast** - Editor gutter, line-number, and menu colors are now derived from the active theme's native chrome text color instead of hardcoded values, improving contrast compliance across themes
- **macOS default font size** - The default font size on macOS is now larger to match platform conventions; only users who have not manually set a font size are affected

### Fixed
- **HiDPI SVG icon rendering** - SVG icons (status bar glyphs, decoded SVG images) are no longer scaled and clipped to their top-left corner on high-DPI displays; an explicit target paint rectangle keeps them crisp at the intended size
- **macOS menu roles and quit** - Menu items now declare macOS-appropriate roles (Quit, Preferences), and quitting the app closes all top-level windows through a unified path instead of being a no-op on macOS
- **Async parse gating through the GUI commit phase** - The "parse in progress" gate now covers the GUI commit phase as well, preventing edits submitted from queued GUI events from racing an asynchronous parse and clobbering the document being loaded
- **CJK font fallback order on Windows** - The font stack no longer drops platform font aliases (Times / Helvetica / Courier) before checking availability, so Latin aliases are honored ahead of the CJK fallback and Western text keeps its intended typeface
- **Text color for background-only themes** - Themes that declare only a background color (e.g. themes styling only the `#write` container) now synthesize a readable foreground text color, instead of falling back to an unreadable default
- **Heading counter alignment** - CSS `counter()` auto-numbering on headings now computes its width and alignment correctly, so multi-digit heading numbers line up

## [0.5.4] - 2026-07-09

### Added
- **List Backspace retreats to the deepest sibling's child** - Backspacing an empty list item that follows a sibling with a (multi-level) sublist now moves the caret recursively to the end of the previous sibling's deepest last line, instead of stopping at the sibling's same-level marker line
- **Sidebar and view-mode transition animations** - Opening and closing the sidebar now animates its width smoothly, and switching between source and rendered mode crossfades through a short snapshot overlay. A new `appearance/reducedMotion` preference disables both for accessibility
- **Dynamic status-bar icons** - The sidebar toggle icon now flips between its collapse and expand glyphs to reflect the next action, and the source-mode icon reflects the active mode

### Changed
- **Unified status-bar icon system** - The three lower-left status-bar icons are now a consistent stroke-style set rendered 1:1 at 16px (crisp on HiDPI, with matching stroke weight and optical size), replacing the previous mix of solid-fill 16- and 24-viewBox glyphs. Chrome spacing values are consolidated into named `UiMetrics` constants, and a stray non-DPR-aware pixmap in the table toolbar is corrected as part of the same pass
- **CSS selector matching and math recursion** - The CSS selector matching path is reworked, and the math parser gained recursion-depth protection to avoid stack overflows on deeply nested input
- **Undo support for replace and batch operations** - The undo path behind replace and batch editing operations is refactored

### Fixed
- **Sublist loss when merging list items** - Merging an item into its previous sibling no longer drops the previous item's sublist content
- **Ordered-list indent, outdent, and Enter behavior** - Several logic errors in ordered-list indentation, outdenting, and Enter handling are corrected
- **Selection click and empty-paragraph deletion** - Multiple issues around selection clicks and empty-paragraph deletion are fixed

## [0.5.3] - 2026-07-07

### Added
- **IME composition (preedit) rendering** - Composing text with an input method (e.g. Chinese pinyin) now renders the in-progress characters at the caret and pushes following text to the right, wrapping naturally at line edges, instead of overlapping or clipping it. This works mid-sentence, at paragraph ends, around inline code and inline math (which shift along with the text), inside revealed link URLs, and inside table cells - including right-, center-, and left-aligned cells, which re-anchor to the wider laid-out text. Previously the composition was invisible or painted over the following glyphs
- **Visual-line and table navigation** - Arrow Up/Down now move the caret by rendered visual line, crossing wrapped lines and block boundaries with a cached goal column so the horizontal position holds across blocks of differing width. Arrow keys also navigate directionally between table cells, entering and exiting the table at its edges

### Changed
- **Menu and preferences layout** - The main menu now separates paragraph operations from insert-content actions into distinct menus, and the Preferences dialog's page categories have been reordered
- **Status bar tooltips** - The status bar now displays custom hover tooltips
- **Chrome border contrast** - Control and chrome borders are now derived independently from the chrome background instead of reusing the code-border color, fixing overly-faint borders on light themes; code blocks keep their existing border styling

### Fixed
- **Cursor after Enter at a trailing heading** - Pressing Enter at the end of a heading that is the last block in the document now leaves the caret in the newly created empty paragraph, instead of jumping back into the heading

## [0.5.2] - 2026-07-05

### Added
- **Drag a file from the sidebar into the editor to insert a link** - Dragging a file from the file tree onto the rendered page or the source editor inserts a markdown link at the drop position, e.g. `[notes.md](notes/notes.md)`. Image files insert as inline images (`![alt](...)`); folders keep their existing "open as sidebar root" behavior. The target path is resolved relative to the current document's directory when the file lives inside it (portable across folder moves), otherwise absolute, with native separators. Only drags that originate in Muffin's file tree insert a link; external `file://` drops keep the prior open-as-document behavior. As part of this change, dropped images now also land at the drop position instead of the stale caret

### Changed
- **Inline rename / new file / new folder in the sidebar** - The right-click Rename, New File and New Folder actions no longer pop a modal dialog. The filename becomes an in-place editable field (basename selected, Windows-Explorer style); a new file or folder appears as a fresh row pre-filled with `Untitled.md` / `New Folder`. Enter or clicking away commits, Escape cancels. A name that collides with an existing sibling (case-insensitive on Windows/macOS) keeps the editor open with a non-modal inline error instead of rejecting silently, and a case-only rename like `a.md` → `A.md` now works instead of failing

> Note: link targets use native path separators (backslash on Windows). A path segment that starts with ASCII punctuation right after a separator (for example `dir\.gitignore`) is shortened by CommonMark's backslash-escape rule; rename or use forward slashes for such paths if a renderer mis-parses the link.

## [0.5.1] - 2026-07-04

An internal-architecture release. No user-visible behavior changes — every edit is behavior-preserving and gated by the full test suite — but the largest source files have been decomposed into focused modules for navigability and future maintenance.

### Changed
- **CSS theme mapper decomposed** - The 2461-line theme mapper is split into focused modules: `CssValueParser` (colour/length/gradient value parsing — the shared chokepoint), `CssSelectorAnalysis` (selector parsing), and `CssDecorationExtractor` (pseudo-element / hover / animation extraction). It is now 1346 lines, and every colour and length resolution has a single source of truth. The HTML inline-style resolver now shares the same parsing path
- **Editor view decomposed** - The 2012-line editor view is split into a paint module (`EditorViewPaint`) and a viewport / scroll / coordinate module (`EditorViewViewport`), leaving the core file to event handling and state
- **Input controller decomposed** - The 1982-line input controller is split into auto-pair, smart-punctuation, emoji-autocomplete, and block-removal modules, isolating each editing feature behind its own translation unit
- **Math parser and builder decomposed** - The LaTeX function-command switches (`parseFunction`'s 594-line switch and `buildNode`'s inline cases) are now per-command handler methods behind a thin dispatch, so each `\command`'s parse/build logic is independently navigable
- **Per-type block paint** - `BlockLayout::paintSelf` is now a thin dispatch over `paintInlineBlock` / `paintBlockQuote` / `paintMathBlock` / `paintHtmlBlock` / `paintThematicBreak`
- **Unified block-removal path** - The `tryRemove*` block-deletion handlers share a single parameterized skeleton (`removeTopLevelBlock`), removing roughly 500 lines of duplicated structure
- **Single performance-probe header** - Five duplicated `PerfTimer` RAII probes across the codebase are consolidated into one `diagnostics/ScopedPerfProbe` header
- **Drag-selection state enum** - The drag-selection boolean pair is replaced with an explicit `Idle` / `Pending` / `Dragging` state enum
- **Named render metrics** - The root-em (16px) and line-height factor (1.16) magic numbers are now named constants (`kRootEmPx`, `kLineHeightFactor`) shared across the render layer
- **Iterative CSS descendant traversal** - The `:has(...)` descendant tag collection now uses an iterative depth-first walk, extending the earlier sibling-chain stack-overflow fix to deeply nested documents

## [0.5.0] - 2026-06-30

### Added
- **CSS computed-style engine** - A real computed-style cascade now resolves CSS values for rendered elements, adding `calc()` expressions, `conic-gradient()` backgrounds, `text-shadow` (offscreen blur composite), a `filter` suite (blur and color filters), per-code-point `text-transform`, and text-decoration color/style - so imported CSS themes that rely on these properties now render at full fidelity
- **Focus animation and structural selectors** - Themes can now use `:focus` (with a smooth blend against hover), sibling and general-sibling combinators (`+`, `~`), and structural pseudo-classes (`:first-child`, `:nth-child(an+b)`, `:has(tag|.class)`) via a real-tree matcher; themes without structural rules keep the fast load-time prototype path
- **Heading auto-numbering** - CSS `counter()` on headings (e.g. phycat's `counter(h1)`) now renders as real numbers instead of literal text; a counter-reset/increment state machine runs on full and range rebuilds and is reused on single-block edits so the heading outline never shifts
- **Thematic-break editing experience** - Editing around a `---` thematic break now stays smooth and seamless, with stable selection and layout through insert and delete gestures, including next to nested containers
- **Animated loading overlay** - Asynchronous document loads now show an animated overlay instead of a bare "Loading…" paint
- **data: URI images** - Inline `data:` URI images are now decoded and rendered
- **HTML export theme embedding** - Export to HTML (styled) now embeds the active theme's CSS, recursively inlining local `@import` sheets so multi-file themes export with their full styling
- **Pandoc auto-detect** - The export and import pipeline now auto-detects a system Pandoc installation and resolves its path more robustly
- **Disabled-state theme colors** - Themes can declare disabled-state color tokens, and chrome color derivation now fills them

### Changed
- **PieceTable text storage** - The document text buffer is now a zero-copy PieceTable, eliminating full-buffer copies on every edit
- **Large-file performance and stability** - Opening and editing very large files (tens to hundreds of MB) is now dramatically faster and no longer crashes. Fixes include a stack overflow in the CSS sibling-chain traversal, an O(n²) structural-cascade rebuild on flat block lists, O(document) marker and cursor-resolution scans on every keystroke, per-block registry reads in the layout-estimate loop, and major memory reductions during parse (freeing the UTF-8 and cmark trees as soon as they are consumed). Undo on a huge document dropped from roughly 20 seconds to milliseconds
- **Theme and render refactor** - Consolidated theme parsing and rendering, with element box geometry (margin, padding, border, radius, fit-content) now single-sourced from element styles instead of duplicated across spacing fields

### Fixed
- **Inline image offset under CSS line-height** - Inline images no longer draw offset from their line under themes that set a custom `line-height`
- **`content: none` rendered as literal text** - Pseudo-elements declaring `content: none` or `normal` no longer paint the word "none"
- **`rem` unit resolution** - `rem` now resolves against the root font size rather than the body font size, fixing oversized text in themes such as pixyll
- **Lazy-promote layout gap** - Promoting an off-screen block into view no longer snaps its spacing gap once on the first click
- **Undeclared table background rendered black** - Tables in themes without an explicit background color (e.g. Whitey) no longer render solid-black header and stripe rows; undeclared backgrounds fall back to transparent over the page
- **Nested-blockquote trailing empty paragraph** - Pressing Enter inside a nested blockquote now produces a visible, editable empty line instead of the caret vanishing
- **Editor-only CSS hacks leaking** - Editor-only CSS hacks carried by imported themes (e.g. `pre.md-meta-block`) no longer leak into code fences and inflate their height
- **CSS cascade leaking non-inherited properties** - Parent padding, margin, and border no longer leak into children; only inherited and custom properties propagate down the tree
- **CSS hex-alpha color byte order** - `#RRGGBBAA` colors are now read in the correct byte order (previously read as `#AARRGGBB`, turning pale low-alpha colors bright)
- **Async open parse/edit race** - Keystrokes typed while an asynchronous parse is in flight no longer clobber the document being loaded; the input pipeline now gates on parse-in-progress
- **Local-edit top-level block handling** - Editing near non-editable top-level blocks no longer corrupts the live tree or triggers a full re-parse
- **macOS build** - Fixed a default-argument compile error in `BlockLayout::paint`

## [0.4.1] - 2026-06-24

### Fixed
- **Image links render as clickable images** - An image wrapped in a link (`[![alt](image)](url)`) now displays the image inline and opens the link on click, instead of collapsing to the alt text styled as a plain link. Link formatting is now applied as a separate attribute that composes with any nested inline content: inside a link, images load, inline code keeps its background, and inline math keeps its styling

## [0.4.0] - 2026-06-24

### Added
- **CSS-based built-in theme system** - The five built-in themes (GitHub, Newsprint, Night, Pixyll, Whitey) are now authored as CSS files and loaded through a `CssThemeMapper` that converts selectors to theme tokens; CSS-format themes can be imported alongside JSON user themes, with custom line-height, heading colors, margins, and document-card rendering with shadows
- **Break on single newline** - A new Markdown rendering preference renders a single line break as an actual line break rather than joining lines, applied consistently across the rendered view, HTML export, and Pandoc export, while leaving the saved source as soft breaks
- **`<br>` editing** - All three `<br>` variants (`<br>`, `<br/>`, `<br />`) are now handled uniformly in length calculation, table-cell editing, plain-text generation, and inline projection, so hard line breaks render and edit correctly
- **HTML block empty-content fallback** - HTML blocks that render no visible content (only scaffold tags or whitespace) now fall back to showing the syntax-highlighted source instead of a blank block
- **Typography alignment and font styles** - Themes can now control text alignment, font weight, and italic styling; the Night theme gained its own cursor resources, fonts, and styles, and heading decoration drawing was refined
- **Windows ARM64 installer** - Cross-architecture MSI packaging driven by a new `MUFFIN_MSI_ARCH` cache variable, with a Windows ARM64 build added to CI and the release workflow (the Conan cache key is now architecture-aware to prevent cross-arch corruption)

### Changed
- **Block-relative offset model** - MarkdownNode descendant offsets are now stored relative to their top-level block and resolved to absolute on read; local edits shift only the top-level block's range instead of recursively walking descendants, fixing inline-projection offset drift and cutting per-edit cost
- **Typing performance** - Added a typing performance benchmark and instrumentation timers across the edit pipeline (visible under the `muffin.perf` log category); local-edit lazy-marker processing no longer builds a full document copy, and the markdown text buffer pre-reserves growth capacity to reduce per-edit allocation and copying
- **Incremental sidebar and index refresh** - Outline refresh is now debounced for local edits, and both the line-start offset cache and the document node index update incrementally instead of rebuilding on every keystroke
- **Inline math source retrieval** - Refactored to read the TeX source directly from the projection span instead of recomputing, and table column-width calculation now accounts for a span's maximum visual line advance
- **UTF-8 string construction** - All hardcoded UTF-8 byte sequences are now built via `QString::fromUtf8` instead of `QStringLiteral`, avoiding cross-compiler portability pitfalls (correct on MSVC, garbage on GCC/Linux)
- **libavif build** - Replaced the Conan `libavif` package with the AV1 decoder `dav1d` and a vendored libavif built from source, avoiding the unreachable libyuv dependency; the Conan cache workflow was split into restore/clean/save phases to reduce cache size and avoid cache-over-limit failures

### Fixed
- **Thematic break deletion next to nested containers** - Backspace/Delete can now remove a thematic break (`---`) even when the adjacent editable block is nested inside a blockquote or list; rule handlers now climb to the next block in document order instead of stopping at the container boundary
- **Spurious empty paragraphs and spacing** - Rewrote virtual-empty-paragraph insertion to count actual blank lines in the gap rather than relying on line arithmetic (cmark-gfm under-reports end lines for math and HTML blocks), eliminating false empty paragraphs after display-math and HTML blocks and the extra blank space between paragraphs
- **Rem unit and paragraph spacing** - Added root-relative-px (`rem`) computation in the CSS theme mapper and adjusted paragraph spacing calculation to remove inter-paragraph gaps; non-tail blocks are no longer misjudged as a block-tail area on click
- **Code border color** - Themes without an explicit code-border color now derive a soft border instead of falling back to pure black
- **avif/dav1d static linking** - MuffinUi now explicitly links `dav1d::dav1d`, resolving undefined-symbol errors when libavif was built statically without merging Conan's dav1d dependency

## [0.3.0] - 2026-06-20

### Added
- **Unified theme system** - A single `ThemeDefinition` data structure now drives every styling surface, replacing four parallel hardcoded systems. The document theme and the chrome (window) theme are described by one definition, and a `ChromeStyleSheet` generator produces the application QSS from theme tokens instead of string literals
- **Custom theme import** - Load user-authored themes from `AppDataLocation/themes/*.json` on startup; `ThemeManager` scans the folder and lists built-in and imported definitions together
- **Dynamic Theme menu** - The Theme menu is now enumerated live from the available definitions, so imported themes appear immediately alongside the built-ins, with an Import-Theme action reachable from both the menu and the Appearance preferences page
- **Open theme folder** - Quickly jump to the user themes directory to add or edit custom theme files
- **Serif body typography** - Themes can opt into a serif body font via a `serifBody` flag; the built-in Pixyll theme is now a serif theme, and Whitey's palette was softened for a gentler look
- **HTML render theming** - HTML blocks now render against a full `HtmlColorPalette` derived from the active theme, so embedded HTML adopts the document's colors instead of hardcoded values
- **Smart punctuation** - Input-side conversion of straight quotes, dashes, and ellipses into their typographic forms, plus a display-only render-time conversion that leaves the Markdown source untouched
- **Smart punctuation controls** - A Markdown preferences section and Math Tools menu commands to toggle smart punctuation behavior
- **Math Refresh All** - A global command (under the Math Tools submenu) that re-renders every visible math formula at once

### Changed
- **Full theming refactor** - The sidebar, preferences dialog, and all chrome widgets were rewired to follow the active theme colors, removing the last hardcoded color values and the old static theme-switching code paths
- **Unicode punctuation remapping** - Punctuation is remapped during parsing so that smart quotes and dashes no longer break Markdown syntax recognition

### Added
- **Quick Open** - Fuzzy file opener for the workspace folder, surfacing recently used and recently modified files for fast switching
- **Multi-format export** - File → Export to PDF (native renderer), HTML and plain HTML (native serializer), plus Word, ODT, RTF, ePub, LaTeX, MediaWiki, RST, Textile, and OPML via an external Pandoc process
- **Import via Pandoc** - Convert documents from other formats into Markdown through File → Import
- **File operations** - Move, delete, reveal in file manager, reopen-with-encoding, save-all-open-files, and show-in-sidebar commands for the current file
- **Image insertion policy** - A centralized system unifying image insertion across paste, dialog, and drag-and-drop with six configurable actions (no action, copy to `./`, copy to `./assets`, copy to `./$(filename).assets`, upload, copy to a custom folder), honoring front-matter upload overrides and configurable relative-path, leading-slash, and URL-escaping formatting
- **Custom-command image upload** - Upload images via a configurable external command (a second QProcess subsystem), parsing the returned stdout lines as image URLs
- **Bundled PNG and JPEG decoders** - PNG and JPEG are now decoded by bundled static libpng and libjpeg instead of Qt's image plugins, so images load reliably even in Qt builds shipped without `qjpeg`/`qpng`
- **Custom-drawn status bar** - A fully self-painted status bar themed from the active render theme, with a click-to-open document statistics popup (words, characters, lines, reading time, and selection count) and an inline spell-check language quick-switcher
- **Code block indent, dedent, and copy-content commands** - Code Tools actions to indent or dedent a selection or the whole block by line, and copy the raw block content
- **Refreshed About description** - Updated the Help → About blurb to accurately reflect the current feature set

### Changed
- **Chrome font hinting** - UI text (menus, status bar, dialogs) now uses vertical-stroke hinting for smoother anti-aliasing, bringing the rendered chrome closer to native application text
- **Code block indent logic** - Refactored code-block indent handling and removed the Shift+Tab indent configuration
- **Image copy command IDs** - Unified the image copy command id naming

### Fixed
- **HTML block source view wrapping** - Clicking an HTML block to edit its source once again soft-wraps the source text; a regression had tied it to the "Code Blocks Auto Wrap" setting, causing the reserved layout height (wrapped) to disagree with the painted text (clipped, non-scrolling overflow)
- **Local JPEG and PNG images** - Markdown and HTML images referencing local `.jpg`/`.png` files now render reliably regardless of Qt's image-plugin availability
- **HTML `<img>` with Windows drive-letter paths** - `<img src="C:/...">` is no longer rejected as an unsafe URL scheme by the sanitizer
- **Paste Plain command** - The Paste Plain action is no longer permanently disabled
- **Image menu** - Removed a duplicate "Copy Image" menu mount and enabled the image global-settings command

## [0.2.7] - 2026-06-19

### Added
- **Render-mode context menu** - Right-click in the rendered view opens a context-aware menu for text, links, images, and tables, with dedicated "Open Link" and "Copy Link Address" commands
- **Draft recovery** - A new draft recovery system restores unsaved documents after a crash or an unsaved exit
- **Outline folding** - The sidebar outline can now collapse and expand heading subtrees, toggleable from the preferences
- **List and alert operations** - Insert GitHub-style alert blocks, toggle task list item status, and indent/outdent list items via the paragraph commands
- **File drag-and-drop** - Drag-and-drop now accepts folders, Markdown files, and other importable files in addition to images
- **Autosave** - Automatic periodic saving and save-on-exit options to protect unsaved work

### Changed
- **Table toolbar orientation** - The table toolbar now switches between horizontal and vertical layout automatically, preferring a position above the table and falling back to the left sidebar when space is constrained

### Removed
- **Advanced debug settings card** - Removed the advanced debug settings card from the General preferences page

### Fixed
- **Table insertion position** - Inserting a table now places it after the cursor's current block instead of always appending it to the end of the document
- **Cursor disappearing on empty blockquote** - Typing a blockquote into an empty block no longer loses the cursor; empty blockquotes are demoted to paragraphs during parsing so the cursor always has a place to land

## [0.2.6] - 2026-06-19

### Added
- **Subscript and superscript** - `~text~` subscript and `^text^` superscript syntax with parsing, serialization, and rendering, plus toggleable parse options in the Markdown preferences page
- **Highlight inline format** - `==highlight==` inline highlighting with full parse, render, and serialize support
- **GitHub-style alerts** - Blockquote alerts marked with `[!NOTE]`, `[!TIP]`, `[!WARNING]`, etc. now render as themed cards
- **Code fence horizontal scroll** - Non-wrapping code fences support horizontal scrolling via scrollbar drag and Shift+wheel, keeping the cursor within view
- **Code block line numbers** - Code blocks now display line numbers in the gutter
- **Code block Shift+Tab dedent** - Shift+Tab now dedents the selected lines across a code block
- **Image zoom and conversion** - Resize images via `style="zoom:N%"` and convert between Markdown image syntax and HTML `<img>` tags
- **Markdown preferences system** - A unified Markdown parse-options panel controlling smart punctuation, list style, code block indent, strict mode, and the new subscript, superscript, and highlight extensions
- **Restore last file on startup** - When launched without arguments, the app reopens the most recently used file instead of a blank document

### Changed
- **Source editor theming** - The source editor's colors are now derived from the active render theme and update live on theme switch; hardcoded color values were removed and the gutter/current-line highlighting was unified with the theme
- **Viewport anchor stability** - Replaced slot-index anchoring with a NodeId-based anchor behind a unified `ScopedViewportPin` RAII primitive that pins every layout-mutation path, keeping the view steady across block refreshes, range refreshes, full re-layouts, and gutter realignment
- **Document layout lazy loading** - `DocumentLayout` now builds lazily and renders only visible blocks, with visible-block refresh APIs that avoid full rebuilds on large documents
- **Parse and document-build performance** - Definition-block tree traversal reduced from O(M*N) to O(M+N) with caching for missing-definition inserts, plus independent performance timers for parse and `setMarkdownText`

### Fixed
- **Scroll jumping on inline marker reveal** - Revealing inline markers and promoting blocks no longer causes the viewport to jump
- **Math parse toggle** - The math formula parse switch now correctly takes effect when changed in preferences
- **Inline cursor hit range** - Corrected the cursor hit-test range logic for inline elements

## [0.2.5] - 2026-06-17

### Added
- **Spell checking** - Nuspell-powered spell checking with a global spell checker, an editor preferences panel to enable it and switch the dictionary language, misspelling underlines in both render and source modes, a right-click suggestion menu and ignore-word support, and bundled dictionaries for 11 languages (English, German, Spanish, French, Italian, Dutch, Polish, Portuguese (Brazil), Russian, Turkish, and Vietnamese)
- **Emoji autocomplete** - Emoji autocomplete system with a bundled emoji provider and a popup completer widget, enabled by default while typing
- **Configurable indent** - Default indent size selector (2/4/8 spaces) with an "Align Indent" option; the indent system was refactored to support configurable units and aligned indentation
- **Whole-line copy and cut** - The clipboard now copies or cuts the entire line when no text is selected
- **Copy as Markdown** - Option to copy the Markdown source when copying plain text
- **Block source preview** - The status bar can show the Markdown source of the current block element

### Fixed
- **Language switching heap corruption** - Menu translation no longer rebuilds menus on the `LanguageChange` event; it now updates menu text in place via `retranslateMenuTexts()`, avoiding heap corruption from freeing menu resources while Qt still has pending events
- **Inline projection offset mapping** - `InlineProjection` decoding now covers backslash escapes in addition to HTML entities, and splits text nodes so each plain-text segment keeps a 1:1 offset correspondence, fixing incorrect cursor and source position mapping for escaped punctuation and HTML entities

## [0.2.4] - 2026-06-16

### Added
- **In-app help viewer** - Quick Start, Markdown Reference, and Acknowledgements are now available from the Help menu in a built-in viewer that renders the documentation with the native Markdown engine, shows the localized version matching the current interface language, and supports back/forward navigation and cross-document links

## [0.2.3] - 2026-06-15

### Added
- **Table of contents insertion** - Insert a `[TOC]` table-of-contents marker via the insert menu
- **Editor multi-selection and navigation** - Paragraph/block selection, word selection, jump to document start/end and line start/end, and select-next-match, available in both render and source editors with menu shortcuts
- **Delete Range submenu** - Unified `deleteRange` deletion with delete-by-word, delete-by-format-block, delete-by-line, and delete-whole-block commands under a new Edit submenu
- **Thematic break editing gestures** - Backspace after a paragraph removes an adjacent trailing thematic break, delete before removes a leading one, with list-adjacency handling and full undo/redo support

### Changed
- **Ordered list marker alignment** - Ordered lists now indent content based on the widest item marker and right-align markers to that boundary, so multi-digit markers no longer overlap content and the cursor stays out of the marker area

### Removed
- **Emoji and symbols menu entry** - Removed the emoji and symbols menu item and its translations

### Fixed
- **Math block editing** - Unified math block source-range annotation, correct literal parsing (trimming stray leading/trailing newlines), and preservation of original newlines on edit
- **Backspace at trailing empty paragraph** - Backspace from the virtual trailing paragraph now collapses to the end of the last real block instead of doing nothing
- **Empty list item backspace** - Empty list items now merge into the preceding sibling on backspace instead of always outdenting (only outdenting when there is no preceding item), and no longer lose the cursor

## [0.2.2] - 2026-06-14

### Added
- **Automatic update checking** - The app now checks for new releases on startup (once per 24 hours) and notifies the user when an update is available; users can also check manually from the Help menu
- **Application icons** - Generated app icons (PNG/ICO/ICNS) embedded into the Windows `.exe`, macOS `.app` bundle, and runtime window icon across all platforms
- **Setext heading support** - Full Setext-style heading (`====`/`----`) parsing, serialization, and editing
- **LaTeX display math syntax** - `\[ ... \]` LaTeX-style math blocks are now parsed and rendered alongside the existing `$$` syntax
- **HTML underline rendering** - `<u>` inline HTML and HTML-block underline styling now render correctly
- **Virtual trailing paragraph cursor** - A virtual trailing paragraph at the end of the document can be focused and edited for smoother end-of-document cursor handling
- **Paragraph insertion around literal blocks** - Insert empty paragraphs before and after code and math blocks
- **Blockquote dedent on Enter** - Pressing Enter in an empty blockquote paragraph outdents the block instead of nesting deeper

### Changed
- **Heading rendering** - Simplified heading block rendering logic, removed heading-prefix rendering, and improved empty heading handling
- **Preferences UI** - Refactored the preferences dialog layout with unified styling and shared layout constants
- **Literal block cursor handling** - Reworked cursor handling for code, math, and other literal blocks, including merging literal blocks with following paragraphs
- **Pending block marker logic** - Unified the pending-block marker processing flow in the parser
- **List item editing** - Improved list item editing with cursor positioning and merging support for task list items
- **Blockquote line breaks** - Corrected line-break behavior and prefix handling inside blockquotes
- **Generalized naming** - Renamed editor-specific identifiers to a more generic editor style

### Fixed
- **Setext underline false positive** - Fixed standalone `-` being misdetected as a Setext heading underline in cmark-gfm

## [0.2.1] - 2026-06-11

### Added
- **Underline formatting** - Toggle underline format via toolbar button or keyboard shortcut
- **Strikethrough formatting** - Toggle strikethrough format via toolbar button or keyboard shortcut
- **Inline math formatting** - Toggle inline math formatting command from the format toolbar
- **HTML comment support** - HTML comments (`<!-- ... -->`) are now parsed and rendered in the editor
- **Format toolbar optimization** - Reformatted toolbar with improved grouping of text formatting actions

### Changed
- **Cursor format state query** - Refactored cursor format state detection logic for more reliable real-time formatting feedback
- **Chinese word segmentation** - Improved Chinese text word boundary detection for better cursor movement and selection
- **Heading block editing** - Optimized heading block editing and rendering logic for smoother editing experience
- **Page layout margins** - Adjusted page layout margins and content width for better readability

### Fixed
- **Qt TLS and network plugins** - Added Qt TLS and network information plugins to the distributable bundle for reliable remote image loading

## [0.2.0] - 2026-06-10

### Added
- **HTML block rendering** - Live HTML preview rendering within HTML blocks, with inline editing toggle; powered by lexbor (HTML parser) and yoga (flexbox layout engine)
- **Inline HTML rendering** - Common inline HTML tags (`<b>`, `<i>`, `<a>`, `<img>`, `<kbd>`, etc.) rendered inline in Markdown content via `InlineHtmlRenderer`
- **HTML table layout** - Full HTML `<table>` layout with caption, row/cell layout, column alignment, and cell spanning
- **`<pre>` tag support** - `<pre>` and `<pre-wrap>` white-space modes with dedicated text measurement and layout
- **HTML `<img>` as Markdown image** - HTML inline `<img>` tags (standalone or wrapped in `<a>`) are parsed and rendered as Markdown image spans
- **`<kbd>` tag rendering** - Keyboard shortcut styling with rounded background and monospace font
- **SVG image support** - SVG image rendering via Qt6Svg, with size detection and fallback decoding
- **Image placeholder icons** - Placeholder and broken-state SVG icons displayed during image loading and on load failure
- **Qt standard dialog translations** - `qtbase_*.qm` translation files bundled for localized standard dialog buttons (Save, Discard, Cancel, etc.) across 13 languages

### Changed
- **C++ standard upgraded to C++20** - All platforms and CI configurations now use C++20 (`gnu20` on Linux, `20` on Windows/macOS)
- **HTML style system** - Refactored style parsing with font family inheritance, percentage width/margin, border/radius, line-height, ordered list styles, and `<details>` collapse support
- **Image loading pipeline** - Local images fall back to custom `ImageDecoder` on Qt failure; remote HTTP/HTTPS images loaded asynchronously with caching
- **Icon resources consolidated** - Merged `image_icons.qrc` and `statusbar_icons.qrc` into unified `icons.qrc`
- **Qt translation auto-discovery** - CMake now searches multiple paths (Qt prefix, `QT_HOST_PATH`, `Qt6_DIR`, PySide6) for `qtbase_*.qm` files and auto-copies them
- **Inline projection selection refresh** - Pre-drag selection state preserved to fix selection display after drag operations

### Fixed
- **Text background color in HTML** - Fixed background color not being applied during inline text rendering
- **SVG image sizing** - Fixed local SVG images returning incorrect dimensions

## [0.1.6] - 2026-06-09

### Added
- **Math macros and symbols** - braket package macros (`\bra`, `\ket`, `\braket`, `\set`), stmaryrd symbols, and user-defined macro support
- **Wide character mapping** - Mathematical Alphanumeric Symbols (U+1D400–U+1D7FF) rendering with surrogate pair token merging and precomposed character NFD decomposition
- **CD environment** - `cd` commutative diagram environment parsing and rendering
- **equation environment** - `equation` environment support with optimized parser context breakpoint handling
- **\middle command** - Delimiter rendering with `\middle` command support
- **\imath/\jmath** - Dotless i and j math symbols
- **Context-sensitive \dots** - `\dots` macro now selects `ldots` or `cdots` based on context

### Changed
- **Math error nodes** - Error node generation refactored to match KaTeX behavior
- **Auto-link detection** - Improved inline node autolink attribute recognition
- **Text/math mode transitions** - Enhanced text mode and math mode conversion with more font commands
- **Unicode and ligature handling** - New Unicode character decomposition and ligature processing logic
- **Image menu translations** - Complete i18n for image context menu and new UI strings across all 14 languages

### Fixed
- **Arrow rendering** - Fixed renderer arrow drawing and empty node handling
- **Test ink border tolerance** - Adjusted ink border width test tolerance to 1.25 for cross-platform stability

## [0.1.5] - 2026-06-09

### Added
- **Image editing** - Insert local/network images, drag-and-drop upload, right-click image context menu, batch image processing, preview rendering, open image location, copy/move image files, and update image reference paths
- **Remote image loading** - Asynchronous remote image loading with caching via `ImageLoader`, powered by Qt Network; mixed local/remote image rendering in documents
- **WebP and AVIF image support** - Fallback decoding for WebP and AVIF formats via libwebp and libavif when Qt's native image loader doesn't support them
- **Image block preview** - Active image spans show a large preview below the inline text; inactive images render inline
- **Always-on-top view** - View → Always on Top option (Ctrl+Shift+F) with state persistence
- **macdeployqt auto-discovery** - CI workflow step to locate `macdeployqt` from Conan cache and pass it via `MUFFIN_MACDEPLOYQT` cache variable

### Changed
- **Project structure** - Migrated headers from `app/` to `document/` and `projection/` directories; added `EditorContextHolder`, `MainWindowActionBinder`, `MainWindowSignalBinder`, and `RenderCommandFacade` to decouple responsibilities
- **NodeIndex** - Rewritten to manage block nodes in document order
- **MathLayoutResult overflow clipping** - Improved clipping logic for overflow cases
- **Inline layout traversal** - Fixed traversal logic for mixed content blocks

### Fixed
- **Square root and array math rendering** - Adjusted radical yOffset and SVG drawing area to match KaTeX output; refactored array rendering with VList wrapping for correct border/ink box alignment
- **Null pointer checks** - Unified null checks using new `EditorContext` helper methods across multiple call sites
- **macOS DMG build** - Fixed `macdeployqt` not found by adding Conan cache search with `MUFFIN_MACDEPLOYQT` cache variable fallback

## [0.1.4] - 2026-06-08

### Changed
- **EditorContext** - Introduced unified `EditorContext` struct to encapsulate all core editor context objects, replacing scattered `setDocumentSession` and other individual setters with a single `setContext` interface across all controllers
- **Inline source range model** - New `InlineRange` and `InlineSourceRanges` structs for managing inline node source positions; rewrote `InlineProjection` and `CmarkNodeAdapter` to use precise inline source range annotations with markdown caching
- **Action update consolidation** - Merged multiple per-action update functions into a single `updateContextActions` method
- **Input controller literal editor management** - Migrated literal editor pointers from `InputController` members to `EditorContext` hash table, removing redundant attach/setter interfaces
- **Edit transaction merging** - Added text delta merging, cursor update, and mutable access interfaces to `EditTransaction`; implemented undo stack transaction coalescing with max depth limit
- **LiteralBlockUtil** - New utility class for preview generation and front matter insertion
- **SourceRangeUtil** - Extracted common utility functions (line-to-offset, list marker parsing, main paragraph lookup) from scattered controllers into a shared utility
- **MathDimension** - Extracted size conversion logic from `MathParser`/`MathParserEnvironment` into a standalone module with unified unit handling
- **Paragraph and stylize controller refactoring** - Rewrote cursor offset conversion logic using the new source range model

### Fixed
- **CI release workflow PATH** - Fixed `cmake: command not found` on Linux and macOS by replacing `env: PATH:` override (which resolved to empty) with shell-level conditional PATH modification
- **Inline projection text matching** - Improved tolerance for non-standard or repeated inline node patterns in projection matching
- **Editor refresh dirty block loss** - Fixed editor refresh logic to preserve dirty blocks and avoid update loss
- **Word count duplicate definition** - Removed duplicate `countWords` function definition

## [0.1.3] - 2026-06-08

### Added
- **Footnote and link definition blocks** - Full support for footnote definitions (`[^id]: text`) and link reference definitions (`[id]: url "title"`) with rendering, editing, insertion commands, and deletion
- **Heading badges** - Visual H3–H6 level badges painted on the left side of headings for quick hierarchy identification
- **Document printing** - Print the current document via File → Print (Ctrl+P), powered by Qt PrintSupport
- **Table copy and format** - `copyCurrentTable` and `formatCurrentTableSource` commands for copying and reformatting table Markdown source
- **Insert Table dialog** - Dialog for inserting a new table with configurable row and column count
- **Table submenu** - Dedicated Table submenu in the Edit menu with keyboard shortcuts for table operations

### Changed
- **Definition block parsing and serialization** - Rewrote definition block (link references, footnotes) token model with syntax/editable slot separation, multi-line footnote support, and format-preserving serialization
- **Hit testing for definition blocks** - Token-based hit testing for precise cursor positioning and interaction within definition blocks
- **Table header defaults** - Default table headers are now empty strings instead of "Header"
- **Table theme colors** - Adjusted table header background colors across all built-in themes (GitHub, Newsprint, Night, Pixyll, Whitey)
- **Heading badge vertical centering** - Fixed badge vertical alignment calculation

### Fixed
- **macOS macdeployqt lookup** - Fixed Qt tool discovery on macOS by traversing upward from the framework library to find the Qt installation prefix
- **Placeholder text translation context** - Fixed placeholder text using incorrect translation context
- **File menu print action** - Corrected print action parameters and removed extraneous boolean argument
- **Removed stale menu binding** - Removed obsolete `document_list` menu item binding, unified to `file_tree`

## [0.1.2] - 2026-06-07

### Added
- **Replace submenu** - Edit → Find and Replace submenu with separate Find (Ctrl+F), Replace (Ctrl+H), Find Next (F3), and Find Previous (Shift+F3) actions
- **Render-mode find improvements** - Find now searches the entire Markdown document with wrap-around support and cursor position tracking across consecutive searches
- **Replace bar UI** - Replace row in the find bar with Replace and Replace All buttons, toggled by the Replace menu action
- **Dynamic language switching for find bar** - FindBarWidget immediately updates all button texts and placeholders when the application language changes

### Changed
- **FindBarWidget i18n architecture** - Extracted all `tr()` calls into a dedicated `retranslateUi()` method with `changeEvent()` override for `QEvent::LanguageChange`
- **lupdate namespace context fix** - Fixed `lupdate` context name generation across 17 `.cpp` files by replacing `namespace muffin { }` wrapping with fully qualified `muffin::ClassName::method()` definitions, ensuring runtime translation context matches the generated `.ts` context
- **Translation files updated** - All 14 language `.ts` files updated with correct `muffin::` prefixed contexts and complete Find/Replace string translations

## [0.1.1] - 2026-06-07

### Added
- **Link hover cursor** - Mouse cursor changes to pointing hand when hovering over inline links, reference links, and autolinks in the rendered view
- **Ctrl+Click link navigation** - Ctrl+Left-click on any link (inline `[text](url)`, reference `[text][ref]`, autolink `<url>`) opens it in the system browser via `QDesktopServices::openUrl()`
- **Line break menu** - Edit → Line Breaks submenu with Windows (CRLF) / Unix (LF) radio selection, controlling the line ending style used when saving files
- **Trailing newline on save** - Optional "Ensure Trailing Newline on Save" checkbox in the Line Breaks submenu, ensuring saved files always end with a newline character
- **Changelog menu action** - Help → Changelog now opens the GitHub changelog page in the browser

### Changed
- **File save pipeline** - Removed `QIODevice::Text` flag from file I/O; line endings are now explicitly controlled by the user's Line Breaks preference instead of platform-dependent Qt translation
- **File read pipeline** - All line endings are normalized to LF on load, regardless of the file's original line ending style
- **Typewriter mode scrolling** - Extended scroll bar range when typewriter mode is enabled, allowing the cursor to be vertically centered even in blank or short documents
- **Preferences dialog** - Restructured into multi-page layout with Files, Editor, Image, Markdown, Export, Appearance, and General pages

### Removed
- **"What's New..." menu item** - Removed from the Help menu
- **"Include beta updates" checkbox** - Removed from the General preferences page

### Fixed
- **Typewriter mode in short documents** - Fixed cursor not centering vertically when the document is shorter than the viewport

[0.1.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.0

### Added
- **WYSIWYG Markdown editor** - Single-pane editing with live rendered output, keeping Markdown as the source of truth
- **Source mode** - Toggle between rendered and source code editing views with cursor position synchronization
- **Focus mode (F8)** - Dim all blocks except the cursor's active block to 35% opacity for distraction-free writing
- **Typewriter mode (F9)** - Keep the cursor vertically centered with smooth animated scrolling using `QPropertyAnimation` with `OutCubic` easing
- **Syntax highlighting** - Code block syntax highlighting powered by tree-sitter with support for 20+ languages (C, C++, Python, JavaScript, TypeScript, Go, Rust, Java, Ruby, C#, Bash, HTML, CSS, JSON, YAML, TOML, Lua, PHP, XML, Objective-C, QML, PowerShell, INI, Markdown)
- **Math rendering** - LaTeX math formula rendering via KaTeX with dual-pane edit/preview layout
- **Editable tables** - Inline table editing with resize, column alignment, row/column insertion, and delete operations
- **Editable code blocks** - Inline code block editing with language selection via tree-sitter-powered autocomplete
- **Editable HTML blocks** - Inline HTML block editing
- **Front Matter support** - YAML front matter parsing and rendering
- **Document outline sidebar** - Navigate document headings via an outline panel
- **File tree sidebar** - Browse and open files from a folder tree panel
- **Multi-format copy** - Copy content as Markdown, HTML, or plain text
- **Find and replace** - Search and replace bar with regex support
- **Block movement** - Move paragraphs up and down with keyboard shortcuts
- **Paragraph commands** - Toggle block types (heading levels, code, formula, etc.) via paragraph menu
- **Appearance settings** - Preferences panel for theme, font size, zoom, status bar visibility, focus mode, and typewriter mode
- **Built-in themes** - GitHub, Newsprint, Night, Pixyll, and Whitey color themes
- **Internationalization** - Multi-language UI support with English, Simplified Chinese, Japanese, Vietnamese, French, Spanish, and Russian translations
- **Status bar** - Parse time, cursor position, and word count display with sidebar and source mode toggle buttons
- **Installer packages** - Official installers for Windows (MSIX) and macOS (DMG)
- **CI/CD pipeline** - Cross-platform GitHub Actions workflow for building and testing on Windows, macOS, and Linux

### Changed
- **Incremental layout refresh** - Optimized document re-rendering to only refresh changed top-level blocks instead of rebuilding the entire layout
- **Viewport-aware re-layout** - Adaptive layout rebuilding based on viewport position for smooth scrolling performance
- **Text delta editing** - Replaced full-text replacement with incremental text delta updates for efficient editing
- **Node snapshot cursor remapping** - Cursor position preservation across undo/redo operations using snapshot-based remapping
- **Inline projection** - Replaced `InlineSourceMap` with `InlineProjection` for accurate source offset mapping between rendered and source views
- **Source cursor synchronization** - Bidirectional cursor position sync when switching between rendered and source views
- **Table editing refactoring** - Rewrote table cell editing to preserve rich text formatting during edits
- **List marker rendering** - Restructured list marker rendering with dedicated marker type management
- **Source editor replacement** - Replaced plain text source editor with a custom syntax-highlighted component
- **Font handling** - Refactored cross-platform font selection with adaptive fallback chains
- **Code block and table toolbar** - Refactored language editor and table toolbar into standalone components
- **Editor controller decomposition** - Split monolithic editor controller into focused sub-controllers (block, inline, table, math, code, HTML, stylize)
- **Input controller and math parser** - Restructured input handling and math parsing for better separation of concerns

### Fixed
- **Table cell deletion** - Fixed deletion inside table cells incorrectly removing Markdown syntax markers
- **Table cell selection** - Fixed text selection and serialization logic within table cells
- **Heading block boundaries** - Fixed backspace and delete key handling at heading block edges
- **Empty block creation** - Fixed empty paragraph creation at document boundaries
- **Code block indentation** - Fixed Tab key behavior at non-starting positions in list items
- **Backtab in blocks** - Properly handle Shift+Tab in code, math, and HTML blocks
- **List indentation** - Fixed list item indent/outdent logic
- **Cross-platform build** - Added `libxcb-util-dev` dependency for Linux CI and offscreen rendering environment for macOS tests

[Unreleased]: https://github.com/jstzwj/Muffin/compare/v0.7.21...HEAD
[0.7.21]: https://github.com/jstzwj/Muffin/compare/v0.7.20...v0.7.21
[0.7.20]: https://github.com/jstzwj/Muffin/compare/v0.7.19...v0.7.20
[0.7.19]: https://github.com/jstzwj/Muffin/compare/v0.7.18...v0.7.19
[0.7.18]: https://github.com/jstzwj/Muffin/compare/v0.7.17...v0.7.18
[0.7.17]: https://github.com/jstzwj/Muffin/compare/v0.7.16...v0.7.17
[0.7.4]: https://github.com/jstzwj/Muffin/releases/tag/v0.7.4
[0.7.3]: https://github.com/jstzwj/Muffin/releases/tag/v0.7.3
[0.7.2]: https://github.com/jstzwj/Muffin/releases/tag/v0.7.2
[0.7.1]: https://github.com/jstzwj/Muffin/releases/tag/v0.7.1
[0.7.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.7.0
[0.6.6]: https://github.com/jstzwj/Muffin/releases/tag/v0.6.6
[0.6.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.6.0
[0.5.5]: https://github.com/jstzwj/Muffin/releases/tag/v0.5.5
[0.5.4]: https://github.com/jstzwj/Muffin/releases/tag/v0.5.4
[0.5.3]: https://github.com/jstzwj/Muffin/releases/tag/v0.5.3
[0.5.2]: https://github.com/jstzwj/Muffin/releases/tag/v0.5.2
[0.5.1]: https://github.com/jstzwj/Muffin/releases/tag/v0.5.1
[0.5.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.5.0
[0.4.1]: https://github.com/jstzwj/Muffin/releases/tag/v0.4.1
[0.3.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.3.0
[0.2.8]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.8
[0.2.7]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.7
[0.2.6]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.6
[0.2.5]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.5
[0.2.4]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.4
[0.2.3]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.3
[0.2.2]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.2
[0.2.1]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.1
[0.2.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.2.0
[0.1.6]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.6
[0.1.5]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.5
[0.1.4]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.4
[0.1.3]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.3
[0.1.2]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.2
[0.1.1]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.1
[0.1.0]: https://github.com/jstzwj/Muffin/releases/tag/v0.1.0
