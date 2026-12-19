# FONT16 — typography architecture and persistence investigation

**Outcome: `FONT16_ARCHITECTURE_BLOCKED`.** This is a partial source audit, not a completed system-wide inventory or a cross-process persistence qualification. No production changes or guest execution were made. The remaining source, media, candidate, coordinator and guest work below is mandatory before acceptance. The accepted FONT15 minimum-size gate remains unchanged.

## Repository and preservation

At investigation start, branch `FONT_SUPPORT` was at `626cbe2f7eb9da82c6be5bb51e37328b61a2cbe7`, the accepted FONT15 commit. The tracked, staged and untracked worktree was clean; `origin/FONT_SUPPORT` locally pointed at the same commit. A live remote ancestry check did not complete and was stopped; no claim is made about the live remote. `git fsck --connectivity-only` reported a dangling blob and no connectivity error; the acceptance commit is an ancestor of HEAD. No reset, clean, stash, switch, merge, fetch, or push was performed. Existing artifacts were not modified. The initial ignored-file listing returned no entries. A broad search for nested instructions was stopped before completion; only the workspace and parent root instruction-file checks were completed, and neither found AGENTS.md. Nested instructions must be checked before future edits in their scope.

FONT15 reports acceptance of the 560×360 outer Settings window, 122/122 safety tests, and a 24-file candidate manifest. That is historical evidence, not a new FONT16 candidate verification or persistence acceptance.

## Observed rendering boundaries

- `kernel/core/include/kernel/font_contract.h` defines `FontBackend`, stable `FontId`, generation-checked `FontHandle`, size, metrics, glyph lookup/rasterization, text measurement and drawing. Bitmap and TrueType are registered through that contract. `FontTrueTypeLoadMemory`/`FontTrueTypeLoadFile` copy validated bytes into manager-owned bounded storage. Backend context and metadata are borrowed for registration lifetime; the unregister callback runs under the manager lock and cannot re-enter it. The manager has four slots, a built-in bitmap face, 4096-byte text bound, and reports errors and fallback explicitly.
- `font_truetype_loader.cpp`, `font_truetype.cpp`, and `font_truetype_raster.cpp` implement loading, metadata and rasterization; `font_bitmap_backend.cpp` implements the bitmap provider. `font_glyph_cache.cpp` provides bounded grayscale glyph cache statistics and reset. `font_text_layout.cpp` and the contract drawing/measurement functions are the places to establish precise common layout semantics before migration. Do not assume all legacy measurement uses these rules.
- `desktop_system_font.cpp::draw_system_text` obtains selection render state, metrics and a grayscale XRGB8888 draw, converting top y to baseline using ascent. It falls back to `desktop_font.cpp::draw_text` on failure. `desktop_font.cpp::draw_text` uses `SystemFont` atlas drawing at scale 1 and its own fixed glyphs otherwise. `SystemFont` in `system_font.h/.cpp` is a separate bitmap-atlas API with roles, metrics and scaling. Notably the two headers declare different `gxos::gui::FontSize` types: integration must resolve this source compatibility issue without changing existing ABI silently.
- `kernel_apps.cpp::appDrawText` uses fixed glyphs and fixed advance. Navigator's local adapter uses `SystemFont` atlas metrics/scaling. `kernel_compositor.cpp::KernelCompositor::drawText` is another separate path. A call to the selected-font renderer cannot be inferred from the existence of a preview. Exact call sites and propagation need further audit, including any outside `kernel/core`.
- `system_font_selection.cpp` owns discovery, identity, selected handle and size, and candidate lifecycle. `SystemFontSelectionApply` notifies the desktop when selection changes or persistence/rollback fails; scope of invalidation and impact on already-open windows remain to be verified. Explicit face selection exists within the kernel font manager; application ABI exposure is not established.

## Surface inventory (incomplete)

| Surface | Evidence / present path | Disposition and remaining verification |
| --- | --- | --- |
| Desktop and shell labels | `desktop.cpp`, `desktop_font.cpp`, `desktop_system_font.cpp` | Multiple paths; adapter and per-call-site metrics/clipping audit required. Determine actual selected-font call sites, role sizes and redraw coverage. |
| Window titles and controls | `kernel_compositor.cpp::drawText`, `desktop.cpp` | Separate compositor and desktop paths; fixed geometry assumptions require adapter and clipping tests. |
| Taskbar, Start Menu, notifications | `desktop.cpp` includes shell drawing; ownership and full call sites not yet traced | Unknown pending inspection; coordinate with owning workstreams. Test labels, truncation, redraw and pointer geometry. |
| Settings and file dialogs | `kernel_apps.cpp::appDrawText`, `system_font_settings_ui.cpp`, `settings_fonts_layout.cpp` | Legacy fixed glyph paths coexist with TrueType preview. Preserve FONT15 control geometry; inspect every dialog and test clipping and hit targets. |
| Native apps / Navigator | `kernel_apps.cpp::appDrawText`, Navigator atlas adapter | Adapter required; verify per-app ownership and exact size defaults. Test measurement/drawing and wrapping. |
| App Model and Developer Studio | Candidate contains Developer Studio, but no ABI or renderer audit completed | Unknown; separate owner coordination required. Do not assert TrueType support. |

Actual default sizes, dynamic preference support and ownership for each surface are not yet established. Early boot and failure diagnostics must retain independent bitmap rendering. Freestanding AMD64 kernel code cannot depend on hosted Windows drawing APIs; hosted code paths need separate compatibility analysis.

## Contract direction, not an implemented interface

Reuse `FontBackend` and manager as the provider/face layer, and pair a resolved handle with a pixel size for a font instance. A proposed internal adapter would expose status-returning resolve, metrics, measure and draw operations, with explicit destination bounds and clip rectangle, colors, and baseline coordinates. Both measure and draw must consume the same UTF-8 layout and missing-glyph policy. Prove this against each existing backend before publishing an interface. Existing draw entry points do not themselves establish a general arbitrary clip-rectangle ABI; an adapter must implement and test it without writing outside the clip. Avoid conflicting `FontSize` declarations and preserve existing application ABI through opt-in adapters.

Initialize bitmap diagnostics before VFS/graphics; initialize selection after those dependencies are ready. Faces and sources remain manager-owned/borrowed under their documented lifetime rules; never persist a handle. Use the existing bounded cache and no per-glyph file I/O or hot-path allocation. On absent face, invalid size, missing glyph, load or raster failure, surface the status and select a deterministic bitmap fallback; preserve the original configured preference when appropriate, subject to actual loader semantics. Existing RGB blending, baseline versus top-origin, atlas scaling, line-height, fallback advances and clipping need focused parity tests before a surface opts in. No unused abstraction was added.

## Preference storage audit

`system_font_selection.cpp` uses `/fontsel0.cfg` and `/fontsel1.cfg`, plus nonauthoritative `/fontsel.tmp`. Each record is 1024 bytes: format 1, sequence, `bitmap` or `truetype`, size, hex-encoded path/family/style, file byte count, fingerprint, stable identity and FNV checksum, padded to fixed length. Bitmap defaults to built-in 7 px; selectable TrueType sizes are 8–48 px (`system_font_selection_types.h`). `readBestPreference` validates both slots and selects the later serial number; missing records default to bitmap, while corrupt/unsupported records yield explicit statuses. A TrueType record must match an available identity. `persistPreference` writes and verifies scratch, writes the inactive slot, verifies bytes and parses it, then removes scratch best-effort. Failure is reported; Apply and rollback behavior must be examined in full before claiming every failure mode. There is no explicit sync call in this file; filesystem, block-device and shutdown durability semantics remain unverified. Same-process readback does not prove disk flush or cold-boot survival.

UI pending state, close/reopen, application restart, new QEMU process and cold boot are distinct claims. Existing historical screenshots do not establish the required FONT16 production candidate and media chain.

## Qualification plan and outstanding work

1. Complete the source inventory and ownership mapping; audit `SystemFontSelectionApply`, cancel/default UI state and filesystem sync/shutdown ordering. Classify malformed records and save/read failures from the implementation and existing tests; add focused tests only for uncovered meaningful behavior.
2. Verify all 24 files of the authoritative candidate manifest against the actual candidate, including no extras, and provenance/production source delta. The historical report names kernel SHA-256 `f53974791a47aa491c3091df8e576e2107ff6dd39cdeaf269355972717bdcc04`; this investigation did not independently rehash it.
3. Establish and document a disposable persistent medium with immutable baseline and isolated evidence under `E:\CodexArtifacts\guideXOSServer_FONT_SUPPORT\FONT16`. Prove which actual writable disk or overlay contains `/fontsel*.cfg`, how it is retained, and how clean shutdown flushes it. A newly reset overlay is not the same medium. Never use production storage.
4. Inspect the QAC lifecycle and current reservations. Prepare two independent exclusive reservations, endpoint/PID ownership verification, bounded pointer settling, fresh screenshots, and safe cleanup using the qualified runner. Do not request admission before prerequisites are ready.
5. Session A: boot verified production candidate, record committed values, apply distinct supported non-default choice through verified pointer input, observe production write and UI, cleanly shut down, confirm process exit, and hash/preserve writable media. Session B: obtain a new grant and process, attach exactly that media without host preference injection, inspect restored controls and actual preview, and preserve identities, hashes and evidence. Cancel and restored-default fresh-process checks are optional additional cases. On unavailable QAC preserve the media and defer without interfering with another owner.

Session A: not run. Session B: not run. QAC: not requested; no guest or reservation created. No persistence defect established. The persistence test remains open.

## Host checks

- `python -B -m unittest tests.test_font15r2r1_qmp_safety tests.test_font15r1_pointer_settling tests.test_font15r1_qac_admission tests.test_font15r4r6r2_acceptance_runner`: **122 tests passed**.
- `scripts/run-system-font-selection-test.ps1`: **420 checks passed**, executable placed in the temporary directory. Coverage has not yet been mapped against every requested malformed, save, read and cancel scenario. Other typography suites were not rerun.
- No production candidate, guest, new shared adapter, or modified production source was qualified in this investigation.

## Provisional roadmap

1. FONT17: resolve contract/type integration and qualify shared layout, bounded cache, clipping, fallback and freestanding build; rollback by keeping old paths selectable. Owner: font/kernel workstream.
2. FONT18: migrate opt-in desktop and window-manager surfaces after geometry and redraw tests; retain bitmap paths and guest regression. Owner: desktop/window manager.
3. FONT19: coordinate taskbar, Start Menu and dialogs with their owners; test truncation, control hit testing and failure fallback in guest. Dependencies: stable contract and agreed surface metrics.
4. FONT20: coordinate application model and native app APIs with owners, preserve ABI and explicit font selection; test old applications and fallback.
5. FONT21: qualify notification, invalidation and redraw for already-open windows across preference changes, including rollback and missing fonts. Sequence may change after audit.

Each phase requires its own host and production guest qualification and a switch back to the prior renderer. These are proposals, not completed milestones.

Top-level Server v0.3 release build, PacMan/audio prerequisites, combined integration, broader storage/user-data, security/isolation and public preview publication remain independent open gates. No release marker was changed.

## Changed files

This report only. Its commit is the commit containing this file; the final SHA is available from Git history. No production or test source, accepted FONT15 report, guest image, screenshot or log was changed.
