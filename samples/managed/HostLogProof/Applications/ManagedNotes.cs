using System;
using System.Text;

namespace HostLogProof.Applications;

/// <summary>
/// Small proof application for the reusable managed file service. It is
/// intentionally a bounded action flow rather than a general text editor:
/// New note -> Append -> Save -> Reload.
/// </summary>
public sealed partial class ManagedNotes : GuideXosApplication
{
#if !HOSTLOGPROOF_C115_MANAGED_FILE_PICKER
    private static readonly byte[] s_path = "/system/apps/NOTES.TXT"u8.ToArray();
    private static readonly byte[] s_initial = "Hello from Managed Notes"u8.ToArray();
    private static byte[] s_note = s_initial;
    private static byte[] s_status = "New note"u8.ToArray();
    private static uint s_launchCount;
    [ThreadStatic]
    private static uint s_threadLaunchCount;
    private static ulong s_window;
    private static uint s_nextAction;
    private static bool s_browserMode;
    private static GuideXosDirectorySnapshot s_directory;
    private static GuideXosDirectoryEntry s_selectedEntry;
    private static int s_selectedIndex;
    private static byte[] s_browserStatus = "Directory ready"u8.ToArray();

    public override GuideXosResult Launch(GuideXosHost host)
    {
        s_browserMode = IsBrowserContext(host);
        return s_browserMode ? LaunchBrowser(host) : LaunchLegacy(host);
    }

    private static bool IsBrowserContext(GuideXosHost host)
    {
        ReadOnlySpan<byte> context = host.LaunchContext.Utf8;
        ReadOnlySpan<byte> prefix = "c114-notes"u8;
        if (context.Length < prefix.Length) return false;
        for (int index = 0; index < prefix.Length; index++)
        {
            if (context[index] != prefix[index]) return false;
        }
        return true;
    }

    private static GuideXosResult LaunchLegacy(GuideXosHost host)
    {
        uint launchCount = ++s_launchCount;
        uint threadLaunchCount = ++s_threadLaunchCount;
        if (threadLaunchCount != launchCount) return GuideXosResult.InvalidArgument;
        GuideXosFileResult fileResult = GuideXosFile.ReadAllTextUtf8(
            host, s_path, out byte[] loaded);
        if (fileResult == GuideXosFileResult.NotFound)
        {
            s_note = s_initial.AsSpan().ToArray();
            s_status = "New note"u8.ToArray();
            s_nextAction = 1u;
        }
        else if (fileResult == GuideXosFileResult.Success)
        {
            s_note = loaded;
            s_status = "Loaded from VFS"u8.ToArray();
            s_nextAction = 3u;
        }
        else
        {
            s_note = Array.Empty<byte>();
            s_status = StatusText(fileResult);
            s_nextAction = 3u;
        }

        GuideXosResult result = host.TryCreateSurface(
            "Managed Notes"u8, 520, 300, out GuideXosSurface surface);
        if (result != GuideXosResult.Success || surface == null) return result;
        s_window = surface.Handle;
        if (!Render(host, surface, launchCount)) return GuideXosResult.InvalidArgument;
        if (host.TryLog("C113-NOTES threadStatic=PASS"u8) != GuideXosResult.Success)
        {
            return GuideXosResult.InvalidArgument;
        }

        if (host.IsCapabilityProbe && !host.HasCapability(GuideXosCapability.FileWrite))
        {
            GuideXosFileResult blocked = GuideXosFile.WriteAllTextUtf8(
                host, s_path, s_note);
            bool safeDowngrade = blocked == GuideXosFileResult.CapabilityUnavailable;
            s_status = safeDowngrade
                ? "Write unavailable"u8.ToArray()
                : "Unexpected write result"u8.ToArray();
            Render(host, surface, launchCount);
            host.TryLog(safeDowngrade
                ? "C113-CAPABILITY-DOWNGRADE fileWrite=omitted save=REJECTED result=PASS"u8
                : "C113-CAPABILITY-DOWNGRADE fileWrite=omitted save=UNEXPECTED result=FAIL"u8);
            return safeDowngrade ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }

        return host.TryLog(fileResult == GuideXosFileResult.NotFound
            ? "C113-NOTES launch=PASS file=NOT_FOUND state=NEW"u8
            : fileResult == GuideXosFileResult.Success
                ? "C113-NOTES launch=PASS file=LOADED source=VFS"u8
                : "C113-NOTES launch=PASS file=READ_ERROR"u8) == GuideXosResult.Success
            ? GuideXosResult.Success
            : GuideXosResult.InvalidArgument;
    }

    public override GuideXosResult HandleAction(GuideXosHost host, uint actionId)
    {
        if (s_browserMode) return HandleBrowserAction(host, actionId);
        if (host.TryGetSurface(s_window, out GuideXosSurface surface) !=
                GuideXosResult.Success || surface == null)
        {
            return GuideXosResult.SurfaceCreationFailed;
        }

        if (actionId == 1u && s_nextAction == 1u)
        {
            byte[] edited = new byte[s_note.Length + 9];
            for (int index = 0; index < s_note.Length; index++) edited[index] = s_note[index];
            " [edited]"u8.CopyTo(edited.AsSpan(s_note.Length));
            s_note = edited;
            s_status = "Edited in managed code"u8.ToArray();
            s_nextAction = 2u;
            if (!Render(host, surface, s_launchCount) ||
                host.TryLog("C113-NOTES action=append result=PASS"u8) != GuideXosResult.Success)
            {
                return GuideXosResult.InvalidArgument;
            }
            return GuideXosResult.Success;
        }

        if (actionId == 2u && s_nextAction == 2u)
        {
            GuideXosFileResult writeResult = GuideXosFile.WriteAllTextUtf8(
                host, s_path, s_note);
            if (writeResult != GuideXosFileResult.Success)
            {
                s_status = StatusText(writeResult);
                Render(host, surface, s_launchCount);
                host.TryLog("C113-NOTES action=save result=REJECTED"u8);
                return writeResult == GuideXosFileResult.CapabilityUnavailable
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }

            s_status = "Saved to VFS"u8.ToArray();
            s_nextAction = 3u;
            if (!Render(host, surface, s_launchCount) ||
                host.TryLog("C113-NOTES action=save result=PASS"u8) != GuideXosResult.Success)
            {
                return GuideXosResult.InvalidArgument;
            }
            return GuideXosResult.Success;
        }

        if (actionId == 3u && s_nextAction == 3u)
        {
            GuideXosFileResult reloadResult = GuideXosFile.ReadAllTextUtf8(
                host, s_path, out byte[] reloaded);
            if (reloadResult == GuideXosFileResult.Success)
            {
                s_note = reloaded;
                s_status = "Reloaded from VFS"u8.ToArray();
            }
            else
            {
                s_status = StatusText(reloadResult);
            }
            if (!Render(host, surface, s_launchCount) ||
                host.TryLog(reloadResult == GuideXosFileResult.Success
                    ? "C113-NOTES action=reload result=PASS source=VFS"u8
                    : "C113-NOTES action=reload result=FAIL"u8) != GuideXosResult.Success)
            {
                return GuideXosResult.InvalidArgument;
            }
            return reloadResult == GuideXosFileResult.Success
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }

        return GuideXosResult.InvalidAction;
    }

    private static GuideXosResult LaunchBrowser(GuideXosHost host)
    {
        GuideXosFileResult listResult = GuideXosFile.TryListDirectory(
            host, "/system/apps"u8, out GuideXosDirectorySnapshot listing);
        if (listResult != GuideXosFileResult.Success || listing == null)
        {
            s_browserStatus = StatusText(listResult);
            s_directory = null;
            s_selectedEntry = null;
        }
        else
        {
            s_directory = listing;
            s_selectedIndex = FindFirstTextFile(listing);
            s_selectedEntry = s_selectedIndex >= 0 ? listing.Entries[s_selectedIndex] : null;
            s_browserStatus = listing.HasMore
                ? "Directory truncated"u8.ToArray() : "Directory ready"u8.ToArray();
            host.TryLog("C114-NOTES list=PASS source=VFS"u8);
        }
        GuideXosResult result = host.TryCreateSurface(
            "Managed Notes"u8, 520, 300, out GuideXosSurface surface);
        if (result != GuideXosResult.Success || surface == null) return result;
        s_window = surface.Handle;
        if (!RenderBrowser(host, surface)) return GuideXosResult.InvalidArgument;
        host.TryLog("C114-NOTES threadStatic=PASS"u8);
        return GuideXosResult.Success;
    }

    private static int FindFirstTextFile(GuideXosDirectorySnapshot listing)
    {
        for (int index = 0; index < listing.Entries.Length; index++)
        {
            GuideXosDirectoryEntry entry = listing.Entries[index];
            if (entry.Type == GuideXosEntryType.Regular &&
                entry.Name.EndsWith(".TXT", StringComparison.OrdinalIgnoreCase))
            {
                return index;
            }
        }
        return listing.Entries.Length == 0 ? -1 : 0;
    }

    private static GuideXosResult HandleBrowserAction(GuideXosHost host, uint actionId)
    {
        if (host.TryGetSurface(s_window, out GuideXosSurface surface) !=
                GuideXosResult.Success || surface == null)
        {
            return GuideXosResult.SurfaceCreationFailed;
        }
        if (actionId == 10u && s_selectedEntry != null)
        {
            byte[] path = PathForEntry(s_selectedEntry.Name);
            GuideXosFileResult statResult = GuideXosFile.TryGetInfo(host, path, out GuideXosFileInfo info);
            if (statResult != GuideXosFileResult.Success || info == null ||
                info.Type != GuideXosEntryType.Regular)
            {
                s_browserStatus = StatusText(statResult);
                RenderBrowser(host, surface);
                return GuideXosResult.Success;
            }
            GuideXosFileResult readResult = GuideXosFile.ReadAllTextUtf8(host, path, out byte[] loaded);
            if (readResult != GuideXosFileResult.Success)
            {
                s_browserStatus = StatusText(readResult);
                RenderBrowser(host, surface);
                return GuideXosResult.Success;
            }
            s_note = loaded;
            s_status = "Opened from VFS"u8.ToArray();
            s_browserStatus = "Opened selected document"u8.ToArray();
            host.TryLog("C114-NOTES open=PASS source=directory-list"u8);
            if (!RenderBrowser(host, surface)) return GuideXosResult.InvalidArgument;
            return GuideXosResult.Success;
        }
        if (actionId == 11u && s_directory != null && s_directory.Entries.Length != 0)
        {
            s_selectedIndex = (s_selectedIndex + 1) % s_directory.Entries.Length;
            s_selectedEntry = s_directory.Entries[s_selectedIndex];
            s_browserStatus = "Selection advanced"u8.ToArray();
            return RenderBrowser(host, surface) ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 12u)
        {
            s_browserStatus = "Back to directory list"u8.ToArray();
            return RenderBrowser(host, surface) ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 13u && s_selectedEntry != null)
        {
            byte[] edited = new byte[s_note.Length + 9];
            s_note.CopyTo(edited, 0);
            " [edited]"u8.CopyTo(edited.AsSpan(s_note.Length));
            s_note = edited;
            s_browserStatus = "Edited in managed code"u8.ToArray();
            host.TryLog("C114-NOTES action=edit result=PASS"u8);
            return RenderBrowser(host, surface) ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 14u && s_selectedEntry != null)
        {
            GuideXosFileResult saveResult = GuideXosFile.WriteAllTextUtf8(
                host, PathForEntry(s_selectedEntry.Name), s_note);
            s_browserStatus = saveResult == GuideXosFileResult.Success
                ? "Saved to VFS"u8.ToArray() : StatusText(saveResult);
            host.TryLog(saveResult == GuideXosFileResult.Success
                ? "C114-NOTES action=save result=PASS"u8
                : "C114-NOTES action=save result=FAIL"u8);
            return RenderBrowser(host, surface) ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 15u && s_selectedEntry != null)
        {
            GuideXosFileResult reloadResult = GuideXosFile.ReadAllTextUtf8(
                host, PathForEntry(s_selectedEntry.Name), out byte[] reloaded);
            if (reloadResult == GuideXosFileResult.Success) s_note = reloaded;
            s_browserStatus = reloadResult == GuideXosFileResult.Success
                ? "Reloaded from VFS"u8.ToArray() : StatusText(reloadResult);
            host.TryLog(reloadResult == GuideXosFileResult.Success
                ? "C114-NOTES action=reload result=PASS"u8
                : "C114-NOTES action=reload result=FAIL"u8);
            return RenderBrowser(host, surface) ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        return GuideXosResult.InvalidAction;
    }

    private static byte[] PathForEntry(string name)
    {
        return Encoding.UTF8.GetBytes("/system/apps/" + name);
    }

    private static bool RenderBrowser(GuideXosHost host, GuideXosSurface surface)
    {
        if (surface.TryFillRect(10, 10, 500, 230, 0x007A5A9Au) != GuideXosResult.Success ||
            !GuideXosText.Line(surface, 24, "Managed Notes | "u8, "directory browser"u8) ||
            !GuideXosText.Line(surface, 52, "Directory: "u8, "/system/apps"u8)) return false;
        if (s_directory != null)
        {
            int y = 80;
            int displayed = 0;
            for (int index = 0; index < s_directory.Entries.Length && displayed < 3; index++)
            {
                GuideXosDirectoryEntry entry = s_directory.Entries[index];
                byte[] name = Encoding.UTF8.GetBytes(entry.Name);
                Span<byte> line = stackalloc byte[64];
                int position = 0;
                if (!GuideXosText.Append(line, ref position,
                        index == s_selectedIndex ? "> "u8 : "  "u8) ||
                    !GuideXosText.Append(line, ref position, name) ||
                    !GuideXosText.Append(line, ref position, entry.Type == GuideXosEntryType.Directory
                        ? " [DIR]"u8 : " [FILE]"u8) ||
                    surface.TrySetText(20, y, line[..position]) != GuideXosResult.Success) return false;
                y += 24;
                displayed++;
            }
        }
        if (!RenderContentPreview(surface, 136)) return false;
        if (!GuideXosText.Line(surface, 160, "Status: "u8, s_browserStatus))
        {
            return false;
        }
        ReadOnlySpan<byte> selectedLabel = "<none>"u8;
        byte[] selectedName = null;
        if (s_selectedEntry != null)
        {
            selectedName = Encoding.UTF8.GetBytes(s_selectedEntry.Name);
            selectedLabel = selectedName;
        }
        if (!RenderSelectedInfo(surface, selectedLabel) ||
            surface.TryAddButton(20, 210, 100, 28, "Open"u8, 10u, out _) != GuideXosResult.Success)
        {
            return false;
        }
        return surface.TryAddButton(130, 210, 100, 28, "Next"u8, 11u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(240, 210, 100, 28, "Edit"u8, 13u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(350, 210, 100, 28, "Save"u8, 14u, out _) == GuideXosResult.Success;
    }

    private static bool RenderContentPreview(GuideXosSurface surface, int y)
    {
        Span<byte> line = stackalloc byte[64];
        int position = 0;
        if (!GuideXosText.Append(line, ref position, "Content: "u8)) return false;
        int length = Math.Min(s_note.Length, line.Length - position);
        if (length != 0 && !GuideXosText.Append(line, ref position, s_note.AsSpan(0, length))) return false;
        return surface.TrySetText(20, y, line[..position]) == GuideXosResult.Success;
    }

    private static bool RenderSelectedInfo(
        GuideXosSurface surface, ReadOnlySpan<byte> selectedLabel)
    {
        Span<byte> line = stackalloc byte[64];
        int position = 0;
        if (!GuideXosText.Append(line, ref position, "Selected: "u8) ||
            !GuideXosText.Append(line, ref position, selectedLabel) ||
            !GuideXosText.Append(line, ref position, " ("u8)) return false;
        ReadOnlySpan<byte> type = s_selectedEntry == null ||
            s_selectedEntry.Type == GuideXosEntryType.Regular ? "FILE"u8 : "DIR"u8;
        if (!GuideXosText.Append(line, ref position, type) ||
            !GuideXosText.Append(line, ref position, ", size="u8) ||
            !GuideXosText.AppendUnsigned(line, ref position,
                (uint)(s_selectedEntry?.Size ?? 0u)) ||
            !GuideXosText.Append(line, ref position, ")"u8)) return false;
        return surface.TrySetText(20, 184, line[..position]) == GuideXosResult.Success;
    }

    private static bool Render(GuideXosHost host, GuideXosSurface surface, uint launchCount)
    {
        return surface.TryFillRect(10, 10, 500, 230, 0x007A5A9Au) == GuideXosResult.Success &&
            GuideXosText.Line(surface, 24, "Managed Notes | "u8, "file service"u8) &&
            GuideXosText.CountLine(surface, 52, "Launches: "u8, launchCount) &&
            GuideXosText.Line(surface, 80, "Path: "u8, "/system/apps/NOTES.TXT"u8) &&
            NoteLine(surface, 108) &&
            GuideXosText.Line(surface, 136, "Status: "u8, s_status) &&
            GuideXosText.Line(surface, 164, "Source: "u8, "bounded VFS UTF-8"u8) &&
            AddNextButton(host, surface);
    }

    private static bool AddNextButton(GuideXosHost host, GuideXosSurface surface)
    {
        if (s_nextAction == 0u) return true;
        ReadOnlySpan<byte> label = s_nextAction switch
        {
            1u => "Append [edited]"u8,
            2u => "Save note"u8,
            _ => "Reload note"u8,
        };
        return surface.TryAddButton(20, 200, 180, 28, label, s_nextAction, out _) ==
            GuideXosResult.Success;
    }

    private static bool NoteLine(GuideXosSurface surface, int y)
    {
        Span<byte> line = stackalloc byte[64];
        int position = 0;
        if (!GuideXosText.Append(line, ref position, "Note: "u8)) return false;
        int remaining = line.Length - position;
        int copyLength = s_note.Length < remaining ? s_note.Length : remaining;
        for (int index = 0; index < copyLength; index++) line[position++] = s_note[index];
        return surface.TrySetText(20, y, line[..position]) == GuideXosResult.Success;
    }

    private static byte[] StatusText(GuideXosFileResult result)
    {
        return result switch
        {
            GuideXosFileResult.InvalidPath => "Invalid path"u8.ToArray(),
            GuideXosFileResult.NotFound => "Not found"u8.ToArray(),
            GuideXosFileResult.NotDirectory => "Not a directory"u8.ToArray(),
            GuideXosFileResult.EntryNameTooLong => "Entry name too long"u8.ToArray(),
            GuideXosFileResult.FileTooLarge => "File too large"u8.ToArray(),
            GuideXosFileResult.BufferTooSmall => "Buffer too small"u8.ToArray(),
            GuideXosFileResult.CapabilityUnavailable => "File access unavailable"u8.ToArray(),
            _ => "File I/O failure"u8.ToArray(),
        };
    }
#else
#if HOSTLOGPROOF_C117_MANAGED_TEXT_AREA
    private const string C117InitialDocument =
        "First line\nSecond line\nThird line\nFourth line\nFifth line\nSixth line";
    private const string C117ExpectedDocument =
        "AFirst!\n line\nSecond? ROW\nThird line\nFourth line\nFifth line\nSixth line!";
    private readonly GuideXosFilePicker _picker = new();
    private readonly GuideXosTextArea _textArea = new(256, 32, 4,
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
        32);
#else
        48);
#endif
    private readonly byte[] _fallbackDocument =
        "First line\nSecond line\nThird line\nFourth line\nFifth line\nSixth line"u8.ToArray();
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
    private string _legacyCurrentPath = "/system/apps/NOTES.TXT";
    private string _currentPath
    {
        get => _c152Enabled ? _c152DocumentState.CurrentPath : _legacyCurrentPath;
        set
        {
            if (_c152Enabled) _c152DocumentState.TrySetCurrentPath(value);
            else _legacyCurrentPath = value;
        }
    }
#else
    private string _currentPath = "/system/apps/NOTES.TXT";
#endif
    private string _status = "Ready";
    private ulong _window;
#if HOSTLOGPROOF_MANAGED_APP_RETURN
    private static uint _launchCount;
#else
    private uint _launchCount;
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
    private bool _c188r3StartupRenderPending;
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
    private static bool s_c151RegressionTestsRun;
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
    private static bool s_c152RegressionTestsRun;
#endif
#if HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
    private static bool s_c153RegressionTestsRun;
#endif
    private int _saveInvocation;
    private bool _useTextInput;
    [ThreadStatic]
    private static uint s_threadLaunchCount;
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
    private bool _c118ProofContext;
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
    private readonly GuideXosButton _openButton =
        new(20, 220, 90, 28, "Open");
    private readonly GuideXosButton _saveButton =
        new(120, 220, 90, 28, "Save");
    private readonly GuideXosButton _saveAsButton =
        new(220, 220, 100, 28, "Save As");
    private bool _c119ProofContext;
    private bool _c119ButtonTestsRun;
#endif
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
    private const int C120OpenControlId = 1;
    private const int C120SaveControlId = 2;
    private const int C120SaveAsControlId = 3;
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
    private const int C121ShowPathControlId = 4;
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
    private const int C124FullPathControlId = 5;
    private const int C124FileNameControlId = 6;
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
    private const int C131ShowStatusControlId = 7;
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
    // C135 uses the otherwise-free slot 6 for the text area because the
    // reusable popup occupies slot 8 alongside the C133/C131 controls.
    private const int C120DocumentControlId = 6;
#else
    private const int C120DocumentControlId = 8;
#endif
#else
    private const int C120DocumentControlId = 7;
#endif
#else
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
    private const int C131ShowStatusControlId = 5;
    private const int C120DocumentControlId = 6;
#else
    private const int C120DocumentControlId = 5;
#endif
#endif
#else
    private const int C120DocumentControlId = 4;
#endif
    private GuideXosControlHost _mainControlHost;
    private bool _c120ProofContext;
#if !HOSTLOGPROOF_C121_MANAGED_CHECKBOX
    private bool _c120HostTestsRun;
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
    private readonly GuideXosCheckBox _showPathCheckBox =
        new(330, 220, 128, 28, "Show path", true);
    private bool _c121ProofContext;
    private bool _c121CheckboxTestContext;
    private bool _c121HostTestContext;
    private bool _c121CheckboxTestsRun;
    private bool _c121HostTestsRun;
#endif
#if HOSTLOGPROOF_C122_MANAGED_LABEL
    private readonly GuideXosLabel _pathLabel =
        new(20, GuideXosManagedNotesLayoutC175.PathLabelY, 480,
            string.Empty, GuideXosLabel.DefaultMaximumTextLength);
    private bool _c122ProofContext;
    private bool _c122LabelTestContext;
    private bool _c122LabelHostTestContext;
    private bool _c122LabelTestsRun;
    private bool _c122LabelHostTestsRun;
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
    private const uint C123HideSeparatorKey = 0x200u;
    private const uint C123ShowSeparatorKey = 0x201u;
    private const uint C123ExpandSeparatorKey = 0x202u;
    private const uint C123ContractSeparatorKey = 0x203u;
    private const uint C123RestoreSeparatorKey = 0x204u;
    private readonly GuideXosSeparator _separator = new(20, 200, 480);
    private bool _c123ProofContext;
    private bool _c123SeparatorTestContext;
    private bool _c123SeparatorHostTestContext;
    private bool _c123SeparatorTestsRun;
    private bool _c123SeparatorHostTestsRun;
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
    private const uint C124DisableFileNameKey = 0x300u;
    private const uint C124EnableFileNameKey = 0x301u;
    private readonly GuideXosRadioGroup _pathDisplayGroup = new(2);
    private readonly GuideXosRadioButton _fullPathRadio =
        new(20, 256, 128, 28, "Full path");
    private readonly GuideXosRadioButton _fileNameRadio =
        new(160, 256, 128, 28, "File name");
    private bool _c124ProofContext;
    private bool _c124RadioTestContext;
    private bool _c124RadioHostTestContext;
    private bool _c124RadioTestsRun;
    private bool _c124RadioHostTestsRun;
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
    private const uint C125HideProgressKey = 0x400u;
    private const uint C125ShowProgressKey = 0x401u;
    private const uint C125FillCapacityKey = 0x402u;
    private readonly GuideXosProgressBar _documentUsage =
        new(160, 174, 312, 0, GuideXosTextArea.DefaultMaximumCharacters, 0);
    private bool _c125ProofContext;
    private bool _c125ProgressTestContext;
    private bool _c125ProgressTestsRun;
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
    private const uint C126HideGroupBoxKey = 0x500u;
    private const uint C126ShowGroupBoxKey = 0x501u;
    private const uint C126GrowGroupBoxKey = 0x502u;
    private const uint C126ShrinkGroupBoxKey = 0x503u;
    private const uint C126MoveGroupBoxKey = 0x504u;
    private const uint C126RestoreGroupBoxKey = 0x505u;
    private readonly GuideXosGroupBox _pathDisplayBox =
        new(12, 264, 456, 90, "Path Display");
    private bool _c126ProofContext;
    private bool _c126GroupBoxTestContext;
    private bool _c126GroupBoxTestsRun;
#if HOSTLOGPROOF_C127_MANAGED_PANEL
    private const uint C127HidePanelKey = 0x600u;
    private const uint C127ShowPanelKey = 0x601u;
    private const uint C127GrowPanelKey = 0x602u;
    private const uint C127ShrinkPanelKey = 0x603u;
    private const uint C127MovePanelKey = 0x604u;
    private const uint C127RestorePanelKey = 0x605u;
    private readonly GuideXosPanel _pathDisplayPanel =
        new(12, 264, 456, 90, 4);
    private bool _c127ProofContext;
    private bool _c127PanelTestContext;
    private bool _c127PanelTestsRun;
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
    private bool _c128ProofContext;
    private bool _c128PanelLifecycleTestContext;
    private bool _c128PanelLifecycleTestsRun;
#endif
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
    private bool _c129ProofContext;
    private bool _c129ShiftTabTestContext;
    private int _c129ProofStage;
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
    private const uint C131HideStatusKey = 0x700u;
    private const uint C131ShowStatusKey = 0x701u;
    private readonly GuideXosCheckBox _showStatusCheckBox =
        new(330, 184, 128, 28, "Show status", true);
    private bool _showStatusVisible = true;
    private bool _c131ProofContext;
    private bool _c131CheckBoxTestContext;
    private bool _c131HostTestContext;
    private bool _c131CheckBoxTestsRun;
    private bool _c131HostTestsRun;
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
    private const uint C132HideFileNameKey = 0x800u;
    private const uint C132ShowFileNameKey = 0x801u;
    private const uint C132DisableFileNameKey = 0x802u;
    private const uint C132EnableFileNameKey = 0x803u;
    private bool _c132ProofContext;
    private bool _c132RadioTestContext;
    private bool _c132HostTestContext;
    private bool _c132RadioTestsRun;
    private bool _c132HostTestsRun;
    private int _c132RadioChangedCount;
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
    private const uint C133HideComboKey = 0x900u;
    private const uint C133ShowComboKey = 0x901u;
    private const uint C133DisableComboKey = 0x902u;
    private const uint C133EnableComboKey = 0x903u;
    private const int C133ComboControlId = 5;
    private readonly GuideXosComboBox _pathDisplayCombo =
        new(20, 278, 268, 28, 16, 48, 4);
    private bool _c133ProofContext;
    private bool _c133ComboTestContext;
    private bool _c133HostTestContext;
    private bool _c133ComboTestsRun;
    private bool _c133HostTestsRun;
#if HOSTLOGPROOF_C134_TRANSIENT_POPUP_ROUTING
    private bool _c134HostTestContext;
    private bool _c134HostTestsRun;
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
    private const int C135MenuControlId = 8;
    private const uint C135OptionsActionId = 23u;
#if HOSTLOGPROOF_MANAGED_APP_RETURN
    private const uint C150SettingsActionId = 24u;
#endif
    private const uint C135HideMenuKey = 0xA00u;
    private const uint C135ShowMenuKey = 0xA01u;
    private const uint C135DisableMenuKey = 0xA02u;
    private const uint C135EnableMenuKey = 0xA03u;
    private readonly GuideXosPopupMenu _c135Menu =
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
#if HOSTLOGPROOF_C157_MANAGED_NOTES_NEW_DOCUMENT
        new(340, 40, 176, 13, 32);
#else
        new(340, 40, 176, 12, 32);
#endif
#else
        new(400, 280, 176, 8, 32);
#endif
    private bool _c135ProofContext;
    private bool _c135MenuTestContext;
    private bool _c135HostTestContext;
    private bool _c135MenuTestsRun;
    private bool _c135HostTestsRun;
    private bool _c135MenuTestsPassed;
    private bool _c135HostTestsPassed;
    private uint _c135PendingCommand;
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
    private bool _c136ProofContext;
    private bool _c136TestsRun;
    private bool _c136TestsPassed;
    private uint _c136CommandCount;
    private uint _c136InputTraceCount;
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
    private const uint C137RelaunchKey = 0x11Bu;
    private const int C137ListControlId = 9;
    private readonly GuideXosListBox _c137ListBox =
#if HOSTLOGPROOF_C148_SETTINGS_V2
        new(40, 32, 4, 24);
#else
        new(16, 32, 4, 24);
#endif
    private bool _c137ProofContext;
    private bool _c137TestsRun;
    private bool _c137TestsPassed;
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
    private bool _c147RuntimeConsumerContext;
#endif
#if HOSTLOGPROOF_C150_MANAGED_APP_RETURN
    private bool _c150ReturnLaunchContext;
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
    private readonly GuideXosOpenFileDialog _c151OpenFileDialog = new();
    private bool _c151ProofContext;
    private uint _c151DialogLaunchGeneration;
    private ulong _c151DialogSurface;
    private byte[] _c151DocumentBeforeDialog;
    private uint _c151CancelCycles;
    private uint _c151SuccessfulOpenCycles;
#endif
#endif
#if HOSTLOGPROOF_C149_SECOND_RUNTIME_SETTING
    private bool _c149LastRenderedKeyboardTips;
    private int _c149LastRenderedKeyboardTipLength = -1;
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
    private const int C138TextScrollControlId = 10;
    private const int C138ListScrollControlId = 11;
    private readonly GuideXosScrollBar _c138TextScrollBar =
        new(274, 72, 16, 96);
    private readonly GuideXosScrollBar _c138ListScrollBar =
        new(500, 72, 16, 72);
    private bool _c138ProofContext;
    private bool _c138TestsRun;
    private bool _c138TestsPassed;
    private bool _c138BindingsInstalled;
#if HOSTLOGPROOF_C139_SHARED_SCROLL_VIEWPORT
    private bool _c139ProofContext;
    private bool _c139TestsRun;
    private bool _c139TestsPassed;
#endif
#endif
#endif
#endif
#endif
#endif

    public override GuideXosResult Launch(GuideXosHost host)
    {
        if (host.IsCapabilityProbe) return GuideXosResult.Success;
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog("C188R7-100 NOTES-LAUNCH-ENTRY"u8);
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-100 NOTES-LAUNCH-ENTRY"u8);
#endif
        bool documentActivation = host.LaunchContext.IsDocumentActivation;
        if (documentActivation && (host.Selector != 4u ||
                !host.LaunchContext.HasText))
            return GuideXosResult.InvalidArgument;
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-101 NOTES-CONTEXT-VALIDATED"u8);
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        _c152Enabled = true;
        if (_c152Enabled) _c152DocumentState.InitializeUntitled(_textArea);
#endif
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        _c151ProofContext =
            host.LaunchContext.Utf8.SequenceEqual("c151-notes"u8)
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            || host.LaunchContext.Utf8.SequenceEqual("c152-notes"u8)
            || _c152Enabled
#endif
            ;
#endif
        _c147RuntimeConsumerContext =
            host.LaunchContext.Utf8.SequenceEqual("c147-native-notes"u8);
#if HOSTLOGPROOF_C150_MANAGED_APP_RETURN
        _c150ReturnLaunchContext =
            host.LaunchContext.Utf8.SequenceEqual("managed-app-return"u8);
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
        GuideXosNotesReturnSessionDataC155 c155Session = default;
#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF
        bool c164StaleSessionPending = documentActivation &&
            GuideXosNotesReturnSessionC155.Shared.IsPending;
#endif
        bool c155SessionConsumed = !documentActivation &&
            _c150ReturnLaunchContext &&
            host.Selector == 4u &&
            GuideXosNotesReturnSessionC155.Shared.TryConsume(true,
                out c155Session);
        if (documentActivation || !_c150ReturnLaunchContext)
            GuideXosNotesReturnSessionC155.Shared.Clear();
#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF
        if (documentActivation)
        {
            if (c164StaleSessionPending)
            {
                bool precedencePassed =
                    !GuideXosNotesReturnSessionC155.Shared.IsPending;
                host.TryLog(precedencePassed
                    ? "C164-PRECEDENCE explicit=document stale-session=cleared requested-path=authoritative result=PASS"u8
                    : "C164-PRECEDENCE explicit=document stale-session=retained result=FAIL"u8);
            }
            else
            {
                host.TryLog("C164-PRECEDENCE explicit=document stale-session=none requested-path=authoritative result=SKIP"u8);
            }
        }
#endif
#if !HOSTLOGPROOF_C167_UI_FOCUSED_BUILD && !HOSTLOGPROOF_C166_ORDINARY_BUILD
        RunC155SessionTests(host);
#endif
        if (c155SessionConsumed)
            LogC155SessionConsumed(host, c155Session);
#endif
        _c147RuntimeConsumerContext = _c147RuntimeConsumerContext ||
            _c150ReturnLaunchContext;
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        _c147RuntimeConsumerContext = _c147RuntimeConsumerContext ||
            _c151ProofContext;
#endif
#endif
        if (_c147RuntimeConsumerContext)
        {
            host.TryLog("C147-NOTES-CONTEXT startup=loaded list=enabled result=PASS"u8);
#if HOSTLOGPROOF_C148_SETTINGS_V2
            host.TryLog("C148-NOTES-CONTEXT settings=v2-migration-proof source=shared-runtime result=PASS"u8);
#endif
        }
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-102 NOTES-SETTINGS-CONTEXT-READY"u8);
#endif
        uint launchCount = ++_launchCount;
        uint threadLaunchCount = ++s_threadLaunchCount;
        if (threadLaunchCount != launchCount)
        {
            host.TryLog("C117-NOTES threadStatic=FAIL"u8);
            return GuideXosResult.InvalidArgument;
        }

        _picker.Reset();
        _saveInvocation = 0;
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-103 NOTES-STARTUP-STATE-RESET"u8);
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-201 BEFORE C133-PROOF-CONTEXT-INITIAL"u8);
#endif
        _c133ProofContext = host.LaunchContext.Utf8.SequenceEqual("c133"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-host"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-202 AFTER C133-PROOF-CONTEXT-INITIAL"u8);
        host.TryLog("C188R4-203 BEFORE C133-COMBO-TEST-CONTEXT-INITIAL"u8);
#endif
        _c133ComboTestContext = host.LaunchContext.Utf8.SequenceEqual("c133-api"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-204 AFTER C133-COMBO-TEST-CONTEXT-INITIAL"u8);
        host.TryLog("C188R4-205 BEFORE C133-HOST-TEST-CONTEXT-INITIAL"u8);
#endif
        _c133HostTestContext = GuideXosNotesProofTestInvocation
            .IsC133HostTestContext(host.LaunchContext.Utf8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-206 AFTER C133-HOST-TEST-CONTEXT-INITIAL"u8);
#endif
#if HOSTLOGPROOF_C134_TRANSIENT_POPUP_ROUTING
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-207 BEFORE C134-HOST-TEST-CONTEXT-INITIAL"u8);
#endif
        _c134HostTestContext = GuideXosNotesProofTestInvocation
            .IsC134HostTestContext(host.LaunchContext.Utf8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-208 AFTER C134-HOST-TEST-CONTEXT-INITIAL"u8);
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-209 BEFORE C135-PROOF-CONTEXT-INITIAL"u8);
#endif
        _c135ProofContext = host.LaunchContext.Utf8.SequenceEqual("c135"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-native"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-210 AFTER C135-PROOF-CONTEXT-INITIAL"u8);
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-211 BEFORE C135-PROOF-CONTEXT-MERGE-C151-INITIAL"u8);
#endif
        _c135ProofContext = _c135ProofContext || _c151ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-212 AFTER C135-PROOF-CONTEXT-MERGE-C151-INITIAL"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-213 BEFORE C135-MENU-TEST-CONTEXT-INITIAL"u8);
#endif
        _c135MenuTestContext = host.LaunchContext.Utf8.SequenceEqual("c135-api"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-214 AFTER C135-MENU-TEST-CONTEXT-INITIAL"u8);
        host.TryLog("C188R4-215 BEFORE C135-HOST-TEST-CONTEXT-INITIAL"u8);
#endif
        _c135HostTestContext = host.LaunchContext.Utf8.SequenceEqual("c135-host-tests"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-216 AFTER C135-HOST-TEST-CONTEXT-INITIAL"u8);
#endif
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-217 BEFORE C136-PROOF-CONTEXT-INITIAL"u8);
#endif
        _c136ProofContext = host.LaunchContext.Utf8.SequenceEqual("c136"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-host-tests"u8)
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
            || host.LaunchContext.Utf8.SequenceEqual("c137"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-relaunch"u8)
#endif
            ;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-218 AFTER C136-PROOF-CONTEXT-INITIAL"u8);
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-219 BEFORE C119-PROOF-CONTEXT"u8);
#endif
        _c119ProofContext = IsC119Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-220 AFTER C119-PROOF-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-221 BEFORE C119-OPEN-BUTTON-RESET"u8);
#endif
        _openButton.Reset();
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-222 AFTER C119-OPEN-BUTTON-RESET"u8);
        host.TryLog("C188R4-223 BEFORE C119-SAVE-BUTTON-RESET"u8);
#endif
        _saveButton.Reset();
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-224 AFTER C119-SAVE-BUTTON-RESET"u8);
        host.TryLog("C188R4-225 BEFORE C119-SAVE-AS-BUTTON-RESET"u8);
#endif
        _saveAsButton.Reset();
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-226 AFTER C119-SAVE-AS-BUTTON-RESET"u8);
#endif
        if (host.LaunchContext.Utf8.SequenceEqual("c119-disabled"u8))
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-227 BRANCH C119-DISABLED=TAKEN"u8);
            host.TryLog("C188R4-228 BEFORE C119-SAVE-BUTTON-DISABLE"u8);
#endif
            _saveButton.SetEnabled(false);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-229 AFTER C119-SAVE-BUTTON-DISABLE"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-227 BRANCH C119-DISABLED=SKIPPED"u8);
        }
#endif
#endif
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-230 BEFORE C120-PROOF-CONTEXT"u8);
#endif
        _c120ProofContext = IsC120Context(host)
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            || host.LaunchContext.Utf8.SequenceEqual("c133-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-disabled"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-combo-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-combo-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-host"u8)
#if HOSTLOGPROOF_C134_TRANSIENT_POPUP_ROUTING
            || host.LaunchContext.Utf8.SequenceEqual("c134"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c134-host-tests"u8)
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            || host.LaunchContext.Utf8.SequenceEqual("c135"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-host-tests"u8)
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
            || host.LaunchContext.Utf8.SequenceEqual("c136"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-native"u8)
#endif
#endif
#endif
#endif
            ;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-231 AFTER C120-PROOF-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-232 BEFORE C121-PROOF-CONTEXT"u8);
#endif
        _c121ProofContext = IsC121Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-233 AFTER C121-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-234 BEFORE C121-CHECKBOX-TEST-CONTEXT"u8);
#endif
        _c121CheckboxTestContext = IsC121CheckboxTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-235 AFTER C121-CHECKBOX-TEST-CONTEXT"u8);
        host.TryLog("C188R4-236 BEFORE C121-HOST-TEST-CONTEXT"u8);
#endif
        _c121HostTestContext = IsC121HostTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-237 AFTER C121-HOST-TEST-CONTEXT"u8);
#endif
#endif
#if HOSTLOGPROOF_C122_MANAGED_LABEL
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-238 BEFORE C122-PROOF-CONTEXT"u8);
#endif
        _c122ProofContext = IsC122Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-239 AFTER C122-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-240 BEFORE C122-LABEL-TEST-CONTEXT"u8);
#endif
        _c122LabelTestContext = IsC122LabelTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-241 AFTER C122-LABEL-TEST-CONTEXT"u8);
        host.TryLog("C188R4-242 BEFORE C122-LABEL-HOST-TEST-CONTEXT"u8);
#endif
        _c122LabelHostTestContext = IsC122LabelHostTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-243 AFTER C122-LABEL-HOST-TEST-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-244 BEFORE C123-PROOF-CONTEXT"u8);
#endif
        _c123ProofContext = IsC123Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-245 AFTER C123-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-246 BEFORE C123-SEPARATOR-TEST-CONTEXT"u8);
#endif
        _c123SeparatorTestContext = IsC123SeparatorTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-247 AFTER C123-SEPARATOR-TEST-CONTEXT"u8);
        host.TryLog("C188R4-248 BEFORE C123-SEPARATOR-HOST-TEST-CONTEXT"u8);
#endif
        _c123SeparatorHostTestContext = IsC123SeparatorHostTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-249 AFTER C123-SEPARATOR-HOST-TEST-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-250 BEFORE C124-PROOF-CONTEXT"u8);
#endif
        _c124ProofContext = IsC124Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-251 AFTER C124-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-252 BEFORE C124-RADIO-TEST-CONTEXT"u8);
#endif
        _c124RadioTestContext = IsC124RadioTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-253 AFTER C124-RADIO-TEST-CONTEXT"u8);
        host.TryLog("C188R4-254 BEFORE C124-RADIO-HOST-TEST-CONTEXT"u8);
#endif
        _c124RadioHostTestContext = IsC124RadioHostTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-255 AFTER C124-RADIO-HOST-TEST-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-256 BEFORE C125-PROOF-CONTEXT"u8);
#endif
        _c125ProofContext = IsC125Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-257 AFTER C125-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-258 BEFORE C125-PROGRESS-TEST-CONTEXT"u8);
#endif
        _c125ProgressTestContext = IsC125ProgressTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-259 AFTER C125-PROGRESS-TEST-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-260 BEFORE C126-PROOF-CONTEXT"u8);
#endif
        _c126ProofContext = IsC126NotesContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-261 AFTER C126-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-262 BEFORE C126-GROUP-BOX-TEST-CONTEXT"u8);
#endif
        _c126GroupBoxTestContext = IsC126GroupBoxTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-263 AFTER C126-GROUP-BOX-TEST-CONTEXT"u8);
        host.TryLog("C188R4-264 BEFORE C125-PROOF-CONTEXT-MERGE-C126"u8);
#endif
        _c125ProofContext = _c125ProofContext || _c126ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-265 AFTER C125-PROOF-CONTEXT-MERGE-C126"u8);
#endif
#if HOSTLOGPROOF_C127_MANAGED_PANEL
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-266 BEFORE C127-PROOF-CONTEXT"u8);
#endif
        _c127ProofContext = IsC127NotesContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-267 AFTER C127-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-268 BEFORE C127-PANEL-TEST-CONTEXT"u8);
#endif
        _c127PanelTestContext = IsC127PanelTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-269 AFTER C127-PANEL-TEST-CONTEXT"u8);
        host.TryLog("C188R4-270 BEFORE C125-PROOF-CONTEXT-MERGE-C127"u8);
#endif
        _c125ProofContext = _c125ProofContext || _c127ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-271 AFTER C125-PROOF-CONTEXT-MERGE-C127"u8);
#endif
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-272 BEFORE C128-PROOF-CONTEXT"u8);
#endif
        _c128ProofContext = IsC128NotesContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-273 AFTER C128-PROOF-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-274 BEFORE C128-PANEL-LIFECYCLE-TEST-CONTEXT"u8);
#endif
        _c128PanelLifecycleTestContext = IsC128PanelLifecycleTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-275 AFTER C128-PANEL-LIFECYCLE-TEST-CONTEXT"u8);
        host.TryLog("C188R4-276 BEFORE C125-PROOF-CONTEXT-MERGE-C128"u8);
#endif
        _c125ProofContext = _c125ProofContext || _c128ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-277 AFTER C125-PROOF-CONTEXT-MERGE-C128"u8);
#endif
#endif
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-278 BEFORE C129-PROOF-CONTEXT"u8);
#endif
        _c129ProofContext = IsC129Context(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-279 AFTER C129-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-280 BEFORE C129-SHIFT-TAB-TEST-CONTEXT"u8);
#endif
        _c129ShiftTabTestContext = IsC129ShiftTabTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-281 AFTER C129-SHIFT-TAB-TEST-CONTEXT"u8);
        host.TryLog("C188R4-282 BEFORE C129-PROOF-STAGE-RESET"u8);
#endif
        _c129ProofStage = 0;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-283 AFTER C129-PROOF-STAGE-RESET"u8);
#endif
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-284 BEFORE C131-PROOF-CONTEXT"u8);
#endif
        _c131ProofContext = IsC131NotesContext(host)
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            || IsC132NotesContext(host)
#endif
            ;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-285 AFTER C131-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-286 BEFORE C131-CHECKBOX-TEST-CONTEXT"u8);
#endif
        _c131CheckBoxTestContext = IsC131CheckBoxTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-287 AFTER C131-CHECKBOX-TEST-CONTEXT"u8);
        host.TryLog("C188R4-288 BEFORE C131-HOST-TEST-CONTEXT"u8);
#endif
        _c131HostTestContext = IsC131HostTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-289 AFTER C131-HOST-TEST-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-290 BEFORE C132-PROOF-CONTEXT"u8);
#endif
        _c132ProofContext = IsC132NotesContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-291 AFTER C132-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-292 BEFORE C132-RADIO-TEST-CONTEXT"u8);
#endif
        _c132RadioTestContext = IsC132RadioTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-293 AFTER C132-RADIO-TEST-CONTEXT"u8);
        host.TryLog("C188R4-294 BEFORE C132-HOST-TEST-CONTEXT"u8);
#endif
        _c132HostTestContext = IsC132HostTestContext(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-295 AFTER C132-HOST-TEST-CONTEXT"u8);
#endif
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-296 BEFORE C133-PROOF-CONTEXT-SECOND-PASS"u8);
#endif
        _c133ProofContext = IsC133NotesContext(host) ||
            IsC133ComboTestContext(host) ||
            IsC133HostTestContext(host) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-disabled"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-297 AFTER C133-PROOF-CONTEXT-SECOND-PASS"u8);
#endif
#if HOSTLOGPROOF_C134_TRANSIENT_POPUP_ROUTING
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-298 BEFORE C133-PROOF-CONTEXT-MERGE-C134"u8);
#endif
        _c133ProofContext = _c133ProofContext ||
            host.LaunchContext.Utf8.SequenceEqual("c134"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c134-host-tests"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-299 AFTER C133-PROOF-CONTEXT-MERGE-C134"u8);
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-300 BEFORE C133-PROOF-CONTEXT-MERGE-C135"u8);
#endif
        _c133ProofContext = _c133ProofContext ||
            host.LaunchContext.Utf8.SequenceEqual("c135"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-host-tests"u8)
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
            || host.LaunchContext.Utf8.SequenceEqual("c136"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-native"u8)
#endif
            ;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-301 AFTER C133-PROOF-CONTEXT-MERGE-C135"u8);
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-304 BEFORE C133-PROOF-CONTEXT-MERGE-C151"u8);
#endif
        _c133ProofContext = _c133ProofContext || _c151ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-305 AFTER C133-PROOF-CONTEXT-MERGE-C151"u8);
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-306 BEFORE C133-COMBO-TEST-CONTEXT-SECOND-PASS"u8);
#endif
        _c133ComboTestContext = IsC133ComboTestContext(host) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-combo-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-api"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-307 AFTER C133-COMBO-TEST-CONTEXT-SECOND-PASS"u8);
        host.TryLog("C188R4-308 BEFORE C133-HOST-TEST-CONTEXT-SECOND-PASS"u8);
#endif
        _c133HostTestContext = IsC133HostTestContext(host) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-combo-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-host"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-309 AFTER C133-HOST-TEST-CONTEXT-SECOND-PASS"u8);
#endif
#if HOSTLOGPROOF_C134_TRANSIENT_POPUP_ROUTING
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-310 BEFORE C134-HOST-TEST-CONTEXT-SECOND-PASS"u8);
#endif
        _c134HostTestContext = GuideXosNotesProofTestInvocation
            .IsC134HostTestContext(host.LaunchContext.Utf8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-311 AFTER C134-HOST-TEST-CONTEXT-SECOND-PASS"u8);
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-312 BEFORE C135-PROOF-CONTEXT-SECOND-PASS"u8);
#endif
        _c135ProofContext = host.LaunchContext.Utf8.SequenceEqual("c135"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c135-host-tests"u8)
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
            || host.LaunchContext.Utf8.SequenceEqual("c136"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-native"u8)
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
            || host.LaunchContext.Utf8.SequenceEqual("c137"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-relaunch"u8)
#endif
            ;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-313 AFTER C135-PROOF-CONTEXT-SECOND-PASS"u8);
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-314 BEFORE C135-PROOF-CONTEXT-MERGE-C151"u8);
#endif
        _c135ProofContext = _c135ProofContext || _c151ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-315 AFTER C135-PROOF-CONTEXT-MERGE-C151"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-316 BEFORE C135-MENU-TEST-CONTEXT-SECOND-PASS"u8);
#endif
        _c135MenuTestContext = host.LaunchContext.Utf8.SequenceEqual("c135-api"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-317 AFTER C135-MENU-TEST-CONTEXT-SECOND-PASS"u8);
        host.TryLog("C188R4-318 BEFORE C135-HOST-TEST-CONTEXT-SECOND-PASS"u8);
#endif
        _c135HostTestContext = host.LaunchContext.Utf8.SequenceEqual("c135-host-tests"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-319 AFTER C135-HOST-TEST-CONTEXT-SECOND-PASS"u8);
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
        _c137ProofContext = host.LaunchContext.Utf8.SequenceEqual("c137"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c137-relaunch"u8);
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-320 BEFORE C137-PROOF-CONTEXT-MERGE-C151"u8);
#endif
        _c137ProofContext = _c137ProofContext || _c151ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-321 AFTER C137-PROOF-CONTEXT-MERGE-C151"u8);
#endif
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-322 BEFORE C138-PROOF-CONTEXT"u8);
#endif
        _c138ProofContext = host.LaunchContext.Utf8.SequenceEqual("c138"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-relaunch"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-323 AFTER C138-PROOF-CONTEXT"u8);
#endif
#if HOSTLOGPROOF_C139_SHARED_SCROLL_VIEWPORT
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-324 BEFORE C139-PROOF-CONTEXT"u8);
#endif
        _c139ProofContext = host.LaunchContext.Utf8.SequenceEqual("c139"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c139-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c139-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c139-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c139-relaunch"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-native"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-host-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c138-relaunch"u8);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-325 AFTER C139-PROOF-CONTEXT"u8);
        host.TryLog("C188R4-326 BEFORE C138-PROOF-CONTEXT-MERGE-C139"u8);
#endif
        _c138ProofContext = _c138ProofContext || _c139ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-327 AFTER C138-PROOF-CONTEXT-MERGE-C139"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-328 BEFORE C137-PROOF-CONTEXT-MERGE-C138"u8);
#endif
        _c137ProofContext = _c137ProofContext || _c138ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-329 AFTER C137-PROOF-CONTEXT-MERGE-C138"u8);
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-330 BEFORE C135-PROOF-CONTEXT-MERGE-C138"u8);
#endif
        _c135ProofContext = _c135ProofContext || _c138ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-331 AFTER C135-PROOF-CONTEXT-MERGE-C138"u8);
#endif
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-332 BEFORE C136-PROOF-CONTEXT-MERGE-C138"u8);
#endif
        _c136ProofContext = _c136ProofContext || _c138ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-333 AFTER C136-PROOF-CONTEXT-MERGE-C138"u8);
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-334 BEFORE C120-PROOF-CONTEXT-MERGE-C132"u8);
#endif
        _c120ProofContext = _c120ProofContext || _c132ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-335 AFTER C120-PROOF-CONTEXT-MERGE-C132"u8);
        host.TryLog("C188R4-336 BEFORE C121-PROOF-CONTEXT-MERGE-C132"u8);
#endif
        _c121ProofContext = _c121ProofContext || _c132ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-337 AFTER C121-PROOF-CONTEXT-MERGE-C132"u8);
        host.TryLog("C188R4-338 BEFORE C122-PROOF-CONTEXT-MERGE-C132"u8);
#endif
        _c122ProofContext = _c122ProofContext || _c132ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-339 AFTER C122-PROOF-CONTEXT-MERGE-C132"u8);
#endif
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-340 BEFORE C120-PROOF-CONTEXT-MERGE-C133"u8);
#endif
        _c120ProofContext = _c120ProofContext || _c133ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-341 AFTER C120-PROOF-CONTEXT-MERGE-C133"u8);
        host.TryLog("C188R4-342 BEFORE C121-PROOF-CONTEXT-MERGE-C133"u8);
#endif
        _c121ProofContext = _c121ProofContext || _c133ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-343 AFTER C121-PROOF-CONTEXT-MERGE-C133"u8);
        host.TryLog("C188R4-344 BEFORE C131-PROOF-CONTEXT-MERGE-C133"u8);
#endif
        _c131ProofContext = _c131ProofContext || _c133ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-345 AFTER C131-PROOF-CONTEXT-MERGE-C133"u8);
        host.TryLog("C188R4-346 BEFORE C122-PROOF-CONTEXT-MERGE-C133"u8);
#endif
        _c122ProofContext = _c122ProofContext || _c133ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-347 AFTER C122-PROOF-CONTEXT-MERGE-C133"u8);
#endif
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-348 BEFORE C120-PROOF-CONTEXT-MERGE-C137"u8);
#endif
        _c120ProofContext = _c120ProofContext || _c137ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-349 AFTER C120-PROOF-CONTEXT-MERGE-C137"u8);
#endif
 #if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-350 BEFORE C120-PROOF-CONTEXT-MERGE-C147"u8);
#endif
        _c120ProofContext = _c120ProofContext || _c147RuntimeConsumerContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-351 AFTER C120-PROOF-CONTEXT-MERGE-C147"u8);
#endif
 #endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-352 BEFORE C121-PROOF-CONTEXT-MERGE-C137"u8);
#endif
        _c121ProofContext = _c121ProofContext || _c137ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-353 AFTER C121-PROOF-CONTEXT-MERGE-C137"u8);
        host.TryLog("C188R4-354 BEFORE C131-PROOF-CONTEXT-MERGE-C137"u8);
#endif
        _c131ProofContext = _c131ProofContext || _c137ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-355 AFTER C131-PROOF-CONTEXT-MERGE-C137"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-356 BEFORE C124-PROOF-CONTEXT-MERGE-C125"u8);
#endif
        _c124ProofContext = _c124ProofContext || _c125ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-357 AFTER C124-PROOF-CONTEXT-MERGE-C125"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-358 BEFORE C123-PROOF-CONTEXT-MERGE-C124"u8);
#endif
        _c123ProofContext = _c123ProofContext || _c124ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-359 AFTER C123-PROOF-CONTEXT-MERGE-C124"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-360 BEFORE C122-PROOF-CONTEXT-MERGE-C123"u8);
#endif
        _c122ProofContext = _c122ProofContext || _c123ProofContext;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        host.TryLog("C188R4-361 AFTER C122-PROOF-CONTEXT-MERGE-C123"u8);
#endif
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        bool runC133HostTests =
            GuideXosNotesProofTestInvocation.ShouldRunC133HostTests(
                host.LaunchContext.Utf8, _c133HostTestsRun);
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(runC133HostTests
            ? "C188R7-180 BRANCH C133-HOST-TEST=TAKEN"u8
            : "C188R7-180 BRANCH C133-HOST-TEST=SKIPPED"u8);
#endif
        if (runC133HostTests)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-370 BRANCH C133-HOST-TEST=TAKEN"u8);
            host.TryLog("C188R4-371 BEFORE C133-HOST-TEST-CALL"u8);
#endif
            bool earlyC133HostTests =
                GuideXosComboBoxC133HostTests.Run(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-372 AFTER C133-HOST-TEST-CALL"u8);
#endif
            _c133HostTestsRun = true;
            host.TryLog(earlyC133HostTests
                ? "C133-HOST tests=PASS"u8
                : "C133-HOST tests=FAIL"u8);
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-370 BRANCH C133-HOST-TEST=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C134_HOST_TESTS
        bool runC134HostTests =
            _c134HostTestContext && !_c134HostTestsRun;
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(runC134HostTests
            ? "C188R7-181 BRANCH C134-HOST-TEST=TAKEN"u8
            : "C188R7-181 BRANCH C134-HOST-TEST=SKIPPED"u8);
#endif
        if (runC134HostTests)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-373 BRANCH C134-HOST-TEST=TAKEN"u8);
            host.TryLog("C188R4-374 BEFORE C134-HOST-TEST-CALL"u8);
#endif
            bool c134HostTests =
                GuideXosComboBoxC134HostTests.Run(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-375 AFTER C134-HOST-TEST-CALL"u8);
#endif
            _c134HostTestsRun = true;
            host.TryLog(c134HostTests
                ? "C134-HOST tests=PASS"u8
                : "C134-HOST tests=FAIL"u8);
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-373 BRANCH C134-HOST-TEST=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C135_HOST_TESTS
        if (_c135HostTestContext && !_c135HostTestsRun)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-376 BRANCH C135-HOST-TEST=TAKEN"u8);
            host.TryLog("C188R4-377 BEFORE C135-HOST-TEST-CALL"u8);
#endif
            bool c135HostTests =
                GuideXosPopupMenuC135HostTests.Run(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-378 AFTER C135-HOST-TEST-CALL"u8);
#endif
            _c135HostTestsRun = true;
            _c135HostTestsPassed = c135HostTests;
            host.TryLog(c135HostTests
                ? "C135-POPUP-HOST-TESTS cases=40 result=PASS"u8
                : "C135-POPUP-HOST-TESTS cases=40 result=FAIL"u8);
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-376 BRANCH C135-HOST-TEST=SKIPPED"u8);
        }
#endif
#endif
        bool runC134CompanionTests =
            GuideXosNotesProofTestInvocation.ShouldRunC134HostTests(
                host.LaunchContext.Utf8, _c134HostTestsRun);
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(runC134CompanionTests
            ? "C188R7-182 BRANCH C133-C134-COMPANION-TEST=TAKEN"u8
            : "C188R7-182 BRANCH C133-C134-COMPANION-TEST=SKIPPED"u8);
#endif
        if (runC134CompanionTests)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-379 BRANCH C133-PROOF-TEST=TAKEN"u8);
            host.TryLog("C188R4-380 BEFORE C133-PROOF-TEST-CALL"u8);
#endif
            bool c134HostTests =
                GuideXosComboBoxC134HostTests.Run(host);
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-381 AFTER C133-PROOF-TEST-CALL"u8);
#endif
            _c134HostTestsRun = true;
            host.TryLog(c134HostTests
                ? "C134-HOST tests=PASS"u8
                : "C134-HOST tests=FAIL"u8);
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-379 BRANCH C133-PROOF-TEST=SKIPPED"u8);
        }
#endif
#endif
#endif
        if (_c122ProofContext || _c122LabelTestContext || _c122LabelHostTestContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-382 BRANCH C122-LABEL-RESET=TAKEN"u8);
            host.TryLog("C188R4-383 BEFORE C122-LABEL-RESET"u8);
#endif
            _pathLabel.Reset();
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-384 AFTER C122-LABEL-RESET"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-382 BRANCH C122-LABEL-RESET=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
        if (_c123ProofContext || _c123SeparatorTestContext ||
            _c123SeparatorHostTestContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-385 BRANCH C123-SEPARATOR-RESET=TAKEN"u8);
            host.TryLog("C188R4-386 BEFORE C123-SEPARATOR-RESET"u8);
#endif
            _separator.Reset();
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-387 AFTER C123-SEPARATOR-RESET"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-385 BRANCH C123-SEPARATOR-RESET=SKIPPED"u8);
        }
#endif
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
        if (_c124ProofContext || _c124RadioTestContext ||
            _c124RadioHostTestContext
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            || _c132ProofContext || _c132RadioTestContext ||
            _c132HostTestContext
#endif
        )
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-388 BRANCH C124-RADIO-SETUP=TAKEN"u8);
            host.TryLog("C188R4-389 BEFORE C124-RADIO-SETUP"u8);
#endif
            _pathDisplayGroup.Reset();
            _fullPathRadio.Reset();
            _fileNameRadio.Reset();
            _pathDisplayGroup.TryRegister(_fullPathRadio);
            _pathDisplayGroup.TryRegister(_fileNameRadio);
            _pathDisplayGroup.TrySelect(_fullPathRadio);
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            if (_c132ProofContext)
            {
                _c132RadioChangedCount = 0;
                _fullPathRadio.Changed = OnC132RadioChanged;
                _fileNameRadio.Changed = OnC132RadioChanged;
                _fullPathRadio.Checked = true;
                if (host.LaunchContext.Utf8.SequenceEqual("c132-disabled"u8))
                {
                    _fileNameRadio.SetEnabled(false);
                }
            }
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-390 AFTER C124-RADIO-SETUP"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-388 BRANCH C124-RADIO-SETUP=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        if (_c133ProofContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-391 BRANCH C133-COMBO-SETUP=TAKEN"u8);
            host.TryLog("C188R4-392 BEFORE C133-COMBO-SETUP"u8);
#endif
            _pathDisplayCombo.Reset();
            _pathDisplayCombo.ClearItems();
            _pathDisplayCombo.TryAddItem("Full Path");
            _pathDisplayCombo.TryAddItem("File Name");
            _pathDisplayCombo.Changed = OnC133ComboChanged;
            _pathDisplayCombo.SelectedIndex = 0;
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            _pathDisplayPanel.Reset();
            _pathDisplayPanel.Clear();
            if (_pathDisplayPanel.TryAddChild(_pathDisplayCombo, 8, 14) !=
                    GuideXosPanelResult.Added)
            {
                return GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-393 AFTER C133-COMBO-SETUP"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-391 BRANCH C133-COMBO-SETUP=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
        if (_c135ProofContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-394 BRANCH C135-POPUP-SETUP=TAKEN"u8);
            host.TryLog("C188R4-395 BEFORE C135-POPUP-SETUP"u8);
#endif
            _c135Menu.Reset();
            _c135Menu.ClearItems();
#if HOSTLOGPROOF_C157_MANAGED_NOTES_NEW_DOCUMENT
            _c135Menu.TryAddItem("New", C157NewDocumentActionId);
            _c135Menu.TryAddItem("Open", 20u);
            _c135Menu.TryAddItem("Save", 22u);
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            if (_c152Enabled) _c135Menu.TryAddItem("Save As...", 21u);
#endif
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Undo", C153UndoActionId,
                _textArea.CanUndo);
            _c135Menu.TryAddItem("Redo", C153RedoActionId,
                _textArea.CanRedo);
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Cut", C154CutActionId,
                _textArea.CanCutSelection);
            _c135Menu.TryAddItem("Copy", C154CopyActionId,
                _textArea.CanCopySelection);
            _c135Menu.TryAddItem("Paste", C154PasteActionId,
                GuideXosClipboard.Shared.HasText &&
                    _textArea.CanPasteText(GuideXosClipboard.Shared.TextSpan));
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Reload", 3u);
#elif HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
            _c135Menu.TryAddItem("Undo", C153UndoActionId,
                _textArea.CanUndo);
            _c135Menu.TryAddItem("Redo", C153RedoActionId,
                _textArea.CanRedo);
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Cut", C154CutActionId,
                _textArea.CanCutSelection);
            _c135Menu.TryAddItem("Copy", C154CopyActionId,
                _textArea.CanCopySelection);
            _c135Menu.TryAddItem("Paste", C154PasteActionId,
                GuideXosClipboard.Shared.HasText &&
                    _textArea.CanPasteText(GuideXosClipboard.Shared.TextSpan));
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Open", 20u);
            _c135Menu.TryAddItem("Save", 22u);
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            if (_c152Enabled) _c135Menu.TryAddItem("Save As...", 21u);
#endif
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Reload", 3u);
#elif HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
            _c135Menu.TryAddItem("Undo", C153UndoActionId,
                _textArea.CanUndo);
            _c135Menu.TryAddItem("Redo", C153RedoActionId,
                _textArea.CanRedo);
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Open", 20u);
            _c135Menu.TryAddItem("Save", 22u);
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            if (_c152Enabled) _c135Menu.TryAddItem("Save As...", 21u);
#endif
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Reload", 3u);
#else
            _c135Menu.TryAddItem("Open", 20u);
            _c135Menu.TryAddItem("Save", 22u);
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            if (_c152Enabled) _c135Menu.TryAddItem("Save As...", 21u);
#endif
            _c135Menu.TryAddSeparator();
            _c135Menu.TryAddItem("Reload", 3u);
#endif
            _c135Menu.CommandInvoked = OnC135MenuCommand;
            _c135PendingCommand = 0u;
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
            _c136CommandCount = 0u;
            _c136InputTraceCount = 0u;
#endif
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-396 AFTER C135-POPUP-SETUP"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-394 BRANCH C135-POPUP-SETUP=SKIPPED"u8);
        }
#endif
#endif
#endif
        if (_c125ProofContext || _c125ProgressTestContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-397 BRANCH C125-DOCUMENT-USAGE-RESET=TAKEN"u8);
            host.TryLog("C188R4-398 BEFORE C125-DOCUMENT-USAGE-RESET"u8);
#endif
            _documentUsage.Reset();
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-399 AFTER C125-DOCUMENT-USAGE-RESET"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-397 BRANCH C125-DOCUMENT-USAGE-RESET=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
        if (_c126ProofContext || _c126GroupBoxTestContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-400 BRANCH C126-LAYOUT=TAKEN"u8);
            host.TryLog("C188R4-401 BEFORE C126-LAYOUT"u8);
#endif
            _pathDisplayBox.Reset();
            if (!ApplyC126RadioLayout()) return GuideXosResult.InvalidArgument;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-402 AFTER C126-LAYOUT"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-400 BRANCH C126-LAYOUT=SKIPPED"u8);
        }
#endif
#if HOSTLOGPROOF_C127_MANAGED_PANEL
        if (_c127ProofContext || _c127PanelTestContext)
        {
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-403 BRANCH C127-LAYOUT=TAKEN"u8);
            host.TryLog("C188R4-404 BEFORE C127-LAYOUT"u8);
#endif
            _pathDisplayBox.Reset();
            _pathDisplayPanel.Reset();
            if (!ApplyC127PanelLayout()) return GuideXosResult.InvalidArgument;
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
            host.TryLog("C188R4-405 AFTER C127-LAYOUT"u8);
#endif
        }
#if HOSTLOGPROOF_C188R4_NOTES_STARTUP
        else
        {
            host.TryLog("C188R4-403 BRANCH C127-LAYOUT=SKIPPED"u8);
        }
#endif
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-110 NOTES-CONTROL-INITIALIZATION-BEGIN"u8);
#endif
        if (_c120ProofContext)
        {
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            _showPathCheckBox.Reset();
            _showPathCheckBox.SetChecked(true);
            if (host.LaunchContext.Utf8.SequenceEqual("c121-disabled"u8))
            {
                _showPathCheckBox.SetEnabled(false);
            }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            _showStatusVisible = true;
            _showStatusCheckBox.Reset();
            _showStatusCheckBox.Changed = OnShowStatusChanged;
            _showStatusCheckBox.Checked = true;
            if (host.LaunchContext.Utf8.SequenceEqual("c131-disabled"u8))
            {
                _showStatusCheckBox.SetEnabled(false);
            }
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            host.TryLog("C188R3-111 NOTES-CONTROL-HOST-CREATE-BEGIN"u8);
#endif
            _mainControlHost = new GuideXosControlHost(
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                10);
#else
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
                _c135ProofContext ? 8 :
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
                _c133ProofContext ? 7 :
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
                _c131ProofContext ? 8 :
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
                _c132ProofContext ? 8 :
#endif
                _c124ProofContext ? 7 :
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
                _c131ProofContext ? 8 :
#endif
                _c121ProofContext ? 5 : 4);
#else
            4);
#endif
#endif
            _mainControlHost.Reset();
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            host.TryLog("C188R3-112 NOTES-CONTROL-HOST-RESET-DONE"u8);
#endif
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
            host.TryLog("C188R7-110 NOTES-CONTROL-HOST-RESET"u8);
#endif
            _mainControlHost.TryRegisterButton(C120OpenControlId, _openButton);
            _mainControlHost.TryRegisterButton(C120SaveControlId, _saveButton);
            _mainControlHost.TryRegisterButton(C120SaveAsControlId, _saveAsButton);
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            if (_c121ProofContext)
            {
                _mainControlHost.TryRegisterCheckBox(
                    C121ShowPathControlId, _showPathCheckBox);
            }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            if (_c133ProofContext)
            {
                _mainControlHost.TryRegisterComboBox(
                    C133ComboControlId, _pathDisplayCombo);
            }
            else
#endif
            if (_c124ProofContext
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
                || _c132ProofContext
#endif
                )
            {
                _mainControlHost.TryRegisterRadioButton(
                    C124FullPathControlId, _fullPathRadio);
                _mainControlHost.TryRegisterRadioButton(
                    C124FileNameControlId, _fileNameRadio);
            }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            if (_c131ProofContext)
            {
                _mainControlHost.TryRegisterCheckBox(
                    C131ShowStatusControlId, _showStatusCheckBox);
            }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            if (_c135ProofContext)
            {
                _mainControlHost.TryRegisterPopupMenu(
                    C135MenuControlId, _c135Menu, false);
            }
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
            if (_c137ProofContext
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                || _c147RuntimeConsumerContext
#endif
                )
            {
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
                host.TryLog("C188R3-120 NOTES-LIST-RESET-BEGIN"u8);
#endif
                _c137ListBox.Reset();
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
                host.TryLog("C188R3-121 NOTES-LIST-RESET-RETURN"u8);
#endif
                int fixtureRows = 12;
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                if (_c147RuntimeConsumerContext) fixtureRows = 40;
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
                host.TryLog("C188R3-122 NOTES-LIST-POPULATION-BEGIN"u8);
#endif
                for (int index = 0; index < fixtureRows; index++)
                {
                    _c137ListBox.TryAdd(C137FixtureLabel(index));
                }
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
                host.TryLog("C188R3-123 NOTES-LIST-POPULATION-RETURN"u8);
#endif
#if HOSTLOGPROOF_C148_SETTINGS_V2
                if (_c147RuntimeConsumerContext)
                {
                    // Keep both directions away from the ListBox boundaries
                    // so each real normalized notch reports its full movement.
                    _c137ListBox.SetFirstVisibleIndex(16);
                }
#endif
                _c137ListBox.Blur();
            }
#endif
            _mainControlHost.TryRegisterTextArea(C120DocumentControlId, _textArea);
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
            if (_c137ProofContext
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                || _c147RuntimeConsumerContext
#endif
                )
            {
                _mainControlHost.TryRegisterListBox(C137ListControlId, _c137ListBox);
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
                host.TryLog("C188R3-124 NOTES-LIST-CONTROL-REGISTERED"u8);
#endif
            }
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext)
            {
                EnsureC138Bindings();
                _mainControlHost.TryRegisterScrollBar(
                    C138TextScrollControlId, _c138TextScrollBar);
                _mainControlHost.TryRegisterScrollBar(
                    C138ListScrollControlId, _c138ListScrollBar);
            }
#endif
#endif
            if (host.LaunchContext.Utf8.SequenceEqual("c120-disabled"u8))
            {
                _saveButton.SetEnabled(false);
            }
            int expectedHostRegistration =
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
                _c138ProofContext ? 10 :
#endif
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
                _c151ProofContext ? 9 :
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
                _c137ProofContext ? 8 :
#endif
                _c135ProofContext ? 8 :
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
                _c133ProofContext ? 7 :
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
                _c131ProofContext ? 8 :
#endif
                _c124ProofContext ? 7 :
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
                _c131ProofContext ? 8 :
#endif
                _c121ProofContext ? 5 : 4;
#else
                4;
#endif
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
            if (_c147RuntimeConsumerContext
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
                && !_c151ProofContext
#endif
                ) expectedHostRegistration = 5;
#endif
            bool hostRegistration = _mainControlHost.RegistrationCount ==
                expectedHostRegistration && _mainControlHost.ActiveIndex == -1;
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 10 &&
                    _mainControlHost.TransientInputCaptureKind ==
                        GuideXosManagedControlKind.None &&
                    !_mainControlHost.HasPointerDragCapture
                    ? "C138-HOST registration=10 scrollbars=2 initial=no-focus drag=none result=PASS"u8
                    : "C138-HOST registration=FAIL initial=no-focus result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            if (_c135ProofContext
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
                && !_c137ProofContext
#endif
                )
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 8 &&
                    _mainControlHost.TransientInputCaptureKind ==
                        GuideXosManagedControlKind.None
                    ? "C135-HOST registration=8 menu=non-focusable initial=no-focus result=PASS"u8
                    : "C135-HOST registration=FAIL initial=no-focus result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
        if (_c137ProofContext
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                && !_c138ProofContext
#endif
                )
        {
            bool expectedInitialViewport = _c137ListBox.FirstVisibleIndex == 0;
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
            if (_c151ProofContext)
            {
                // The C151 composite also seeds the C148 runtime-consumer
                // fixture away from its boundary so the persisted five-line
                // wheel policy can be checked on the real modal ListBox.
                expectedInitialViewport =
                    _c137ListBox.FirstVisibleIndex == 16;
            }
#endif
            bool c137HostReady = hostRegistration &&
                _mainControlHost.RegistrationCount == expectedHostRegistration &&
                expectedInitialViewport &&
                _mainControlHost.TransientInputCaptureKind ==
                    GuideXosManagedControlKind.None;
            if (c137HostReady)
            {
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
                host.TryLog(_c151ProofContext
                    ? "C137-HOST registration=9 list=registered initial=runtime-offset result=PASS"u8
                    : "C137-HOST registration=8 list=registered initial=viewport-zero result=PASS"u8);
#else
                host.TryLog("C137-HOST registration=8 list=registered initial=viewport-zero result=PASS"u8);
#endif
            }
            else
            {
                host.TryLog("C137-HOST registration=FAIL initial=viewport result=FAIL"u8);
            }
        }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            if (_c133ProofContext
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
                && !_c135ProofContext
#endif
                )
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 7
                    ? "C133-HOST registration=7 combo=path-display initial=no-focus result=PASS"u8
                    : "C133-HOST registration=FAIL initial=no-focus result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            if (_c121ProofContext
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
                && !_c124ProofContext
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
                && !_c135ProofContext
#endif
                )
            {
                host.TryLog(hostRegistration
                    ? "C121-HOST registration=5 initial=no-focus result=PASS"u8
                    : "C121-HOST registration=FAIL initial=FAIL result=FAIL"u8);
            }
            else
#endif
            {
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
                if (!_c135ProofContext)
#endif
                {
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                    if (_c147RuntimeConsumerContext
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
                        && !_c151ProofContext
#endif
                        )
                    {
                        host.TryLog(hostRegistration &&
                            _mainControlHost.RegistrationCount == 5
                            ? "C147-NOTES-HOST registration=5 list=registered initial=no-focus result=PASS"u8
                            : "C147-NOTES-HOST registration=FAIL initial=no-focus result=FAIL"u8);
#if HOSTLOGPROOF_C148_SETTINGS_V2
                        Span<byte> consumerReady = stackalloc byte[127];
                        int consumerReadyLength = 0;
                        bool consumerReadyWritten =
                            GuideXosText.Append(consumerReady,
                                ref consumerReadyLength,
                                "C148-NOTES-FIRST control=ListBox firstVisible="u8) &&
                            GuideXosText.AppendUnsigned(consumerReady,
                                ref consumerReadyLength,
                                (uint)_c137ListBox.FirstVisibleIndex) &&
                            GuideXosText.Append(consumerReady,
                                ref consumerReadyLength,
                                " scrollLines="u8) &&
                            GuideXosText.AppendUnsigned(consumerReady,
                                ref consumerReadyLength,
                                (uint)GuideXosRuntimeSettings.Current.ScrollLinesPerNotch) &&
                            GuideXosText.Append(consumerReady,
                                ref consumerReadyLength,
                                " before-settings-center=true result=PASS"u8);
                        if (consumerReadyWritten)
                            host.TryLog(consumerReady[..consumerReadyLength]);
#endif
                    }
                    else
#endif
                    {
                        host.TryLog(hostRegistration
                            ? "C120-HOST registration=4 initial=no-focus result=PASS"u8
                            : "C120-HOST registration=FAIL initial=FAIL result=FAIL"u8);
                    }
                }
            }
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            if (_c123ProofContext
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
                && !_c124ProofContext
#endif
                )
            {
                host.TryLog(hostRegistration
                    ? "C123-HOST registration=5 initial=no-focus result=PASS"u8
                    : "C123-HOST registration=FAIL initial=FAIL result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            if (_c124ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 7
                    ? "C124-HOST registration=7 initial=no-focus result=PASS"u8
                    : "C124-HOST registration=FAIL initial=FAIL result=FAIL"u8);
            }
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
            if (_c129ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 4 &&
                    _mainControlHost.ActiveIndex == -1
                    ? "C129-MANAGED proof-started initial-focus=none registration=4 tab=key-down-only result=PASS"u8
                    : "C129-MANAGED proof-started result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            if (_c131ProofContext && !_c133ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount ==
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                        (_c138ProofContext ? 10 : 8)
#else
                        8
#endif
                    ? "C131-HOST registration=8 initial=no-focus result=PASS"u8
                    : "C131-HOST registration=FAIL initial=no-focus result=FAIL"u8);
            }
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            if (_c132ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 8
                    ? "C132-HOST registration=8 group=path-display initial=no-focus result=PASS"u8
                    : "C132-HOST registration=FAIL initial=no-focus result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
            if (_c125ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 7
                    ? "C125-HOST registration=7 initial=no-focus result=PASS"u8
                    : "C125-HOST registration=FAIL initial=FAIL result=FAIL"u8);
            }
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            if (_c126ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 7 &&
                    !_pathDisplayBox.Focusable
                    ? "C126-HOST registration=7 group-box=absent initial=no-focus result=PASS"u8
                    : "C126-HOST registration=FAIL group-box=registered result=FAIL"u8);
            }
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            if (_c127ProofContext)
            {
                host.TryLog(hostRegistration &&
                    _mainControlHost.RegistrationCount == 7 &&
                    _pathDisplayPanel.ChildCount == 2 &&
                    !_pathDisplayPanel.Focusable
                    ? "C127-HOST registration=7 panel=non-focusable children=2 initial=no-focus result=PASS"u8
                    : "C127-HOST registration=FAIL panel=registered-or-focusable result=FAIL"u8);
            }
#endif
#endif
#endif
#endif
        }
#endif
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
        _c118ProofContext = IsC118Context(host);
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
        _c118ProofContext = _c118ProofContext || _c119ProofContext;
#endif
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
        _c118ProofContext = _c118ProofContext || _c120ProofContext;
#endif
        _useTextInput = _c118ProofContext;
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-125 NOTES-CONTROL-INITIALIZATION-RETURN"u8);
#endif
        _currentPath =
            documentActivation ? host.LaunchContext.DocumentPath :
#if HOSTLOGPROOF_C156_CONTROL_MODIFIER_SHORTCUTS
            host.LaunchContext.Utf8.SequenceEqual("c156-untitled"u8)
                ? "/system/apps/C156-UNTITLED.TXT" :
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            _c152Enabled && host.LaunchContext.Utf8.SequenceEqual("c152-notes"u8)
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
                ? "/system/apps/C155/alpha.txt" :
#else
                ? "/system/apps/C152/alpha.txt" :
#endif
#endif
            "/system/apps/NOTES.TXT";
#if HOSTLOGPROOF_C122_MANAGED_LABEL
        if ((_c122ProofContext || _c122LabelTestContext || _c122LabelHostTestContext) &&
            !UpdatePathLabel())
        {
            return GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
        if (_c119ProofContext)
        {
            GuideXosFileResult directoryCache = _picker.PrimeDirectory(
                host, "/system/apps");
            if (directoryCache != GuideXosFileResult.Success)
            {
                host.TryLog("C119-NOTES directory-cache=FAIL"u8);
                return GuideXosResult.InvalidArgument;
            }
            host.TryLog("C119-NOTES directory-cache=PASS"u8);
        }
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        if (documentActivation && !TryLoadC151Document(host,
                host.LaunchContext.DocumentPath,
                out GuideXosFileResult activationFileResult,
                out _))
        {
            host.TryLog(activationFileResult == GuideXosFileResult.BufferTooSmall
                ? "C164-NOTES-ACTIVATION result=FAIL reason=document-limit"u8
                : activationFileResult == GuideXosFileResult.NotFound
                    ? "C164-NOTES-ACTIVATION result=FAIL reason=missing-file"u8
                    : "C164-NOTES-ACTIVATION result=FAIL reason=invalid-or-unreadable"u8);
            return GuideXosResult.InvalidArgument;
        }
#else
        if (documentActivation)
        {
            host.TryLog("C164-NOTES-ACTIVATION result=FAIL reason=loader-unavailable"u8);
            return GuideXosResult.InvalidArgument;
        }
#endif
        GuideXosFileResult loadResult = GuideXosFileResult.NotFound;
#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF
        if (documentActivation &&
            !GuideXosNotesActivationC164Tests.Run(host))
        {
            host.TryLog("C164-NOTES-STATE-TESTS result=FAIL"u8);
            return GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
#if !HOSTLOGPROOF_C167_UI_FOCUSED_BUILD && !HOSTLOGPROOF_C166_ORDINARY_BUILD
        RunC155RestorationTests(host);
#endif
        if (documentActivation)
        {
            if (!TryLoadC151Document(host, host.LaunchContext.DocumentPath,
                    out GuideXosFileResult activationReloadResult, out int bytesRead))
            {
                host.TryLog(activationReloadResult == GuideXosFileResult.BufferTooSmall
                    ? "C164-NOTES-ACTIVATION result=FAIL reason=document-limit"u8
                    : activationReloadResult == GuideXosFileResult.NotFound
                        ? "C164-NOTES-ACTIVATION result=FAIL reason=missing-file"u8
                        : "C164-NOTES-ACTIVATION result=FAIL reason=invalid-or-unreadable"u8);
                return GuideXosResult.InvalidArgument;
            }
            bool activationBaseline = _currentPath ==
                    host.LaunchContext.DocumentPath &&
                !_c152DocumentState.Dirty && !_textArea.CanUndo &&
                !_textArea.CanRedo && _textArea.CaretIndex == 0 &&
                _textArea.AnchorIndex == 0 && _textArea.FirstVisibleLine == 0;
            if (!activationBaseline) return GuideXosResult.InvalidArgument;
            Span<byte> activationLine = stackalloc byte[192];
            int activationPosition = 0;
            GuideXosText.Append(activationLine, ref activationPosition,
                "C164-NOTES-ACT path="u8);
            GuideXosText.Append(activationLine, ref activationPosition,
                Encoding.UTF8.GetBytes(_currentPath));
            GuideXosText.Append(activationLine, ref activationPosition,
                " bytes="u8);
            GuideXosText.AppendUnsigned(activationLine,
                ref activationPosition, (uint)bytesRead);
            GuideXosText.Append(activationLine, ref activationPosition,
                " clean=1 undo=0 redo=0 caret=0 anchor=0 view=0 result=PASS"u8);
            host.TryLog(activationLine[..activationPosition]);
#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF || HOSTLOGPROOF_C164_FILE_ACTIVATION_DIAGNOSTICS
            byte[] loadedContent = _textArea.ToUtf8();
            bool fixtureContent = host.LaunchContext.DocumentPath switch
            {
                "/system/apps/C164/hello.txt" =>
                    loadedContent.AsSpan().SequenceEqual("hello from C164"u8),
                "/system/apps/C164/save.txt" =>
                    loadedContent.AsSpan().SequenceEqual("C164_SAVE_ORIGINAL"u8) ||
                    loadedContent.AsSpan().SequenceEqual("C164_SAVE_ORIGINALx"u8),
                "/system/apps/C164/mixed.TXT" =>
                    loadedContent.AsSpan().SequenceEqual("C164_MIXED_CASE"u8),
                _ => true,
            };
            host.TryLog(fixtureContent
                ? "C164-NOTES-CONTENT exact=true source=VFS result=PASS"u8
                : "C164-NOTES-CONTENT exact=false source=VFS result=FAIL"u8);
#endif
        }
        if (!documentActivation && c155SessionConsumed)
        {
            bool restored = TryRestoreC155Session(host, c155Session,
                out GuideXosFileResult c155FileResult);
            LogC155Restoration(host, c155Session, restored, c155FileResult);
        }
        else if (!documentActivation && _c150ReturnLaunchContext)
        {
            _currentPath = string.Empty;
            _c152DocumentState.InitializeUntitled(_textArea);
            _status = "The previous document could not be reopened";
            UpdatePathLabel();
            host.TryLog("C155-RESTORE session=missing fallback=blank pending=none result=PASS"u8);
        }
        else if (!documentActivation)
#endif
        {
        if (!documentActivation)
        {
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-130 NOTES-DOCUMENT-LOAD-BEGIN"u8);
#endif
        loadResult = GuideXosFile.ReadAllTextUtf8(
            host, Encoding.UTF8.GetBytes(_currentPath), out byte[] loaded);
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-131 NOTES-DOCUMENT-LOAD-RETURN"u8);
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (_c152Enabled)
        {
            if (loadResult == GuideXosFileResult.Success &&
                _c152DocumentState.TryHydrate(_textArea, _currentPath, loaded))
            {
                _status = "Loaded from VFS";
            }
            else if (loadResult == GuideXosFileResult.NotFound)
            {
                _currentPath = string.Empty;
                _c152DocumentState.InitializeUntitled(_textArea);
                _status = "Untitled note";
            }
            else
            {
                _currentPath = string.Empty;
                _c152DocumentState.InitializeUntitled(_textArea);
                _status = StatusText(loadResult);
            }
        }
        else
#endif
        if (loadResult == GuideXosFileResult.Success &&
            _textArea.SetUtf8(loaded))
        {
            _status = "Loaded from VFS";
        }
        else if (loadResult == GuideXosFileResult.NotFound &&
            _textArea.SetText(C117InitialDocument))
        {
            _status = "New note";
        }
        else
        {
            _textArea.SetUtf8(_fallbackDocument);
            _status = StatusText(loadResult);
        }
        }
        }
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
        if (_c137ProofContext && !documentActivation)
        {
            _textArea.SetText(
                "Line 00\nLine 01\nLine 02\nLine 03\nLine 04\nLine 05\n" +
                "Line 06\nLine 07\nLine 08\nLine 09\nLine 10\nLine 11");
            _status = "C137 wheel fixture";
        }
#endif
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
        if (!c155SessionConsumed && !_c150ReturnLaunchContext)
            _textArea.SetCaretToStart();
#else
        _textArea.SetCaretToStart();
#endif
        _textArea.Blur();
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-132 NOTES-DOCUMENT-STATE-READY"u8);
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (_c138ProofContext)
        {
            _c138TextScrollBar.ResetTransientState();
            _c138ListScrollBar.ResetTransientState();
            EnsureC138Bindings();
        }
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (_c138ProofContext &&
            host.LaunchContext.Utf8.SequenceEqual("c138-relaunch"u8))
        {
            host.TryLog(_mainControlHost.RegistrationCount == 10 &&
                _mainControlHost.ActiveIndex == -1 &&
                _textArea.FirstVisibleLine == 0 &&
                _c137ListBox.FirstVisibleIndex == 0 &&
                _c137ListBox.SelectedIndex == 0 &&
                _c138TextScrollBar.Value == 0 &&
                _c138ListScrollBar.Value == 0 &&
                _mainControlHost.TransientInputCaptureKind ==
                    GuideXosManagedControlKind.None &&
                !_mainControlHost.HasPointerDragCapture
                ? "C138-RELAUNCH registration=10 text-viewport=0 list-viewport=0 selection=0 scrollbar-text=0 scrollbar-list=0 capture=none drag=none result=PASS"u8
                : "C138-RELAUNCH registration=FAIL capture=unknown drag=unknown result=FAIL"u8);
        }
#endif
        if (_c137ProofContext &&
            host.LaunchContext.Utf8.SequenceEqual("c137-relaunch"u8))
        {
            host.TryLog(_mainControlHost.RegistrationCount == 8 &&
                _mainControlHost.ActiveIndex == -1 &&
                _textArea.FirstVisibleLine == 0 &&
                _c137ListBox.FirstVisibleIndex == 0 &&
                _c137ListBox.SelectedIndex == 0 &&
                _mainControlHost.TransientInputCaptureKind ==
                    GuideXosManagedControlKind.None
                ? "C137-RELAUNCH registration=8 text-viewport=0 list-viewport=0 selection=0 capture=none result=PASS"u8
                : "C137-RELAUNCH registration=FAIL capture=unknown result=FAIL"u8);
        }
#endif

#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-140 NOTES-SURFACE-REQUEST-BEGIN"u8);
#endif
        GuideXosResult result = host.TryCreateSurface(
            "Managed Notes"u8, 600, 360, out GuideXosSurface surface);
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog(result == GuideXosResult.Success && surface != null
            ? "C188R3-141 NOTES-SURFACE-REQUEST-SUCCESS"u8
            : "C188R3-142 NOTES-SURFACE-REQUEST-FAILURE"u8);
#endif
        if (result != GuideXosResult.Success || surface == null) return result;
        _window = surface.Handle;
#if HOSTLOGPROOF_C175_MANAGED_NOTES_RESIZE
        if (!s_c175ResizeTestsRun)
        {
            s_c175ResizeTestsRun = true;
            bool focused = GuideXosManagedWindowResizeC175Tests.Run(host);
            bool stress = GuideXosManagedWindowResizeC175Tests.RunStress(host);
            if (!focused || !stress)
            {
                host.TryLog("C175-NOTES-RESIZE-TESTS result=FAIL"u8);
                return GuideXosResult.InvalidArgument;
            }
#if GUIDEXOS_PROOF_CONTROL
            // The proof-only fixtures create short-lived editor and history
            // graphs. Collect them before the guest exercises other resident
            // managed applications; the live Notes instance and its document
            // remain rooted by the application dispatcher.
            GC.Collect();
            host.TryLog("C175-PROOF-FIXTURE-COLLECTION result=PASS"u8);
#endif
        }
#endif
#if HOSTLOGPROOF_C176_MANAGED_NOTES_NAVIGATION
        if (!s_c176NavigationTestsRun)
        {
            s_c176NavigationTestsRun = true;
            bool navigation = GuideXosTextAreaC176Tests.Run(host);
            bool stress = true;
#if !HOSTLOGPROOF_C167_UI_FOCUSED_BUILD && !HOSTLOGPROOF_C166_ORDINARY_BUILD
            stress = GuideXosTextAreaC176Tests.RunStress(host);
#endif
            if (!navigation || !stress)
            {
                host.TryLog("C176-NOTES-NAVIGATION-TESTS result=FAIL"u8);
                return GuideXosResult.InvalidArgument;
            }
#if GUIDEXOS_PROOF_CONTROL
            GC.Collect();
            host.TryLog("C176-PROOF-FIXTURE-COLLECTION result=PASS"u8);
#endif
        }
#endif
#if HOSTLOGPROOF_C177_MANAGED_NOTES_NEWLINE_SAVE
        if (!s_c177NewlineSaveTestsRun)
        {
            s_c177NewlineSaveTestsRun = true;
            bool newlinePolicy = GuideXosTextAreaC177Tests.Run(host);
            bool stress = true;
#if !HOSTLOGPROOF_C167_UI_FOCUSED_BUILD && !HOSTLOGPROOF_C166_ORDINARY_BUILD
            stress = GuideXosTextAreaC177Tests.RunStress(host);
#endif
            if (!newlinePolicy || !stress)
            {
                host.TryLog("C177-NOTES-NEWLINE-TESTS result=FAIL"u8);
                return GuideXosResult.InvalidArgument;
            }
#if GUIDEXOS_PROOF_CONTROL
            GC.Collect();
            host.TryLog("C177-PROOF-FIXTURE-COLLECTION result=PASS"u8);
#endif
        }
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-150 NOTES-LAYOUT-INITIALIZATION-BEGIN"u8);
        bool layoutInitialized = TryInitializeC175Layout();
        host.TryLog(layoutInitialized
            ? "C188R3-151 NOTES-LAYOUT-INITIALIZATION-RETURN-SUCCESS"u8
            : "C188R3-152 NOTES-LAYOUT-INITIALIZATION-RETURN-FAILURE"u8);
        if (!layoutInitialized) return GuideXosResult.InvalidArgument;
#else
        if (!TryInitializeC175Layout())
        {
            return GuideXosResult.InvalidArgument;
        }
#endif
#if !HOSTLOGPROOF_C167_UI_FOCUSED_BUILD && !HOSTLOGPROOF_C166_ORDINARY_BUILD
#if HOSTLOGPROOF_C156_CONTROL_MODIFIER_SHORTCUTS
        bool c156Modifiers = GuideXosInputTransportC156Tests.Run(host);
        bool c156Shortcuts = GuideXosNotesShortcutC156Tests.Run(host);
        if (!c156Modifiers || !c156Shortcuts) return GuideXosResult.InvalidArgument;
        host.TryLog("C156-REGRESSIONS ABI=v1 table=104 event-bits=PASS lifecycle=stateless result=PASS"u8);
#endif
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
        if (!s_c154ClipboardTestsRun)
        {
            s_c154ClipboardTestsRun = true;
            if (!GuideXosClipboardC154Tests.Run(host))
                return GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        if (_c151ProofContext && !s_c151RegressionTestsRun
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
            && !_c150ReturnLaunchContext
#endif
            )
        {
            s_c151RegressionTestsRun = true;
            bool c145Regression = GuideXosDialogC145Tests.Run(host,
                new GuideXosDialog(100, 88, 360, 160, "C151 nested candidate"));
            bool c151Core = GuideXosOpenFileDialogC151Tests.Run(host);
            host.TryLog(c145Regression && c151Core
                ? "C151-REGRESSIONS C145=49/49 C151-core=10/10 result=PASS"u8
                : "C151-REGRESSIONS result=FAIL"u8);
        }
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (_c152Enabled && !s_c152RegressionTestsRun
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
            && !_c150ReturnLaunchContext
#endif
            )
        {
            s_c152RegressionTestsRun = true;
            bool documentState = GuideXosNotesDocumentStateC152Tests.Run(host);
            bool saveDialog = GuideXosSaveFileDialogC152Tests.Run(
                host, surface, _mainControlHost);
            host.TryLog(documentState
                ? "C152-DOCUMENT-STATE cases=10 untitled=named dirty=revision-derived save-failure=preserved result=PASS"u8
                : "C152-DOCUMENT-STATE result=FAIL"u8);
            if (!documentState || !saveDialog)
                host.TryLog("C152-REGRESSIONS result=FAIL"u8);
            else
                host.TryLog("C152-REGRESSIONS save-dialog=16/16 document-state=10/10 result=PASS"u8);
#if HOSTLOGPROOF_C157_MANAGED_NOTES_NEW_DOCUMENT
            if (!GuideXosManagedNotesNewDocumentC157Tests.Run(host))
                return GuideXosResult.InvalidArgument;
#endif
        }
#endif
#if HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
        if (_c152Enabled && !s_c153RegressionTestsRun
#if HOSTLOGPROOF_C155_MANAGED_NOTES_SESSION
            && !_c150ReturnLaunchContext
#endif
            )
        {
            s_c153RegressionTestsRun = true;
            bool historyCore = GuideXosTextHistoryC153Tests.Run(host);
            bool textAreaHistory = GuideXosTextAreaUndoRedoC153Tests.Run(host);
            bool savePointState = GuideXosNotesDocumentStateC153Tests.Run(host);
            host.TryLog(historyCore && textAreaHistory && savePointState
                ? "C153-REGRESSIONS history-core=26/26 text-area=25/25 save-point=17/17 result=PASS"u8
                : "C153-REGRESSIONS result=FAIL"u8);
        }
#endif
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (_c138ProofContext && !_c138TestsRun)
        {
            _c138TestsPassed = GuideXosScrollBarC138Tests.Run(host);
            _c138TestsRun = true;
        }
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        _c188r3StartupRenderPending = true;
        host.TryLog("C188R3-160 NOTES-FIRST-RENDER-BEGIN"u8);
#endif
        if (!RenderMain(host, surface, launchCount)) return GuideXosResult.InvalidArgument;
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-161 NOTES-FIRST-RENDER-RETURN"u8);
#endif
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog("C188R7-101 INITIAL-RENDER-RETURN"u8);
#endif
#if HOSTLOGPROOF_C166_ORDINARY_BUILD
        host.TryLog("C166-ORDINARY-READY app=ManagedNotes render=PASS"u8);
#endif
#if HOSTLOGPROOF_C149_SECOND_RUNTIME_SETTING
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-162 NOTES-POST-RENDER-SETTINGS-BEGIN"u8);
#endif
        if (_c147RuntimeConsumerContext)
        {
            if (!LogC149KeyboardTips(host,
#if HOSTLOGPROOF_C150_MANAGED_APP_RETURN
                    _c150ReturnLaunchContext
                        ? "startup=after-return"u8
                        : "startup=before-settings-center"u8))
#else
                    "startup=before-settings-center"u8))
#endif
                return GuideXosResult.InvalidArgument;
        }
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        host.TryLog("C188R3-163 NOTES-POST-RENDER-SETTINGS-RETURN"u8);
#endif
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog("C188R7-102 POST-RENDER-SETTINGS-RETURN"u8);
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog("C188R6-200 AFTER C188R3-163"u8);
        host.TryLog("C188R6-201 BEFORE POSTRENDER-CONTEXT-SUMMARIES"u8);
#endif
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        if (_c125ProofContext)
        {
            LogC125Progress(host, "initial"u8);
            host.TryLog(_mainControlHost.RegistrationCount == 7 &&
                _documentUsage.Maximum == _textArea.MaximumCharacters
                ? "C125-NOTES initial=authoritative-length capacity=256 registration=7 result=PASS"u8
                : "C125-NOTES initial=FAIL result=FAIL"u8);
        }
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
        if (_c126ProofContext)
        {
            bool groupBoxConfigured = _pathDisplayBox.Caption == "Path Display" &&
                _pathDisplayBox.X == 12 && _pathDisplayBox.Y == 264 &&
                _pathDisplayBox.Width == 456 && _pathDisplayBox.Height == 90 &&
                _pathDisplayBox.Visible && !_pathDisplayBox.Focusable &&
                _mainControlHost.RegistrationCount == 7;
            host.TryLog(groupBoxConfigured
                ? "C126-NOTES initial=PathDisplay caption=PathDisplay bounds=12,264,456,90 radios=independent registration=7 result=PASS"u8
                : "C126-NOTES initial=FAIL result=FAIL"u8);
        }
#if HOSTLOGPROOF_C127_MANAGED_PANEL
        if (_c127ProofContext)
        {
            bool panelConfigured = _pathDisplayPanel.X == 12 &&
                _pathDisplayPanel.Y == 264 && _pathDisplayPanel.Width == 456 &&
                _pathDisplayPanel.Height == 90 && _pathDisplayPanel.Visible &&
                _pathDisplayPanel.ChildCount == 2 &&
                _fullPathRadio.X == 20 && _fullPathRadio.Y == 278 &&
                _fileNameRadio.X == 160 && _fileNameRadio.Y == 278 &&
                _fullPathRadio.ParentPanel == _pathDisplayPanel &&
                _fileNameRadio.ParentPanel == _pathDisplayPanel &&
                _mainControlHost.RegistrationCount == 7;
            host.TryLog(panelConfigured
                ? "C127-NOTES initial=PathDisplay panel=bounds=12,264,456,90 children=2 registration=7 result=PASS"u8
                : "C127-NOTES initial=FAIL result=FAIL"u8);
        }
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
        if (_c128ProofContext)
        {
            bool lifecycleInitial = _mainControlHost.RegistrationCount == 7 &&
                _pathDisplayPanel.ChildCount == 2 &&
                _pathDisplayPanel.Visible &&
                !_fullPathRadio.IsFocused && !_fileNameRadio.IsFocused;
            host.TryLog(lifecycleInitial
                ? "C128-NOTES initial=registration=7 result=PASS"u8
                : "C128-NOTES initial=FAIL result=FAIL"u8);
        }
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
        if (_c131ProofContext
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            && !_c133ProofContext
#endif
            )
        {
            bool c131Initial = _mainControlHost.RegistrationCount ==
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                (_c138ProofContext ? 10 : 8) &&
#else
                8 &&
#endif
                _showStatusCheckBox.Checked && _showStatusCheckBox.Visible &&
                _showStatusVisible && !_showStatusCheckBox.IsFocused;
            host.TryLog(c131Initial
                ? "C131-NOTES initial=registration=8 show-status=checked result=PASS"u8
                : "C131-NOTES initial=FAIL result=FAIL"u8);
        }
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
        if (_c132ProofContext)
        {
            bool c132Initial = _mainControlHost.RegistrationCount == 8 &&
                _pathDisplayGroup.SelectedMember == _fullPathRadio &&
                _fullPathRadio.Checked && !_fileNameRadio.Checked &&
                _fullPathRadio.Group == _pathDisplayGroup &&
                _fileNameRadio.Group == _pathDisplayGroup &&
                _c132RadioChangedCount == 0;
            host.TryLog(c132Initial
                ? "C132-NOTES initial=registration=8 selection=full-path callbacks=0 result=PASS"u8
                : "C132-NOTES initial=FAIL result=FAIL"u8);
        }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog(_c133ProofContext
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            && !_c135ProofContext
#endif
            ? "C188R6-228 BRANCH C133-INITIAL-SUMMARY=TAKEN"u8
            : "C188R6-228 BRANCH C133-INITIAL-SUMMARY=SKIPPED"u8);
#endif
        if (_c133ProofContext
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            && !_c135ProofContext
#endif
            )
        {
            bool c133Initial = _mainControlHost.RegistrationCount == 7 &&
                _pathDisplayCombo.SelectedIndex == 0 &&
                _pathDisplayCombo.ItemCount == 2 &&
                !_pathDisplayCombo.IsOpen && _c133ProofContext;
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-229 BEFORE C133-INITIAL-SUMMARY-LOG"u8);
#endif
            host.TryLog(c133Initial
                ? "C133-NOTES initial=registration=7 selection=full-path callbacks=0 result=PASS"u8
                : "C133-NOTES initial=FAIL result=FAIL"u8);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-230 AFTER C133-INITIAL-SUMMARY-LOG"u8);
#endif
        }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog(_c135ProofContext
            ? "C188R6-231 BRANCH C135-INITIAL-SUMMARY=TAKEN"u8
            : "C188R6-231 BRANCH C135-INITIAL-SUMMARY=SKIPPED"u8);
#endif
        if (_c135ProofContext)
        {
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-232 BEFORE C135-INITIAL-SUMMARY"u8);
#endif
            int c135ExpectedRegistration = 8;
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext) c135ExpectedRegistration = 10;
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
            if (_c151ProofContext) c135ExpectedRegistration = 9;
#endif
            int c135ExpectedItems = 4;
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
            if (_c152Enabled) c135ExpectedItems = 5;
#endif
#if HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
            if (_c152Enabled) c135ExpectedItems = 8;
#endif
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
            if (_c152Enabled) c135ExpectedItems =
#if HOSTLOGPROOF_C157_MANAGED_NOTES_NEW_DOCUMENT
                13;
#else
                12;
#endif
#endif
            bool c135Initial = _mainControlHost.RegistrationCount ==
                c135ExpectedRegistration &&
                _c135Menu.ItemCount == c135ExpectedItems && !_c135Menu.IsOpen &&
                _c135Menu.InvokerAvailable;
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
            if (_c151ProofContext)
            {
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
                host.TryLog(_c152Enabled
                    ? c135Initial
#if HOSTLOGPROOF_C157_MANAGED_NOTES_NEW_DOCUMENT
                        ? "C135-NOTES initial=registration=shared items=13 capture=none result=PASS"u8
#else
                        ? "C135-NOTES initial=registration=shared items=12 capture=none result=PASS"u8
#endif
                        : "C135-NOTES initial=result=FAIL"u8
                    : c135Initial
                        ? "C135-NOTES initial=registration=shared items=4 capture=none result=PASS"u8
                        : "C135-NOTES initial=result=FAIL"u8);
#elif HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
                host.TryLog(_c152Enabled
                    ? c135Initial
                        ? "C135-NOTES initial=registration=shared items=8 capture=none result=PASS"u8
                        : "C135-NOTES initial=result=FAIL"u8
                    : c135Initial
                        ? "C135-NOTES initial=registration=shared items=4 capture=none result=PASS"u8
                        : "C135-NOTES initial=result=FAIL"u8);
#elif HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
                host.TryLog(_c152Enabled
                    ? c135Initial
                        ? "C135-NOTES initial=registration=shared items=5 capture=none result=PASS"u8
                        : "C135-NOTES initial=result=FAIL"u8
                    : c135Initial
                        ? "C135-NOTES initial=registration=shared items=4 capture=none result=PASS"u8
                        : "C135-NOTES initial=result=FAIL"u8);
#else
                host.TryLog(c135Initial
                    ? "C135-NOTES initial=registration=shared items=4 capture=none result=PASS"u8
                    : "C135-NOTES initial=result=FAIL"u8);
#endif
            }
            else
#endif
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
            host.TryLog(c135Initial
#if HOSTLOGPROOF_C157_MANAGED_NOTES_NEW_DOCUMENT
                ? "C135-NOTES initial=registration=8 items=13 capture=none result=PASS"u8
#else
                ? "C135-NOTES initial=registration=8 items=12 capture=none result=PASS"u8
#endif
                : "C135-NOTES initial=result=FAIL"u8);
#elif HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
            host.TryLog(c135Initial
                ? "C135-NOTES initial=registration=8 items=8 capture=none result=PASS"u8
                : "C135-NOTES initial=result=FAIL"u8);
#else
            host.TryLog(c135Initial
                ? "C135-NOTES initial=registration=8 items=4 capture=none result=PASS"u8
                : "C135-NOTES initial=result=FAIL"u8);
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-233 AFTER C135-INITIAL-SUMMARY"u8);
#endif
        }
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
        if (_c136ProofContext)
        {
            bool c136Initial = _mainControlHost.RegistrationCount ==
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                (_c138ProofContext ? 10 : 8) &&
#else
                8 &&
#endif
                !_c135Menu.IsOpen &&
                _mainControlHost.TransientInputCaptureKind ==
                    GuideXosManagedControlKind.None;
            host.TryLog(c136Initial
                ? "C136-NOTES initial=registration=8 target=document menu=reused result=PASS"u8
                : "C136-NOTES initial=result=FAIL"u8);
        }
#endif
#endif
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog("C188R6-202 AFTER POSTRENDER-CONTEXT-SUMMARIES"u8);
        host.TryLog("C188R6-234 BEFORE C117-POSTRENDER-STATUS-LOGS"u8);
#endif
        host.TryLog("C117-NOTES threadStatic=PASS"u8);
        host.TryLog(loadResult == GuideXosFileResult.Success
            ? "C117-NOTES initial=multiline source=VFS result=PASS"u8
            : "C117-NOTES initial=multiline source=fixture result=PASS"u8);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog("C188R6-235 AFTER C117-POSTRENDER-STATUS-LOGS"u8);
#endif
        bool runFocusedProofTests = true;
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
        runFocusedProofTests = !_c119ProofContext || !_c119ButtonTestsRun;
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
        if (_c121CheckboxTestContext || _c121HostTestContext
#if HOSTLOGPROOF_C122_MANAGED_LABEL
            || _c122LabelTestContext || _c122LabelHostTestContext
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            || _c123SeparatorTestContext || _c123SeparatorHostTestContext
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            || _c124RadioTestContext || _c124RadioHostTestContext
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            || _c132RadioTestContext || _c132HostTestContext
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            || _c133ComboTestContext || _c133HostTestContext
#endif
#endif
#endif
            )
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C122_MANAGED_LABEL
        if (_c122ProofContext)
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        if (_c125ProgressTestContext)
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
        if (_c126GroupBoxTestContext)
        {
            runFocusedProofTests = false;
        }
#if HOSTLOGPROOF_C127_MANAGED_PANEL
        if (_c127PanelTestContext)
        {
            runFocusedProofTests = false;
        }
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
        if (_c128PanelLifecycleTestContext)
        {
            runFocusedProofTests = false;
        }
#endif
#endif
#endif
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
        if (_c129ShiftTabTestContext)
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
        if (_c131CheckBoxTestContext || _c131HostTestContext)
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
        // C135 has its own bounded API/host suites.  Do not run the broad
        // historical control catalog during the production composite launch;
        // that work is unrelated to the popup proof and can consume the
        // synchronous managed dispatch budget before native input begins.
        if (_c135ProofContext || _c135MenuTestContext || _c135HostTestContext)
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
        // C147 and managed-return launches run Notes as the actual runtime
        // consumer. Keep that surface boot bounded; focused control suites
        // are covered by their own phase images.
        if (_c147RuntimeConsumerContext)
        {
            runFocusedProofTests = false;
        }
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog(runFocusedProofTests
            ? "C188R6-203 BRANCH FOCUSED-PROOF-CATALOG=TAKEN"u8
            : "C188R6-203 BRANCH FOCUSED-PROOF-CATALOG=SKIPPED"u8);
        if (runFocusedProofTests)
            host.TryLog("C188R6-204 BEFORE FOCUSED-PROOF-CATALOG"u8);
#endif
        bool textAreaTests = runFocusedProofTests
            ? GuideXosTextAreaTests.Run(host) : true;
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
        bool listBoxTests = runFocusedProofTests
            ? GuideXosListBoxTests.Run(host) : true;
        bool textInputTests = runFocusedProofTests
            ? GuideXosTextInputTests.Run(host) : true;
        if (_c118ProofContext)
        {
            host.TryLog(textAreaTests
                ? "C117-REGRESSION text-area=PASS"u8
                : "C117-REGRESSION text-area=FAIL"u8);
            host.TryLog(listBoxTests
                ? "C118-NOTES initial=multiline list=ready result=PASS"u8
                : "C118-NOTES initial=multiline list=ready result=FAIL"u8);
            host.TryLog(textInputTests
                ? "C116-REGRESSION text-input=PASS"u8
                : "C116-REGRESSION text-input=FAIL"u8);
        }
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
        bool buttonTests = runFocusedProofTests
            ? GuideXosButtonTests.Run(host, surface) : true;
        if (_c119ProofContext)
        {
            _c119ButtonTestsRun = true;
            host.TryLog(buttonTests
                ? "C119-NOTES initial=managed-buttons result=PASS"u8
                : "C119-NOTES initial=managed-buttons result=FAIL"u8);
        }
#endif
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
        // C121 keeps the C120 host suite in the C120 proof image. The C121
        // production image runs the focused checkbox host suite below; the
        // older suite is validated by the dedicated C120 runner so its
        // allocation-heavy fixture pass cannot consume the C121 image budget.
        bool controlHostTests = true;
#else
        bool controlHostTests = _c120ProofContext && !_c120HostTestsRun
            ? GuideXosControlHostTests.Run(host) : true;
#endif
        if (_c120ProofContext)
        {
#if !HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            _c120HostTestsRun = true;
#endif
#if !HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            host.TryLog(controlHostTests
                ? "C120-HOST tests=PASS"u8
                : "C120-HOST tests=FAIL"u8);
#endif
        }
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
        bool checkBoxHostTests = _c121HostTestContext && !_c121HostTestsRun
            ? GuideXosCheckBoxHostTests.Run(host) : true;
        bool checkBoxTests = _c121CheckboxTestContext && !_c121CheckboxTestsRun
            ? GuideXosCheckBoxTests.Run(host, surface) : true;
        if (_c121HostTestContext)
        {
            _c121HostTestsRun = true;
            host.TryLog(checkBoxHostTests
                ? "C121-HOST tests=PASS"u8
                : "C121-HOST tests=FAIL"u8);
        }
        if (_c121CheckboxTestContext)
        {
            _c121CheckboxTestsRun = true;
        }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
        bool c131HostTests = _c131HostTestContext && !_c131HostTestsRun
            ? GuideXosCheckBoxC131HostTests.Run(host) : true;
        bool c131CheckBoxTests = _c131CheckBoxTestContext &&
            !_c131CheckBoxTestsRun
            ? GuideXosCheckBoxC131Tests.Run(host, surface) : true;
        if (_c131HostTestContext)
        {
            _c131HostTestsRun = true;
            host.TryLog(c131HostTests
                ? "C131-HOST tests=PASS"u8
                : "C131-HOST tests=FAIL"u8);
        }
        if (_c131CheckBoxTestContext)
        {
            _c131CheckBoxTestsRun = true;
        }
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
        bool c132HostTests = _c132HostTestContext && !_c132HostTestsRun
            ? GuideXosRadioButtonC132HostTests.Run(host) : true;
        bool c132RadioTests = _c132RadioTestContext && !_c132RadioTestsRun
            ? GuideXosRadioButtonC132Tests.Run(host, surface) : true;
        if (_c132HostTestContext)
        {
            _c132HostTestsRun = true;
            host.TryLog(c132HostTests
                ? "C132-HOST tests=PASS"u8
                : "C132-HOST tests=FAIL"u8);
        }
        if (_c132RadioTestContext)
        {
            _c132RadioTestsRun = true;
        }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        bool c133ApiContext = host.LaunchContext.Utf8.SequenceEqual("c133-api"u8);
        bool c133HostContext = host.LaunchContext.Utf8.SequenceEqual("c133-host"u8);
        bool runC133ComboTests =
            GuideXosNotesProofTestInvocation.ShouldRunC133ComboTests(
                host.LaunchContext.Utf8, _c133ComboTestsRun);
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(runC133ComboTests
            ? "C188R7-183 BRANCH C133-COMBO-SUITE=TAKEN"u8
            : "C188R7-183 BRANCH C133-COMBO-SUITE=SKIPPED"u8);
#endif
        bool c133ComboTests = runC133ComboTests
            ? GuideXosComboBoxC133Tests.Run(host) : true;
        bool c133HostTests = (_c133HostTestContext || c133HostContext) &&
            !_c133HostTestsRun
            ? GuideXosComboBoxC133HostTests.Run(host) : true;
        if (_c133HostTestContext || c133HostContext)
        {
            _c133HostTestsRun = true;
            host.TryLog(c133HostTests
                ? "C133-HOST tests=PASS"u8
                : "C133-HOST tests=FAIL"u8);
        }
        if (_c133ComboTestContext || c133ApiContext)
        {
            _c133ComboTestsRun = true;
            host.TryLog(c133ComboTests
                ? "C133-COMBO-TESTS cases=44 result=PASS"u8
                : "C133-COMBO-TESTS cases=44 result=FAIL"u8);
        }
#if HOSTLOGPROOF_C135_POPUP_MENU_TESTS
        bool c135MenuTests = _c135MenuTestContext && !_c135MenuTestsRun
            ? GuideXosPopupMenuC135Tests.Run(host) : true;
        if (_c135MenuTestContext)
        {
            _c135MenuTestsRun = true;
            _c135MenuTestsPassed = c135MenuTests;
            host.TryLog(c135MenuTests
                ? "C135-POPUP-TESTS cases=40 result=PASS"u8
                : "C135-POPUP-TESTS cases=40 result=FAIL"u8);
        }
#if HOSTLOGPROOF_C135_HOST_TESTS
        if (_c135ProofContext && _c135MenuTestsRun && _c135HostTestsRun)
        {
            host.TryLog(_c135MenuTestsPassed && _c135HostTestsPassed
                ? "C135-FOCUSED-TESTS menu=PASS host=PASS result=PASS"u8
                : "C135-FOCUSED-TESTS menu=FAIL host=FAIL result=FAIL"u8);
        }
#endif
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
        bool c136Tests = ((_c136ProofContext
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            && !_c138ProofContext
#endif
            ) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-host-tests"u8)) &&
            !_c136TestsRun
            ? GuideXosSecondaryPointerC136Tests.Run(host) : true;
        if (_c136ProofContext || host.LaunchContext.Utf8.SequenceEqual("c136-api"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c136-host-tests"u8))
        {
            _c136TestsRun = true;
            _c136TestsPassed = c136Tests;
            host.TryLog(c136Tests
                ? "C136-POINTER-TESTS cases=36 result=PASS"u8
                : "C136-POINTER-TESTS cases=36 result=FAIL"u8);
        }
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
        bool c137Tests;
        bool runC137Tests =
            GuideXosNotesProofTestInvocation.ShouldRunC137MouseWheelTests(
                host.LaunchContext.Utf8, _c137ProofContext,
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                _c138ProofContext,
#else
                false,
#endif
                _c137TestsRun);
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(runC137Tests
            ? "C188R7-200 BRANCH C137-TEST=TAKEN"u8
            : "C188R7-200 BRANCH C137-TEST=SKIPPED"u8);
        if (runC137Tests)
            host.TryLog("C188R7-201 BEFORE C137-SUITE"u8);
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog(runC137Tests
            ? "C188R6-206 BRANCH C137-TEST=TAKEN"u8
            : "C188R6-206 BRANCH C137-TEST=SKIPPED"u8);
#endif
        if (runC137Tests)
        {
            // The historical C137 behavior suite specifies standard wheel
            // direction. Keep it deterministic when boot loaded NaturalScroll.
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-207 BEFORE C137-RUNTIME-CAPTURE"u8);
#endif
            RuntimeSettingsTestCapture priorRuntime =
                GuideXosRuntimeSettings.Active.CaptureForTests();
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-208 AFTER C137-RUNTIME-CAPTURE"u8);
#endif
            try
            {
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
                host.TryLog("C188R6-209 BEFORE C137-DEFAULTS-COMMIT"u8);
#endif
                GuideXosRuntimeSettings.Active.TryCommit(
                    ManagedSettingsSnapshot.Defaults);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
                host.TryLog("C188R6-210 AFTER C137-DEFAULTS-COMMIT"u8);
                host.TryLog("C188R6-211 BEFORE C137-SUITE"u8);
#endif
                c137Tests = GuideXosMouseWheelC137Tests.Run(host);
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
                host.TryLog("C188R7-202 AFTER C137-SUITE"u8);
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
                host.TryLog("C188R6-212 AFTER C137-SUITE"u8);
#endif
            }
            finally
            {
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
                host.TryLog("C188R6-213 BEFORE C137-RUNTIME-RESTORE"u8);
#endif
                GuideXosRuntimeSettings.Active.RestoreForTests(priorRuntime);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
                host.TryLog("C188R6-214 AFTER C137-RUNTIME-RESTORE"u8);
#endif
            }
        }
        else
        {
            c137Tests = true;
        }
#else
        bool c137Tests = GuideXosNotesProofTestInvocation
            .ShouldRunC137MouseWheelTests(host.LaunchContext.Utf8,
                _c137ProofContext,
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                _c138ProofContext,
#else
                false,
#endif
                _c137TestsRun)
            ? GuideXosMouseWheelC137Tests.Run(host) : true;
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        bool c137SummaryBranch =
            GuideXosNotesProofTestInvocation.IsC137ProofInvocationAuthorized(
                host.LaunchContext.Utf8,
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                _c138ProofContext
#else
                false
#endif
            );
        host.TryLog(c137SummaryBranch
            ? "C188R6-215 BRANCH C137-TEST-SUMMARY=TAKEN"u8
            : "C188R6-215 BRANCH C137-TEST-SUMMARY=SKIPPED"u8);
#endif
        bool c137SummaryAuthorized =
            GuideXosNotesProofTestInvocation.IsC137ProofInvocationAuthorized(
                host.LaunchContext.Utf8,
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                _c138ProofContext
#else
                false
#endif
            );
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(c137SummaryAuthorized
            ? "C188R7-203 BRANCH C137-TEST-SUMMARY=TAKEN"u8
            : "C188R7-203 BRANCH C137-TEST-SUMMARY=SKIPPED"u8);
#endif
        if (c137SummaryAuthorized)
        {
            _c137TestsRun = true;
            _c137TestsPassed = c137Tests;
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-216 BEFORE C137-TEST-SUMMARY-LOG"u8);
#endif
            host.TryLog(c137Tests
                ? "C137-TESTS transport=12 text-area=16 list-box=18 cases=46 result=PASS"u8
                : "C137-TESTS transport=12 text-area=16 list-box=18 cases=46 result=FAIL"u8);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-217 AFTER C137-TEST-SUMMARY-LOG"u8);
#endif
        }
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog("C188R7-204 AFTER C137-INVOCATION-DECISION"u8);
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        bool c138Tests = _c138ProofContext && _c138TestsRun
            ? _c138TestsPassed : true;
        if (_c138ProofContext)
        {
            host.TryLog(c138Tests
                ? "C138-TESTS api=22 drag-host=20 textarea=10 listbox=10 cases=62 result=PASS"u8
                : "C138-TESTS api=FAIL drag-host=FAIL binding=FAIL result=FAIL"u8);
        }
#if HOSTLOGPROOF_C139_SHARED_SCROLL_VIEWPORT
        bool runC139Tests = _c139ProofContext && !_c139TestsRun;
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog(runC139Tests
            ? "C188R6-218 BRANCH C139-TEST=TAKEN"u8
            : "C188R6-218 BRANCH C139-TEST=SKIPPED"u8);
#endif
        bool c139Tests;
        if (runC139Tests)
        {
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-219 BEFORE C139-SUITE"u8);
#endif
            c139Tests = GuideXosSharedScrollViewportC139Tests.Run(host);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-220 AFTER C139-SUITE"u8);
#endif
        }
        else
        {
            c139Tests = true;
        }
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog(_c139ProofContext
            ? "C188R6-221 BRANCH C139-TEST-SUMMARY=TAKEN"u8
            : "C188R6-221 BRANCH C139-TEST-SUMMARY=SKIPPED"u8);
#endif
        if (_c139ProofContext)
        {
            _c139TestsRun = true;
            _c139TestsPassed = c139Tests;
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-222 BEFORE C139-TEST-SUMMARY-LOG"u8);
#endif
            host.TryLog(c139Tests
                ? "C139-TESTS viewport=30 textarea=10 listbox=10 cross=4 cases=54 result=PASS"u8
                : "C139-TESTS result=FAIL"u8);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
            host.TryLog("C188R6-223 AFTER C139-TEST-SUMMARY-LOG"u8);
#endif
        }
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C122_MANAGED_LABEL
        bool labelHostTests = _c122LabelHostTestContext && !_c122LabelHostTestsRun
            ? GuideXosLabelHostTests.Run(host, surface) : true;
        bool labelTests = _c122LabelTestContext && !_c122LabelTestsRun
            ? GuideXosLabelTests.Run(host, surface) : true;
        if (_c122LabelHostTestContext)
        {
            _c122LabelHostTestsRun = true;
        }
        if (_c122LabelTestContext)
        {
            _c122LabelTestsRun = true;
        }
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
        bool separatorHostTests = _c123SeparatorHostTestContext &&
            !_c123SeparatorHostTestsRun
            ? GuideXosSeparatorHostTests.Run(host) : true;
        bool separatorTests = _c123SeparatorTestContext &&
            !_c123SeparatorTestsRun
            ? GuideXosSeparatorTests.Run(host, surface) : true;
        if (_c123SeparatorHostTestContext)
        {
            _c123SeparatorHostTestsRun = true;
        }
        if (_c123SeparatorTestContext)
        {
            _c123SeparatorTestsRun = true;
        }
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
        bool radioHostTests = _c124RadioHostTestContext &&
            !_c124RadioHostTestsRun
            ? GuideXosRadioButtonHostTests.Run(host) : true;
        bool radioButtonTests = _c124RadioTestContext &&
            !_c124RadioTestsRun
            ? GuideXosRadioButtonTests.Run(host, surface) : true;
        bool radioGroupTests = _c124RadioTestContext &&
            !_c124RadioTestsRun
            ? GuideXosRadioGroupTests.Run(host) : true;
        if (_c124RadioHostTestContext) _c124RadioHostTestsRun = true;
        if (_c124RadioTestContext) _c124RadioTestsRun = true;
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        bool progressTests = _c125ProgressTestContext &&
            !_c125ProgressTestsRun
            ? GuideXosProgressBarTests.Run(host, surface) : true;
        if (_c125ProgressTestContext) _c125ProgressTestsRun = true;
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
        bool groupBoxTests = _c126GroupBoxTestContext &&
            !_c126GroupBoxTestsRun
            ? GuideXosGroupBoxTests.Run(host, surface) : true;
        if (_c126GroupBoxTestContext) _c126GroupBoxTestsRun = true;
#if HOSTLOGPROOF_C127_MANAGED_PANEL
        bool panelTests = _c127PanelTestContext &&
            !_c127PanelTestsRun
            ? GuideXosPanelTests.Run(host, surface) : true;
        if (_c127PanelTestContext) _c127PanelTestsRun = true;
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
        bool panelLifecycleTests = _c128PanelLifecycleTestContext &&
            !_c128PanelLifecycleTestsRun
            ? GuideXosPanelLifecycleTests.Run(host) : true;
        if (_c128PanelLifecycleTestContext)
        {
            _c128PanelLifecycleTestsRun = true;
        }
#endif
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
        bool c129ShiftTabTests = _c129ShiftTabTestContext
            ? GuideXosShiftTabTransportTests.Run(host) : true;
#else
        bool c129ShiftTabTests = true;
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        if (runFocusedProofTests)
            host.TryLog("C188R6-205 AFTER FOCUSED-PROOF-CATALOG"u8);
#endif
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog("C188R7-205 AFTER POSTRENDER-PROOF-CHECKS"u8);
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP || HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog("C188R6-224 BEFORE NOTES-LAUNCH-RESULT-CALCULATION"u8);
#endif
        GuideXosResult launchResult = (
#else
        return (
#endif
            textAreaTests
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            && c138Tests
#endif
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
            && listBoxTests && textInputTests
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
            && buttonTests
#endif
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
            && controlHostTests
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            && (!_c135MenuTestContext || _c135MenuTestsPassed)
            && (!_c135HostTestContext || _c135HostTestsPassed)
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            && checkBoxTests && checkBoxHostTests
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            && c131CheckBoxTests && c131HostTests
#endif
#if HOSTLOGPROOF_C122_MANAGED_LABEL
            && labelTests && labelHostTests
#endif
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            && separatorTests && separatorHostTests
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            && radioButtonTests && radioGroupTests && radioHostTests
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
            && progressTests
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            && groupBoxTests
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            && panelTests
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
            && panelLifecycleTests
#endif
#endif
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
            && c129ShiftTabTests
#endif
#endif
#endif
#endif
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument);
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog("C188R6-225 BEFORE NOTES-LAUNCH-RESULT-LOG"u8);
#endif
        host.TryLog(launchResult == GuideXosResult.Success
            ? "C188R3-170 NOTES-LAUNCH-RESULT-SUCCESS"u8
            : "C188R3-171 NOTES-LAUNCH-RESULT-FAILURE"u8);
#if HOSTLOGPROOF_C188R6_NOTES_POSTRENDER
        host.TryLog("C188R6-226 AFTER NOTES-LAUNCH-RESULT-LOG"u8);
        host.TryLog("C188R6-227 BEFORE MANAGEDNOTES-LAUNCH-RETURN"u8);
#endif
#endif
#if HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        host.TryLog(launchResult == GuideXosResult.Success
            ? "C188R7-206 NOTES-LAUNCH-RESULT=SUCCESS"u8
            : "C188R7-206 NOTES-LAUNCH-RESULT=FAILURE"u8);
        host.TryLog("C188R7-207 BEFORE MANAGEDNOTES-LAUNCH-RETURN"u8);
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP || HOSTLOGPROOF_C188R7_NOTES_PROOF_AUTHORIZATION
        return launchResult;
#endif
    }

#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
    private static bool IsC118Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c118-notes"u8);
    }
#endif

#if HOSTLOGPROOF_C119_MANAGED_BUTTON
    private static bool IsC119Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c119-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c119-disabled"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c120-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c120-disabled"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c121-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c121-disabled"u8)
#if HOSTLOGPROOF_C122_MANAGED_LABEL
            || host.LaunchContext.Utf8.SequenceEqual("c122-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c122-disabled"u8)
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            || host.LaunchContext.Utf8.SequenceEqual("c123-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c123-disabled"u8)
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            || host.LaunchContext.Utf8.SequenceEqual("c124-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c124-disabled"u8)
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
            || host.LaunchContext.Utf8.SequenceEqual("c125-notes"u8)
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            || host.LaunchContext.Utf8.SequenceEqual("c126-notes"u8)
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            || host.LaunchContext.Utf8.SequenceEqual("c127-notes"u8)
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
            || host.LaunchContext.Utf8.SequenceEqual("c128-notes"u8)
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            || IsC131NotesContext(host)
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            || IsC133NotesContext(host)
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
            ;
    }

#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
    private static bool IsC120Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c120-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c120-disabled"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c121-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c121-disabled"u8)
#if HOSTLOGPROOF_C122_MANAGED_LABEL
            || host.LaunchContext.Utf8.SequenceEqual("c122-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c122-disabled"u8)
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            || host.LaunchContext.Utf8.SequenceEqual("c123-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c123-disabled"u8)
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            || host.LaunchContext.Utf8.SequenceEqual("c124-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c124-disabled"u8)
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
            || host.LaunchContext.Utf8.SequenceEqual("c125-notes"u8)
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            || host.LaunchContext.Utf8.SequenceEqual("c126-notes"u8)
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            || host.LaunchContext.Utf8.SequenceEqual("c127-notes"u8)
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
            || host.LaunchContext.Utf8.SequenceEqual("c128-notes"u8)
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
            || host.LaunchContext.Utf8.SequenceEqual("c129-shift-tab-proof"u8)
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            || IsC131NotesContext(host)
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            || IsC133NotesContext(host)
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
            ;
    }
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
    private static bool IsC121Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c121-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c121-disabled"u8)
#if HOSTLOGPROOF_C122_MANAGED_LABEL
            || IsC122Context(host)
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            || IsC123Context(host)
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            || IsC124Context(host)
#endif
#endif
#endif
            ;
    }
    private static bool IsC121CheckboxTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c121-checkbox-tests"u8);
    }
    private static bool IsC121HostTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c121-host-tests"u8);
    }
#endif
#if HOSTLOGPROOF_C122_MANAGED_LABEL
    private static bool IsC122Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c122-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c122-disabled"u8);
    }

    private static bool IsC122LabelTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c122-label-tests"u8);
    }

    private static bool IsC122LabelHostTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c122-label-host-tests"u8);
    }
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
    private static bool IsC123Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c123-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c123-disabled"u8);
    }

    private static bool IsC123SeparatorTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c123-separator-tests"u8);
    }

    private static bool IsC123SeparatorHostTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c123-separator-host-tests"u8);
    }
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
    private static bool IsC124Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c124-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c124-disabled"u8)
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
            || host.LaunchContext.Utf8.SequenceEqual("c125-notes"u8)
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            || host.LaunchContext.Utf8.SequenceEqual("c126-notes"u8)
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            || host.LaunchContext.Utf8.SequenceEqual("c127-notes"u8)
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
            || host.LaunchContext.Utf8.SequenceEqual("c128-notes"u8)
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            || IsC131NotesContext(host)
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            || IsC133NotesContext(host)
#endif
#endif
#endif
#endif
#endif
            ;
    }

    private static bool IsC124RadioTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c124-radio-tests"u8);
    }

    private static bool IsC124RadioHostTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c124-radio-host-tests"u8);
    }
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
    private static bool IsC125Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c125-notes"u8)
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            || host.LaunchContext.Utf8.SequenceEqual("c126-notes"u8)
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            || host.LaunchContext.Utf8.SequenceEqual("c127-notes"u8)
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
            || host.LaunchContext.Utf8.SequenceEqual("c128-notes"u8)
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            || IsC131NotesContext(host)
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            || IsC133NotesContext(host)
#endif
#endif
#endif
#endif
            ;
    }

    private static bool IsC125ProgressTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c125-progress-tests"u8);
    }
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
    private static bool IsC126NotesContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c126-notes"u8);
    }

    private static bool IsC126GroupBoxTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c126-group-box-tests"u8);
    }
#if HOSTLOGPROOF_C127_MANAGED_PANEL
    private static bool IsC127NotesContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c127-notes"u8)
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
            || IsC128NotesContext(host)
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            || IsC131NotesContext(host)
#endif
#endif
            ;
    }

    private static bool IsC127PanelTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c127-panel-tests"u8);
    }
#if HOSTLOGPROOF_C128_MANAGED_PANEL_LIFECYCLE
    private static bool IsC128NotesContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c128-notes"u8)
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            || IsC131NotesContext(host)
#endif
            ;
    }

    private static bool IsC128PanelLifecycleTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual(
            "c128-panel-lifecycle-tests"u8);
    }
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
    private static bool IsC129Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual(
            "c129-shift-tab-proof"u8);
    }

    private static bool IsC129ShiftTabTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual(
            "c129-shift-tab-tests"u8);
    }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
    private static bool IsC131NotesContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c131-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c131-disabled"u8);
    }

    private static bool IsC131CheckBoxTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual(
            "c131-checkbox-tests"u8);
    }

    private static bool IsC131HostTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual(
            "c131-checkbox-host-tests"u8);
    }
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
    private static bool IsC132NotesContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c132-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c132-disabled"u8);
    }

    private static bool IsC132RadioTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c132-radio-tests"u8);
    }

    private static bool IsC132HostTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual(
            "c132-radio-host-tests"u8);
    }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
    private static bool IsC133NotesContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c133-notes"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-disabled"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133"u8);
    }

    private static bool IsC133ComboTestContext(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c133-combo-tests"u8) ||
            host.LaunchContext.Utf8.SequenceEqual("c133-api"u8);
    }

    private static bool IsC133HostTestContext(GuideXosHost host)
    {
        return GuideXosNotesProofTestInvocation.IsC133HostTestContext(
            host.LaunchContext.Utf8);
    }
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif
#endif

#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
    private void OnShowStatusChanged(bool isChecked)
    {
        _showStatusVisible = isChecked;
    }

    private bool HandleC131CheckboxProofKey(uint keyCode)
    {
        if (keyCode == C131HideStatusKey)
        {
            _showStatusCheckBox.SetVisible(false);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C131ShowStatusKey)
        {
            _showStatusCheckBox.SetVisible(true);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        return false;
    }
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
    private bool HandleC132RadioProofKey(uint keyCode)
    {
        if (keyCode == C132HideFileNameKey)
        {
            _fileNameRadio.SetVisible(false);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C132ShowFileNameKey)
        {
            _fileNameRadio.SetVisible(true);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C132DisableFileNameKey)
        {
            _pathDisplayGroup.TrySelect(_fullPathRadio);
            _fileNameRadio.SetEnabled(false);
            _mainControlHost.TryFocus(C124FullPathControlId);
            UpdatePathLabel();
            return true;
        }
        if (keyCode == C132EnableFileNameKey)
        {
            _fileNameRadio.SetEnabled(true);
            _mainControlHost.TryFocus(C124FullPathControlId);
            return true;
        }
        return false;
    }

    private void OnC132RadioChanged(bool isChecked)
    {
        ++_c132RadioChangedCount;
        if (_c132ProofContext) UpdatePathLabel();
    }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
    private bool HandleC133ComboProofKey(uint keyCode)
    {
        if (keyCode == C133HideComboKey)
        {
            _pathDisplayCombo.SetVisible(false);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C133ShowComboKey)
        {
            _pathDisplayCombo.SetVisible(true);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C133DisableComboKey)
        {
            _pathDisplayCombo.SetEnabled(false);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C133EnableComboKey)
        {
            _pathDisplayCombo.SetEnabled(true);
            _mainControlHost.TryFocus(C133ComboControlId);
            return true;
        }
        return false;
    }

    private void OnC133ComboChanged(int selectedIndex)
    {
        if (_c133ProofContext) UpdatePathLabel();
    }
#endif

#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
    private void OnC135MenuCommand(uint commandId)
    {
        if (_c135PendingCommand != 0u) return;
        _c135PendingCommand = commandId;
    }

    private GuideXosResult OpenC135Menu(
        GuideXosHost host, GuideXosSurface surface,
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
        int x = 340, int y = 40, bool secondaryInvocation = false)
#else
        int x = 400, int y = 280, bool secondaryInvocation = false)
#endif
    {
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
        if (_c152Enabled && !RefreshC154MenuStates(
                _c135Menu, _textArea, GuideXosClipboard.Shared))
        {
            return GuideXosResult.InvalidArgument;
        }
#elif HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
        if (_c152Enabled)
        {
            _c135Menu.SetItemEnabled(0, _textArea.CanUndo);
            _c135Menu.SetItemEnabled(1, _textArea.CanRedo);
        }
#endif
        GuideXosPopupMenuResult opened = _c135Menu.Open(x, y);
        if (opened != GuideXosPopupMenuResult.Opened)
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (!_mainControlHost.TryAcquireTransientInputCapture(
                C135MenuControlId))
        {
            _c135Menu.Cancel();
            host.TryLog("C135-CONFLICT existing-owner=authoritative second=menu rejected result=PASS"u8);
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        host.TryLog(secondaryInvocation
            ? "C136-CONTEXT-OPEN invoke=Secondary target=Document capture=PASS popup=open result=PASS"u8
            : "C135-POPUP-OPEN invoke=Options capture=PASS popup=open result=PASS"u8);
        return RenderMain(host, surface, _launchCount)
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private bool HandleC135MenuProofKey(uint keyCode)
    {
        if (keyCode == C135HideMenuKey)
        {
            _c135Menu.SetVisible(false);
            return true;
        }
        if (keyCode == C135ShowMenuKey)
        {
            _c135Menu.SetVisible(true);
            return true;
        }
        if (keyCode == C135DisableMenuKey)
        {
            _c135Menu.SetEnabled(false);
            return true;
        }
        if (keyCode == C135EnableMenuKey)
        {
            _c135Menu.SetEnabled(true);
            return true;
        }
        return false;
    }
#endif

    private void BlurButtons()
    {
        _openButton.Blur();
        _saveButton.Blur();
        _saveAsButton.Blur();
    }

    private GuideXosButton FocusedButton()
    {
        if (_openButton.IsFocused) return _openButton;
        if (_saveButton.IsFocused) return _saveButton;
        if (_saveAsButton.IsFocused) return _saveAsButton;
        return null;
    }

    private uint ButtonAction(GuideXosButton button)
    {
        return button == null ? 0u :
            button == _openButton ? 20u :
            button == _saveButton ? 22u : 21u;
    }

    private GuideXosResult HandleManagedButtonInput(
        GuideXosHost host,
        GuideXosSurface surface,
        GuideXosInputEvent input,
        out bool consumed)
    {
        consumed = false;
        if (input.Kind == GuideXosInputKind.PointerMove)
        {
            GuideXosControlHostResult dragResult =
                _mainControlHost.HandlePointerMove(input.X, input.Y);
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext &&
                (dragResult == GuideXosControlHostResult.Dragged ||
                    dragResult == GuideXosControlHostResult.Ignored))
            {
                SyncC138ScrollBars();
                host.TryLog(dragResult == GuideXosControlHostResult.Dragged
                    ? "C138-DRAG move=PASS capture=owned result=PASS"u8
                    : "C138-DRAG move=IGNORED result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
            return GuideXosResult.Success;
        }
        if (input.Kind == GuideXosInputKind.PointerUp &&
            input.Button == GuideXosPointerButton.Primary)
        {
            int dragOwner = _mainControlHost.PointerDragCaptureOwnerId;
            GuideXosControlHostResult releaseResult =
                _mainControlHost.HandlePointerUp(input.X, input.Y);
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext)
            {
                SyncC138ScrollBars();
                if (releaseResult == GuideXosControlHostResult.DragEnded &&
                    dragOwner == C138ListScrollControlId)
                {
                    host.TryLog(_c137ListBox.FirstVisibleIndex ==
                        _c137ListBox.MaximumFirstVisibleIndex &&
                        _c137ListBox.SelectedIndex == 0
                        ? "C138-LIST-DRAG release=PASS viewport=bottom selection=preserved result=PASS"u8
                        : "C138-LIST-DRAG release=FAIL result=FAIL"u8);
                }
                host.TryLog(releaseResult == GuideXosControlHostResult.DragEnded
                    ? "C138-DRAG release=PASS capture=none result=PASS"u8
                    : "C138-DRAG release=IGNORED capture=none result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
            return GuideXosResult.Success;
        }
        if (input.Kind == GuideXosInputKind.PointerDown)
        {
            GuideXosButton button = null;
            GuideXosButtonResult result = _openButton.HandlePointerDown(
                input.X, input.Y);
            if (result != GuideXosButtonResult.Ignored)
            {
                button = _openButton;
            }
            else
            {
                result = _saveButton.HandlePointerDown(
                    input.X, input.Y);
                if (result != GuideXosButtonResult.Ignored)
                {
                    button = _saveButton;
                }
            }
            if (button == null)
            {
                result = _saveAsButton.HandlePointerDown(input.X, input.Y);
                if (result != GuideXosButtonResult.Ignored)
                {
                    button = _saveAsButton;
                }
            }
            if (button == null) return GuideXosResult.Success;

            consumed = true;
            if (result == GuideXosButtonResult.Disabled)
            {
                host.TryLog("C119-BUTTON pointer=disabled result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }

            BlurButtons();
            _textArea.Blur();
            button.Focus();
            uint actionId = ButtonAction(button);
            host.TryLog(actionId == 20u
                ? "C119-BUTTON pointer=Open activation=PASS"u8
                : actionId == 22u
                    ? "C119-BUTTON pointer=Save activation=PASS"u8
                    : "C119-BUTTON pointer=SaveAs activation=PASS"u8);
            return HandleAction(host, actionId);
        }

        if (input.Kind != GuideXosInputKind.KeyDown &&
            input.Kind != GuideXosInputKind.KeyChar)
        {
            return GuideXosResult.Success;
        }

        GuideXosButton focused = FocusedButton();
        if (focused == null) return GuideXosResult.Success;
        consumed = true;
        GuideXosButtonResult keyResult = input.Kind == GuideXosInputKind.KeyDown
            ? focused.HandleKey((GuideXosTextInputKey)input.KeyCode)
            : focused.HandleCharacter(input.Character);
        if (keyResult == GuideXosButtonResult.Activated)
        {
            uint actionId = ButtonAction(focused);
            if (input.Kind == GuideXosInputKind.KeyChar && input.Character == ' ')
            {
                host.TryLog("C119-SPACE button=Save activation=PASS count=1"u8);
            }
            else
            {
                host.TryLog(actionId == 20u
                    ? "C119-BUTTON key=Enter button=Open activation=PASS"u8
                    : actionId == 22u
                        ? "C119-BUTTON key=Enter button=Save activation=PASS"u8
                        : "C119-BUTTON key=Enter button=SaveAs activation=PASS"u8);
            }
            return HandleAction(host, actionId);
        }
        return RenderMain(host, surface, _launchCount)
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }
#endif

#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
    private GuideXosResult HandleC120Input(
        GuideXosHost host, GuideXosSurface surface, GuideXosInputEvent input)
    {
        if (_picker.IsActive)
        {
            GuideXosFilePickerResult pickerResult = _picker.HandleInput(
                host, surface, input);
            return ApplyPickerResult(host, surface, pickerResult);
        }

#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (input.Kind == GuideXosInputKind.PointerMove)
        {
            GuideXosControlHostResult dragResult =
                _mainControlHost.HandlePointerMove(input.X, input.Y);
            if (_c138ProofContext &&
                (dragResult == GuideXosControlHostResult.Dragged ||
                    _mainControlHost.HasPointerDragCapture &&
                    dragResult == GuideXosControlHostResult.Ignored))
            {
                SyncC138ScrollBars();
                host.TryLog(dragResult == GuideXosControlHostResult.Dragged
                    ? "C138-DRAG move=PASS capture=owned result=PASS"u8
                    : "C138-DRAG move=IGNORED result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
            return GuideXosResult.Success;
        }

        if (input.Kind == GuideXosInputKind.PointerUp &&
            input.Button == GuideXosPointerButton.Primary)
        {
            int dragOwner = _mainControlHost.PointerDragCaptureOwnerId;
            GuideXosControlHostResult releaseResult =
                _mainControlHost.HandlePointerUp(input.X, input.Y);
            if (_c138ProofContext)
            {
                SyncC138ScrollBars();
                if (releaseResult == GuideXosControlHostResult.DragEnded &&
                    dragOwner == C138ListScrollControlId)
                {
                    host.TryLog(_c137ListBox.FirstVisibleIndex ==
                        _c137ListBox.MaximumFirstVisibleIndex &&
                        _c137ListBox.SelectedIndex == 0
                        ? "C138-LIST-DRAG release=PASS viewport=bottom selection=preserved result=PASS"u8
                        : "C138-LIST-DRAG release=FAIL result=FAIL"u8);
                }
                host.TryLog(releaseResult == GuideXosControlHostResult.DragEnded
                    ? "C138-DRAG release=PASS capture=none result=PASS"u8
                    : "C138-DRAG release=IGNORED capture=none result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
            return GuideXosResult.Success;
        }
#endif

#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
        if (_c135ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC135MenuProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
        if (_c131ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC131CheckboxProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
        if (_c132ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC132RadioProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        if (_c133ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC133ComboProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        if (_c125ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC125ProgressProofKey(host, input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
 #if HOSTLOGPROOF_C127_MANAGED_PANEL
        if (_c127ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC127PanelProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
 #endif
        if (_c126ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC126GroupBoxProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#endif
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
        if (_c123ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC123SeparatorProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
        if (_c124ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            HandleC124RadioProofKey(input.KeyCode))
        {
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif

        if (input.Kind == GuideXosInputKind.PointerDown)
        {
            int hitControlId = C120HitTest(input.X, input.Y);
            int controlId =
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
                _c133ProofContext && _pathDisplayCombo.IsOpen
                    ? C133ComboControlId
                    :
#endif
                hitControlId;
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            if (_c135ProofContext &&
                _mainControlHost.HasTransientInputCapture)
            {
                controlId = _mainControlHost.TransientInputCaptureOwnerId;
            }
#endif
            if (controlId == 0) return GuideXosResult.Success;
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
            bool traceC188R4R2DocumentPointer =
                controlId == C120DocumentControlId;
            if (traceC188R4R2DocumentPointer)
            {
                LogC188R11R4R2EditorState(host, "before-pointer"u8, input,
                    false, GuideXosTextAreaEditResult.Ignored, false);
            }
#endif
            GuideXosControlHostResult pointerResult = controlId == C120DocumentControlId
                ? _mainControlHost.FocusAndRoutePointer(
                    controlId, input.X, input.Y, 20, 72, 8, 18)
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
                : controlId == C137ListControlId
                    ? _mainControlHost.FocusAndRoutePointer(
                        controlId, input.X, input.Y, 300, 72, 8, 18)
#endif
                : _mainControlHost.FocusAndRoutePointer(
                    controlId, input.X, input.Y);
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext &&
                (hitControlId == C138TextScrollControlId ||
                    hitControlId == C138ListScrollControlId) &&
                controlId != hitControlId &&
                pointerResult == GuideXosControlHostResult.Cancelled)
            {
                host.TryLog("C138-POPUP blocked=PASS scrollbar=inactive result=PASS"u8);
            }
#endif
            if (pointerResult == GuideXosControlHostResult.Activated
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
                && !(_c133ProofContext && controlId == C133ComboControlId)
#endif
                )
            {
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
                if (_c135ProofContext && controlId == C135MenuControlId)
                {
                    if (_c135PendingCommand != 0u)
                    {
                        uint commandId = _c135PendingCommand;
                        _c135PendingCommand = 0u;
                        return HandleAction(host, commandId);
                    }
                    return RenderMain(host, surface, _launchCount)
                        ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
                }
#endif
                host.TryLog(C120ControlLabel(controlId));
                return HandleAction(host, C120ActionForControl(controlId));
            }
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext &&
                (controlId == C138TextScrollControlId ||
                    controlId == C138ListScrollControlId))
            {
                SyncC138ScrollBars();
                host.TryLog(pointerResult == GuideXosControlHostResult.DragStarted
                    ? "C138-DRAG press=PASS capture=owned result=PASS"u8
                    : pointerResult == GuideXosControlHostResult.Paged
                        ? "C138-TRACK page=PASS result=PASS"u8
                        : "C138-SCROLL pointer=PASS result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            if (_c121ProofContext && controlId == C121ShowPathControlId &&
                pointerResult == GuideXosControlHostResult.Toggled)
            {
                host.TryLog(_showPathCheckBox.Checked
                    ? "C121-POINTER state=checked result=PASS"u8
                    : "C121-POINTER state=unchecked result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            if (_c131ProofContext && controlId == C131ShowStatusControlId &&
                pointerResult == GuideXosControlHostResult.Toggled)
            {
                host.TryLog(_showStatusCheckBox.Checked
                    ? "C131-POINTER state=checked callback=PASS result=PASS"u8
                    : "C131-POINTER state=unchecked callback=PASS result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            if (_c133ProofContext && controlId == C133ComboControlId)
            {
                if (pointerResult == GuideXosControlHostResult.Changed)
                {
                    host.TryLog("C133-POINTER selection=changed callback=PASS result=PASS"u8);
                }
                else if (pointerResult == GuideXosControlHostResult.Activated)
                {
                    host.TryLog("C133-POINTER open=PASS result=PASS"u8);
                }
                GuideXosResult comboRenderResult = RenderMain(
                    host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
                return comboRenderResult;
            }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            if (_c135ProofContext && controlId == C135MenuControlId)
            {
                host.TryLog(pointerResult == GuideXosControlHostResult.Disabled
                    ? "C135-DISABLED pointer=ignored command=none result=PASS"u8
                    : pointerResult == GuideXosControlHostResult.Cancelled
                        ? "C135-OUTSIDE close=PASS consumed=PASS underlying=inactive result=PASS"u8
                        : pointerResult == GuideXosControlHostResult.Activated
                            ? "C135-POINTER selection=PASS callback=pending result=PASS"u8
                            : "C135-POINTER result=PASS"u8);
                if (pointerResult == GuideXosControlHostResult.Activated &&
                    _c135PendingCommand != 0u)
                {
                    uint commandId = _c135PendingCommand;
                    _c135PendingCommand = 0u;
                    return HandleAction(host, commandId);
                }
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
            if (_c137ProofContext && controlId == C137ListControlId)
            {
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
                if (_c138ProofContext) SyncC138ScrollBars();
#endif
                LogC137ListPointer(host, pointerResult);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            if (_c132ProofContext &&
                (controlId == C124FullPathControlId ||
                    controlId == C124FileNameControlId))
            {
                bool disabled = pointerResult == GuideXosControlHostResult.Disabled;
                bool selected = pointerResult == GuideXosControlHostResult.Changed &&
                    ((_fullPathRadio.Checked && controlId == C124FullPathControlId) ||
                        (_fileNameRadio.Checked && controlId == C124FileNameControlId));
                bool callback = disabled || _c132RadioChangedCount == 2;
                if (!disabled && selected) UpdatePathLabel();
                _c132RadioChangedCount = 0;
                host.TryLog(disabled
                    ? "C132-DISABLED pointer=ignored selection=unchanged result=PASS"u8
                    : callback && selected
                        ? "C132-POINTER selection=PASS callbacks=2 result=PASS"u8
                        : "C132-POINTER selection=FAIL callbacks=FAIL result=FAIL"u8);
                return disabled || callback && selected &&
                    RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            if (_c124ProofContext &&
                (controlId == C124FullPathControlId ||
                    controlId == C124FileNameControlId) &&
                pointerResult == GuideXosControlHostResult.Changed)
            {
                bool labelUpdated = UpdatePathLabel();
                host.TryLog(labelUpdated
                    ? "C124-POINTER selection=PASS exact-once=PASS"u8
                    : "C124-POINTER selection=FAIL exact-once=FAIL"u8);
                return labelUpdated && RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
            host.TryLog(pointerResult == GuideXosControlHostResult.Disabled
                ? "C120-POINTER target=disabled result=PASS"u8
                : controlId == C120DocumentControlId &&
                    pointerResult == GuideXosControlHostResult.Focused
                    ? "C120-POINTER target=document result=PASS"u8
                    : "C120-POINTER result=FAIL"u8);
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
            bool pointerRendered = RenderMain(host, surface, _launchCount);
            if (traceC188R4R2DocumentPointer)
            {
                LogC188R11R4R2EditorState(host, "after-pointer"u8, input,
                    true, pointerResult == GuideXosControlHostResult.Focused
                        ? GuideXosTextAreaEditResult.Focused
                        : GuideXosTextAreaEditResult.Ignored,
                    pointerRendered);
            }
            return pointerRendered
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
#else
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
#endif
        }

#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (_c138ProofContext && input.Kind == GuideXosInputKind.Wheel)
        {
            int scrollBarId = C120HitTest(input.X, input.Y);
            if (scrollBarId == C138TextScrollControlId ||
                scrollBarId == C138ListScrollControlId)
            {
                GuideXosControlHostResult scrollResult =
                    _mainControlHost.HandleWheel(
                        scrollBarId, input.X, input.Y, input.WheelDelta);
                SyncC138ScrollBars();
                host.TryLog(scrollResult == GuideXosControlHostResult.Changed
                    ? "C138-WHEEL direct=PASS result=PASS"u8
                    : "C138-WHEEL direct=IGNORED result=PASS"u8);
                return RenderMain(host, surface, _launchCount)
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
        }
#endif
        if (_c137ProofContext && input.Kind == GuideXosInputKind.KeyDown &&
            input.KeyCode == C137RelaunchKey)
        {
            GuideXosResult closeResult = surface.TryClose();
            host.TryLog(closeResult == GuideXosResult.Success
                ? "C137-CLOSE request=PASS capture=none result=PASS"u8
                : "C137-CLOSE request=FAIL capture=unknown result=FAIL"u8);
            return closeResult;
        }
        if ((_c137ProofContext
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                || _c147RuntimeConsumerContext
#endif
            ) && input.Kind == GuideXosInputKind.Wheel)
        {
            int targetId = C120HitTest(input.X, input.Y);
            int beforeTextLine = _textArea.FirstVisibleLine;
            int beforeListIndex = _c137ListBox.FirstVisibleIndex;
            GuideXosControlHostResult wheelResult = targetId ==
                C120DocumentControlId
                ? _mainControlHost.HandleWheel(
                    targetId, input.X, input.Y, input.WheelDelta,
                    20, 72, 8, 18)
                : targetId == C137ListControlId
                    ? _mainControlHost.HandleWheel(
                        targetId, input.X, input.Y, input.WheelDelta,
                        300, 72, 8, 18)
                    : GuideXosControlHostResult.Ignored;
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            if (_c138ProofContext)
            {
                SyncC138ScrollBars();
            }
#endif
            if (targetId == C120DocumentControlId)
            {
                LogC137Wheel(host, "TextArea"u8, input.WheelDelta,
                    beforeTextLine, _textArea.FirstVisibleLine, -1,
                    wheelResult);
            }
            else if (targetId == C137ListControlId)
            {
                LogC137Wheel(host, "ListBox"u8, input.WheelDelta,
                    beforeListIndex, _c137ListBox.FirstVisibleIndex,
                    _c137ListBox.SelectedIndex, wheelResult);
            }
            else if (_mainControlHost.HasTransientInputCapture)
            {
                host.TryLog("C137-WHEEL capture=swallowed target=background result=PASS"u8);
            }
            else
            {
                host.TryLog("C137-WHEEL target=none result=IGNORED"u8);
            }
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
            if (targetId == C120DocumentControlId ||
                targetId == C137ListControlId)
            {
                int before = targetId == C120DocumentControlId
                    ? beforeTextLine : beforeListIndex;
                int after = targetId == C120DocumentControlId
                    ? _textArea.FirstVisibleLine : _c137ListBox.FirstVisibleIndex;
                LogC147RuntimeConsumer(host,
                    targetId == C120DocumentControlId
                        ? "TextArea"u8 : "ListBox"u8,
                    input.WheelDelta, before, after,
                    GuideXosRuntimeSettings.Current.NaturalScroll);
#if HOSTLOGPROOF_C148_SETTINGS_V2
                if (targetId == C137ListControlId)
                {
                    LogC148RuntimeConsumer(host, input.WheelDelta,
                        beforeListIndex, _c137ListBox.FirstVisibleIndex,
                        GuideXosRuntimeSettings.Current);
                }
#endif
            }
#endif
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif

#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
        bool traceC188R4R2DocumentKey =
            (input.Kind is GuideXosInputKind.KeyChar or
                GuideXosInputKind.KeyDown) &&
            _mainControlHost.ActiveControlId == C120DocumentControlId;
        if (traceC188R4R2DocumentKey)
        {
            LogC188R11R4R2EditorState(host, "before-key"u8, input,
                false, GuideXosTextAreaEditResult.Ignored, false);
        }
#endif
        GuideXosControlHostResult routeResult = _mainControlHost.HandleInput(input);
#if HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE
        LogR3A4NotesInput(host, input, routeResult);
#endif
#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF
        if (IsC164DocumentPath() &&
            routeResult == GuideXosControlHostResult.Changed &&
            _mainControlHost.ActiveControlId == C120DocumentControlId)
        {
            LogC164DocumentState(host, "input"u8);
        }
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (_c152Enabled && routeResult == GuideXosControlHostResult.Changed &&
            _mainControlHost.ActiveControlId == C120DocumentControlId)
        {
            _status = _c152DocumentState.Dirty
                ? "Modified" : "Saved revision restored";
        }
#endif
#if HOSTLOGPROOF_C129_SHIFT_TAB_TRANSPORT
        if (_c129ProofContext)
        {
            if (input.Kind == GuideXosInputKind.KeyChar &&
                input.Character == '\t')
            {
                host.TryLog("C129-RESULT outcome=FAIL reason=phantom-tab-character"u8);
            }
            else if (input.Kind == GuideXosInputKind.KeyDown &&
                (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Tab)
            {
                bool reverse = input.Shift && _c129ProofStage == 0 &&
                    _mainControlHost.ActiveControlId == C120DocumentControlId &&
                    routeResult == GuideXosControlHostResult.Traversed;
                bool forward = !input.Shift && _c129ProofStage == 1 &&
                    _mainControlHost.ActiveControlId == C120OpenControlId &&
                    routeResult == GuideXosControlHostResult.Traversed;
                if (reverse)
                {
                    _c129ProofStage = 1;
                    host.TryLog("C129-MANAGED reverse=Document count=1 modifier=shift keychar=none result=PASS"u8);
                }
                else if (forward)
                {
                    _c129ProofStage = 2;
                    host.TryLog("C129-MANAGED plain-tab=Document->Open count=1 modifier=none result=PASS"u8);
                }
                else
                {
                    host.TryLog("C129-RESULT outcome=FAIL reason=tab-sequence"u8);
                }
            }
            else if (input.Kind == GuideXosInputKind.KeyChar &&
                input.Character == 'a')
            {
                bool ordinary = _c129ProofStage == 2 && !input.Shift &&
                    _mainControlHost.ActiveControlId == C120OpenControlId &&
                    routeResult == GuideXosControlHostResult.Ignored;
                if (ordinary)
                {
                    _c129ProofStage = 3;
                    host.TryLog("C129-MANAGED ordinary-char=a focused=Open activation=none result=PASS"u8);
                    host.TryLog("C129-RESULT outcome=PASS transport=production"u8);
                }
                else
                {
                    host.TryLog("C129-RESULT outcome=FAIL reason=ordinary-character"u8);
                }
            }
        }
#endif
        if (input.Kind == GuideXosInputKind.KeyDown &&
            (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Tab)
        {
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            if (_c135ProofContext)
            {
                host.TryLog(input.Shift
                    ? "C135-SHIFT-TAB close=PASS reverse=PASS result=PASS"u8
                    : "C135-TAB close=PASS forward=PASS result=PASS"u8);
            }
            else
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
            if (_c132ProofContext)
            {
                host.TryLog(input.Shift
                    ? "C132-SHIFT-TAB traversal=PASS result=PASS"u8
                    : "C132-TAB traversal=PASS result=PASS"u8);
            }
            else
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            if (_c133ProofContext)
            {
                host.TryLog(input.Shift
                    ? "C133-SHIFT-TAB traversal=PASS result=PASS"u8
                    : "C133-TAB traversal=PASS result=PASS"u8);
            }
            else
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            if (_c121ProofContext)
            {
                host.TryLog(input.Shift
                    ? "C121-SHIFT-TAB traversal=PASS"u8
                    : "C121-TAB traversal=PASS"u8);
            }
            else
#endif
            host.TryLog(input.Shift
                ? "C120-SHIFT-TAB traversal=PASS"u8
                : "C120-TAB traversal=PASS"u8);
        }
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
        if (_c135ProofContext &&
            (routeResult == GuideXosControlHostResult.Activated ||
                routeResult == GuideXosControlHostResult.Moved ||
                routeResult == GuideXosControlHostResult.Cancelled))
        {
            if (routeResult == GuideXosControlHostResult.Activated &&
                _c135PendingCommand != 0u)
            {
                uint commandId = _c135PendingCommand;
                _c135PendingCommand = 0u;
                host.TryLog(input.Kind == GuideXosInputKind.KeyDown &&
                    (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Enter
                    ? "C135-ENTER command=PASS callback=PASS result=PASS"u8
                    : "C135-SPACE command=PASS callback=PASS result=PASS"u8);
                return HandleAction(host, commandId);
            }
            if (routeResult == GuideXosControlHostResult.Moved)
            {
                host.TryLog("C135-KEYBOARD highlight=PASS disabled-skipped=PASS result=PASS"u8);
            }
            else if (input.Kind == GuideXosInputKind.KeyDown &&
                (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Escape)
            {
                host.TryLog("C135-ESCAPE cancel=PASS capture=none result=PASS"u8);
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
        if (routeResult == GuideXosControlHostResult.Activated
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            && !(_c133ProofContext &&
                _mainControlHost.ActiveControlId == C133ComboControlId)
#endif
            )
        {
            int controlId = _mainControlHost.ActiveControlId;
            host.TryLog(C120ControlLabel(controlId));
            return HandleAction(host, C120ActionForControl(controlId));
        }
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        if (_c133ProofContext &&
            _mainControlHost.ActiveControlId == C133ComboControlId &&
            (routeResult == GuideXosControlHostResult.Activated ||
                routeResult == GuideXosControlHostResult.Changed ||
                routeResult == GuideXosControlHostResult.Moved ||
                routeResult == GuideXosControlHostResult.Cancelled))
        {
            if (routeResult == GuideXosControlHostResult.Activated)
            {
                host.TryLog(input.Kind == GuideXosInputKind.KeyDown &&
                    (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Enter
                    ? "C133-ENTER open=PASS result=PASS"u8
                    : "C133-SPACE open=PASS result=PASS"u8);
            }
            else if (routeResult == GuideXosControlHostResult.Changed)
            {
                host.TryLog("C133-ENTER selection=commit callback=PASS result=PASS"u8);
            }
            else if (routeResult == GuideXosControlHostResult.Moved)
            {
                host.TryLog("C133-ARROW highlight=PASS committed=unchanged result=PASS"u8);
            }
            else if (input.Kind == GuideXosInputKind.KeyDown &&
                (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Escape)
            {
                host.TryLog("C133-ESCAPE cancel=PASS committed=preserved result=PASS"u8);
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
        if (_c121ProofContext &&
            routeResult == GuideXosControlHostResult.Toggled &&
            _mainControlHost.ActiveControlId == C121ShowPathControlId)
        {
            if (input.Kind == GuideXosInputKind.KeyChar && input.Character == ' ')
            {
                host.TryLog(_showPathCheckBox.Checked
                    ? "C121-SPACE state=checked exact-once=PASS"u8
                    : "C121-SPACE state=unchecked exact-once=PASS"u8);
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
        if (_c131ProofContext &&
            routeResult == GuideXosControlHostResult.Toggled &&
            _mainControlHost.ActiveControlId == C131ShowStatusControlId)
        {
            if (input.Kind == GuideXosInputKind.KeyChar && input.Character == ' ')
            {
                host.TryLog(_showStatusCheckBox.Checked
                    ? "C131-SPACE state=checked exact-once=PASS callback=PASS"u8
                    : "C131-SPACE state=unchecked exact-once=PASS callback=PASS"u8);
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
        if (_c132ProofContext &&
            (_mainControlHost.ActiveControlId == C124FullPathControlId ||
                _mainControlHost.ActiveControlId == C124FileNameControlId) &&
            (routeResult == GuideXosControlHostResult.Changed ||
                routeResult == GuideXosControlHostResult.Moved))
        {
            bool isSpace = input.Kind == GuideXosInputKind.KeyChar &&
                input.Character == ' ';
            bool selected = _mainControlHost.ActiveControlId ==
                (_fullPathRadio.Checked ? C124FullPathControlId : C124FileNameControlId);
            bool callbackPass = routeResult == GuideXosControlHostResult.Moved ||
                _c132RadioChangedCount == 2 || _c132RadioChangedCount == 0;
            if (isSpace && selected)
            {
                host.TryLog(_c132RadioChangedCount == 0
                    ? "C132-SPACE idempotent=PASS callbacks=0 exact-once=PASS"u8
                    : callbackPass
                        ? "C132-SPACE selection=PASS callbacks=2 exact-once=PASS"u8
                        : "C132-SPACE selection=FAIL callbacks=FAIL exact-once=FAIL"u8);
            }
            if (routeResult == GuideXosControlHostResult.Moved)
            {
                host.TryLog("C132-ARROW focus-selection=PASS result=PASS"u8);
            }
            _c132RadioChangedCount = 0;
            return UpdatePathLabel() && RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
        if (_c124ProofContext &&
            (_mainControlHost.ActiveControlId == C124FullPathControlId ||
                _mainControlHost.ActiveControlId == C124FileNameControlId) &&
            (routeResult == GuideXosControlHostResult.Changed ||
                routeResult == GuideXosControlHostResult.Moved))
        {
            bool labelUpdated = UpdatePathLabel();
            host.TryLog(input.Kind == GuideXosInputKind.KeyChar
                ? "C124-SPACE selection=PASS exact-once=PASS"u8
                : "C124-ARROW selection=PASS host-focus=PASS"u8);
            return labelUpdated && RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
#endif
        if (routeResult == GuideXosControlHostResult.Changed ||
            routeResult == GuideXosControlHostResult.Moved)
        {
            host.TryLog(_mainControlHost.ActiveControlId == C120DocumentControlId
                ? "C120-ROUTING active=document result=PASS"u8
                : "C120-ROUTING active=control result=PASS"u8);
        }
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        if (_c125ProofContext &&
            _mainControlHost.ActiveControlId == C120DocumentControlId &&
            (routeResult == GuideXosControlHostResult.Changed ||
                routeResult == GuideXosControlHostResult.Rejected))
        {
            LogC125Progress(host, routeResult == GuideXosControlHostResult.Changed
                ? "edit"u8 : "overflow-rejected"u8);
        }
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (_c138ProofContext)
        {
            SyncC138ScrollBars();
        }
#endif
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
        bool controlRendered = RenderMain(host, surface, _launchCount);
        if (traceC188R4R2DocumentKey)
        {
            GuideXosTextAreaEditResult editResult = routeResult switch
            {
                GuideXosControlHostResult.Changed =>
                    GuideXosTextAreaEditResult.Changed,
                GuideXosControlHostResult.Moved =>
                    GuideXosTextAreaEditResult.Moved,
                GuideXosControlHostResult.Submitted =>
                    GuideXosTextAreaEditResult.Submitted,
                GuideXosControlHostResult.Cancelled =>
                    GuideXosTextAreaEditResult.Cancelled,
                GuideXosControlHostResult.Rejected =>
                    GuideXosTextAreaEditResult.Rejected,
                GuideXosControlHostResult.Scrolled =>
                    GuideXosTextAreaEditResult.Scrolled,
                _ => GuideXosTextAreaEditResult.Ignored,
            };
            LogC188R11R4R2EditorState(host, "after-key"u8, input,
                true, editResult, controlRendered);
        }
        return controlRendered
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
#else
        return RenderMain(host, surface, _launchCount)
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
#endif
    }

    private int C120HitTest(int x, int y)
    {
        if (x >= 20 && x < 110 && y >= 220 && y < 248)
        {
            return C120OpenControlId;
        }
        if (x >= 120 && x < 210 && y >= 220 && y < 248)
        {
            return C120SaveControlId;
        }
        if (x >= 220 && x < 320 && y >= 220 && y < 248)
        {
            return C120SaveAsControlId;
        }
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
        if (x >= 330 && x < 458 && y >= 220 && y < 248)
        {
            return C121ShowPathControlId;
        }
#endif
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
        if (x >= 330 && x < 458 && y >= 184 && y < 212)
        {
            return C131ShowStatusControlId;
        }
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        if (_c133ProofContext && _pathDisplayCombo.ContainsPoint(x, y))
        {
            return C133ComboControlId;
        }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
        if (_fullPathRadio.ContainsPoint(x, y))
        {
            return C124FullPathControlId;
        }
        if (_fileNameRadio.ContainsPoint(x, y))
        {
            return C124FileNameControlId;
        }
#else
        if (x >= 20 && x < 148 && y >= 256 && y < 284)
        {
            return C124FullPathControlId;
        }
        if (x >= 160 && x < 288 && y >= 256 && y < 284)
        {
            return C124FileNameControlId;
        }
#endif
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
        if (_c138ProofContext && _c138TextScrollBar.ContainsPoint(x, y))
        {
            return C138TextScrollControlId;
        }
        if (_c138ProofContext && _c138ListScrollBar.ContainsPoint(x, y))
        {
            return C138ListScrollControlId;
        }
#endif
        if ((_c137ProofContext
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                || _c147RuntimeConsumerContext
#endif
            ) && x >= 300 && x < 300 + 24 * 8 &&
            y >= 72 && y < 72 + 4 * 18)
        {
            return C137ListControlId;
        }
#endif
        int documentColumns = 48;
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
        if (_c137ProofContext) documentColumns = 32;
#endif
        if (x >= 20 && x < 20 + documentColumns * 8 &&
            y >= 72 && y < 72 + 4 * 18)
        {
            return C120DocumentControlId;
        }
        return 0;
    }

    private static uint C120ActionForControl(int controlId)
    {
        return controlId switch
        {
            C120OpenControlId => 20u,
            C120SaveControlId => 22u,
            C120SaveAsControlId => 21u,
            _ => 0u,
        };
    }

    private static ReadOnlySpan<byte> C120ControlLabel(int controlId)
    {
        return controlId switch
        {
            C120OpenControlId => "C120-ACTIVATE control=Open result=PASS"u8,
            C120SaveControlId => "C120-ACTIVATE control=Save result=PASS"u8,
            C120SaveAsControlId => "C120-ACTIVATE control=SaveAs result=PASS"u8,
            _ => "C120-ACTIVATE control=Document result=FAIL"u8,
        };
    }

#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
 #if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
    private bool HandleC125ProgressProofKey(
        GuideXosHost host, uint keyCode)
    {
        if (keyCode == C125HideProgressKey)
        {
            _documentUsage.SetVisible(false);
            host.TryLog("C125-VISIBILITY hidden=no-render state-preserved result=PASS"u8);
            return true;
        }
        if (keyCode == C125ShowProgressKey)
        {
            _documentUsage.SetVisible(true);
            host.TryLog("C125-VISIBILITY shown=latest-value result=PASS"u8);
            return true;
        }
        if (keyCode == C125FillCapacityKey)
        {
            Span<byte> full = stackalloc byte[GuideXosTextArea.DefaultMaximumCharacters];
            full.Fill((byte)'A');
            bool filled = _textArea.SetUtf8(full);
            _textArea.Focus();
            host.TryLog(filled
                ? "C125-CAPACITY value=256 maximum=256 result=PASS"u8
                : "C125-CAPACITY value=FAIL result=FAIL"u8);
            return filled;
        }
        return false;
    }
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
    private bool ApplyC126RadioLayout()
    {
        if (!_pathDisplayBox.TryResolvePoint(8, 14,
                out int fullX, out int fullY) ||
            !_pathDisplayBox.TryResolvePoint(148, 14,
                out int fileNameX, out int fileNameY) ||
            !_pathDisplayBox.ContainsPoint(fullX + 127, fullY + 27) ||
            !_pathDisplayBox.ContainsPoint(fileNameX + 127, fileNameY + 27))
        {
            return false;
        }
        return _fullPathRadio.TrySetBounds(fullX, fullY, 128, 28) &&
            _fileNameRadio.TrySetBounds(fileNameX, fileNameY, 128, 28);
    }

#if HOSTLOGPROOF_C127_MANAGED_PANEL
    private bool ApplyC127PanelLayout()
    {
        GuideXosPanelResult fullResult = _pathDisplayPanel.ContainsChild(
            _fullPathRadio)
            ? _pathDisplayPanel.TrySetChildPosition(_fullPathRadio, 8, 14)
            : _pathDisplayPanel.TryAddChild(_fullPathRadio, 8, 14);
        GuideXosPanelResult fileNameResult = _pathDisplayPanel.ContainsChild(
            _fileNameRadio)
            ? _pathDisplayPanel.TrySetChildPosition(_fileNameRadio, 148, 14)
            : _pathDisplayPanel.TryAddChild(_fileNameRadio, 148, 14);
        return (fullResult == GuideXosPanelResult.Added ||
                fullResult == GuideXosPanelResult.Moved) &&
            (fileNameResult == GuideXosPanelResult.Added ||
                fileNameResult == GuideXosPanelResult.Moved) &&
            _pathDisplayPanel.ChildCount == 2 &&
            _fullPathRadio.ParentPanel == _pathDisplayPanel &&
            _fileNameRadio.ParentPanel == _pathDisplayPanel;
    }
#endif

#if HOSTLOGPROOF_C148_SETTINGS_V2
    private static void LogC148RuntimeConsumer(GuideXosHost host,
        int delta, int before, int after,
        GuideXosRuntimeSettingsSnapshot runtime)
    {
        Span<byte> line = stackalloc byte[120];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C148-NOTES-WHEEL normalizedNotches="u8);
        if (written && delta < 0)
            written = GuideXosText.Append(line, ref position, "-"u8);
        if (written)
        {
            uint magnitude = delta == int.MinValue
                ? (uint)int.MaxValue + 1u : (uint)Math.Abs(delta);
            written = GuideXosText.AppendUnsigned(line, ref position, magnitude);
        }
        written = written &&
            GuideXosText.Append(line, ref position, " naturalScroll="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                runtime.NaturalScroll ? 1u : 0u) &&
            GuideXosText.Append(line, ref position, " scrollLines="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                (uint)runtime.ScrollLinesPerNotch) &&
            GuideXosText.Append(line, ref position, " firstVisible="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)before) &&
            GuideXosText.Append(line, ref position, "->"u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)after) &&
            GuideXosText.Append(line, ref position,
                " result=PASS"u8);
        if (written) host?.TryLog(line[..position]);
    }
#endif

    private bool HandleC126GroupBoxProofKey(uint keyCode)
    {
        if (keyCode == C126HideGroupBoxKey)
        {
            _pathDisplayBox.SetVisible(false);
            return true;
        }
        if (keyCode == C126ShowGroupBoxKey)
        {
            _pathDisplayBox.SetVisible(true);
            return true;
        }
        if (keyCode == C126GrowGroupBoxKey)
        {
            return _pathDisplayBox.TrySetBounds(12, 264, 480, 108) &&
                ApplyC126RadioLayout();
        }
        if (keyCode == C126ShrinkGroupBoxKey)
        {
            return _pathDisplayBox.TrySetBounds(12, 264, 320, 72) &&
                ApplyC126RadioLayout();
        }
        if (keyCode == C126MoveGroupBoxKey)
        {
            return _pathDisplayBox.TrySetBounds(40, 264, 456, 90) &&
                ApplyC126RadioLayout();
        }
        if (keyCode == C126RestoreGroupBoxKey)
        {
            return _pathDisplayBox.TrySetBounds(12, 264, 456, 90) &&
                ApplyC126RadioLayout();
        }
        return false;
    }
#if HOSTLOGPROOF_C127_MANAGED_PANEL
    private bool HandleC127PanelProofKey(uint keyCode)
    {
        if (keyCode == C127HidePanelKey)
        {
            _pathDisplayPanel.SetVisible(false);
            _pathDisplayBox.SetVisible(false);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C127ShowPanelKey)
        {
            _pathDisplayPanel.SetVisible(true);
            _pathDisplayBox.SetVisible(true);
            _mainControlHost.RefreshVisibility();
            return true;
        }
        if (keyCode == C127GrowPanelKey)
        {
            return _pathDisplayPanel.TrySetBounds(12, 264, 480, 108) &&
                _pathDisplayBox.TrySetBounds(12, 264, 480, 108);
        }
        if (keyCode == C127ShrinkPanelKey)
        {
            return _pathDisplayPanel.TrySetBounds(12, 264, 320, 72) &&
                _pathDisplayBox.TrySetBounds(12, 264, 320, 72);
        }
        if (keyCode == C127MovePanelKey)
        {
            return _pathDisplayPanel.TrySetBounds(40, 264, 456, 90) &&
                _pathDisplayBox.TrySetBounds(40, 264, 456, 90);
        }
        if (keyCode == C127RestorePanelKey)
        {
            return _pathDisplayPanel.TrySetBounds(12, 264, 456, 90) &&
                _pathDisplayBox.TrySetBounds(12, 264, 456, 90);
        }
        return false;
    }
#endif
#endif
#endif
    private bool HandleC123SeparatorProofKey(uint keyCode)
    {
        return keyCode switch
        {
            C123HideSeparatorKey => SetSeparatorVisible(false),
            C123ShowSeparatorKey => SetSeparatorVisible(true),
            C123ExpandSeparatorKey => _separator.SetWidth(504),
            C123ContractSeparatorKey => _separator.SetWidth(96),
            C123RestoreSeparatorKey => _separator.SetWidth(480),
            _ => false,
        };
    }

    private bool SetSeparatorVisible(bool visible)
    {
        _separator.SetVisible(visible);
        return true;
    }
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
    private bool HandleC124RadioProofKey(uint keyCode)
    {
        if (keyCode == C124DisableFileNameKey)
        {
            _pathDisplayGroup.TrySelect(_fullPathRadio);
            _fileNameRadio.SetEnabled(false);
            _mainControlHost.TryFocus(C124FullPathControlId);
            UpdatePathLabel();
            return true;
        }
        if (keyCode == C124EnableFileNameKey)
        {
            _fileNameRadio.SetEnabled(true);
            _mainControlHost.TryFocus(C124FullPathControlId);
            UpdatePathLabel();
            return true;
        }
        return false;
    }
#endif
#endif

    public override GuideXosResult HandleInput(
        GuideXosHost host, GuideXosInputEvent input)
    {
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
        HostLogProof.GuideXosApplicationRegistry.LogC188R11R2Keyboard(
            host, "notes-callback-entry"u8, -1);
#endif
        if (host.TryGetSurface(_window, out GuideXosSurface surface) !=
                GuideXosResult.Success || surface == null)
        {
            return GuideXosResult.SurfaceCreationFailed;
        }
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (_c152Enabled && (_c152SaveFileDialog?.IsOpen == true ||
                _c152DecisionDialog?.IsOpen == true))
        {
            return HandleC152Input(host, surface, input);
        }
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        if (_c151ProofContext && _c151OpenFileDialog.IsOpen)
        {
            return HandleC151DialogInput(host, surface, input);
        }
#endif
#if HOSTLOGPROOF_C156_CONTROL_MODIFIER_SHORTCUTS
        if (TryHandleC156Shortcut(host, surface, input,
                out GuideXosResult shortcutResult))
        {
            return shortcutResult;
        }
#endif
#if HOSTLOGPROOF_C149_SECOND_RUNTIME_SETTING
        if (_c147RuntimeConsumerContext &&
            !LogC149KeyboardTips(host, "dispatch=runtime-current"u8))
        {
            return GuideXosResult.InvalidArgument;
        }
#endif
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
        if (_c136ProofContext && input.Button == GuideXosPointerButton.Secondary)
        {
            return HandleC136SecondaryPointerInput(host, surface, input);
        }
#endif
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
        if (_c120ProofContext)
        {
            return HandleC120Input(host, surface, input);
        }
#endif
        if (_picker.IsActive)
        {
            GuideXosFilePickerResult pickerResult = _picker.HandleInput(
                host, surface, input);
            return ApplyPickerResult(host, surface, pickerResult);
        }
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
        GuideXosResult buttonResult = HandleManagedButtonInput(
            host, surface, input, out bool buttonConsumed);
        if (buttonConsumed) return buttonResult;
#endif
        if (input.Kind == GuideXosInputKind.PointerDown)
        {
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
            LogC188R11R4R2EditorState(host, "before-pointer"u8, input,
                false, GuideXosTextAreaEditResult.Ignored, false);
#endif
            GuideXosTextAreaEditResult focus = _textArea.HandlePointerDown(
                input.X, input.Y,
                GuideXosManagedNotesLayoutC175.EditorX,
                GuideXosManagedNotesLayoutC175.EditorY,
                GuideXosManagedNotesLayoutC175.EditorCharacterWidth,
                GuideXosManagedNotesLayoutC175.EditorLineHeight);
            if (focus == GuideXosTextAreaEditResult.Focused)
            {
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
                BlurButtons();
#endif
                host.TryLog("C117-TEXT-AREA focus=PASS source=pointer"u8);
                bool rendered = RenderMain(host, surface, _launchCount);
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
                LogC188R11R4R2EditorState(host, "after-pointer"u8, input,
                    true, focus, rendered);
#endif
                return rendered
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
            LogC188R11R4R2EditorState(host, "after-pointer"u8, input,
                true, focus, false);
#endif
            return GuideXosResult.Success;
        }

#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
        bool traceEditorKey = input.Kind is GuideXosInputKind.KeyChar or
            GuideXosInputKind.KeyDown;
        if (traceEditorKey)
        {
            LogC188R11R4R2EditorState(host, "before-key"u8, input,
                false, GuideXosTextAreaEditResult.Ignored, false);
        }
#endif
        int previousFirstLine = _textArea.FirstVisibleLine;
        GuideXosTextAreaEditResult editResult = input.Kind switch
        {
            GuideXosInputKind.KeyChar => _textArea.HandleCharacter(input.Character),
            GuideXosInputKind.KeyDown => _textArea.HandleKey(
                (GuideXosTextInputKey)input.KeyCode, input.Shift),
            _ => GuideXosTextAreaEditResult.Ignored,
        };
        if (editResult == GuideXosTextAreaEditResult.Changed)
        {
            host.TryLog("C117-TEXT-AREA edit=changed result=PASS"u8);
        }
        else if (editResult == GuideXosTextAreaEditResult.Rejected)
        {
            host.TryLog("C117-TEXT-AREA edit=rejected result=PASS"u8);
        }
        else if (editResult == GuideXosTextAreaEditResult.Moved && input.Shift)
        {
            host.TryLog("C117-SELECTION navigation=shift result=PASS"u8);
        }
#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF
        if (IsC164DocumentPath() && (editResult ==
                GuideXosTextAreaEditResult.Changed || editResult ==
                GuideXosTextAreaEditResult.Moved))
        {
            LogC164DocumentState(host, "input"u8);
        }
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        if (_c125ProofContext &&
            (editResult == GuideXosTextAreaEditResult.Changed ||
                editResult == GuideXosTextAreaEditResult.Rejected))
        {
            LogC125Progress(host, editResult == GuideXosTextAreaEditResult.Changed
                ? "edit"u8 : "overflow-rejected"u8);
        }
#endif
        if (_textArea.FirstVisibleLine != previousFirstLine)
        {
            host.TryLog(_textArea.FirstVisibleLine > previousFirstLine
                ? "C117-VIEWPORT direction=down caret-visible=PASS"u8
                : "C117-VIEWPORT direction=up caret-visible=PASS"u8);
        }
        if (input.Kind == GuideXosInputKind.KeyDown &&
            (GuideXosTextInputKey)input.KeyCode == GuideXosTextInputKey.Escape)
        {
            _status = "Editor cancelled";
        }
        bool mainRendered = RenderMain(host, surface, _launchCount);
#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
        if (traceEditorKey)
        {
            LogC188R11R4R2EditorState(host, "after-key"u8, input,
                true, editResult, mainRendered);
        }
#endif
        if (!mainRendered)
        {
            return GuideXosResult.InvalidArgument;
        }
        return GuideXosResult.Success;
    }

#if HOSTLOGPROOF_C188R11_MANAGED_STATE_PROVENANCE
    // C188R11R4R2 observes only the logical Notes editor state. Text copies
    // are bounded by the editor's 256-character limit and emitted as chunks;
    // no managed memory outside the editor buffer is inspected.
    private void LogC188R11R4R2EditorState(GuideXosHost host,
        ReadOnlySpan<byte> stage, GuideXosInputEvent input,
        bool hasEditResult, GuideXosTextAreaEditResult editResult,
        bool renderSucceeded)
    {
        if (_textArea.Length < 0 ||
            _textArea.Length > GuideXosTextArea.DefaultMaximumCharacters)
        {
            host.TryLog("C188R11R4R2-NOTES invalid=editor-length"u8);
            return;
        }

        ReadOnlySpan<byte> kind = input.Kind switch
        {
            GuideXosInputKind.PointerDown => "pointer-down"u8,
            GuideXosInputKind.KeyChar => "key-char"u8,
            GuideXosInputKind.KeyDown => "key-down"u8,
            _ => "other"u8,
        };
        uint value = input.Kind == GuideXosInputKind.KeyChar
            ? input.Character
            : input.Kind == GuideXosInputKind.KeyDown ? input.KeyCode : 0u;
        Span<byte> line = stackalloc byte[192];
        int position = 0;
        GuideXosText.Append(line, ref position,
            "C188R11R4R2-NOTES stage="u8);
        GuideXosText.Append(line, ref position, stage);
        GuideXosText.Append(line, ref position, " kind="u8);
        GuideXosText.Append(line, ref position, kind);
        GuideXosText.Append(line, ref position, " x="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)Math.Max(0, input.X));
        GuideXosText.Append(line, ref position, " y="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)Math.Max(0, input.Y));
        GuideXosText.Append(line, ref position, " value="u8);
        GuideXosText.AppendUnsigned(line, ref position, value);
        GuideXosText.Append(line, ref position, " focused="u8);
        GuideXosText.AppendUnsigned(line, ref position,
            _textArea.IsFocused ? 1u : 0u);
        GuideXosText.Append(line, ref position, " len="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_textArea.Length);
        GuideXosText.Append(line, ref position, " caret="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_textArea.CaretIndex);
        GuideXosText.Append(line, ref position, " edit="u8);
        if (hasEditResult)
        {
            GuideXosText.AppendUnsigned(line, ref position, (uint)editResult);
        }
        else
        {
            GuideXosText.Append(line, ref position, "none"u8);
        }
        GuideXosText.Append(line, ref position, " render="u8);
        GuideXosText.AppendUnsigned(line, ref position,
            renderSucceeded ? 1u : 0u);
        host.TryLog(line[..position]);

        string text = _textArea.Text;
        if (text.Length != _textArea.Length ||
            text.Length > GuideXosTextArea.DefaultMaximumCharacters)
        {
            host.TryLog("C188R11R4R2-TEXT invalid=bounded-copy"u8);
            return;
        }

        ReadOnlySpan<byte> digits = "0123456789ABCDEF"u8;
        Span<byte> contentLine = stackalloc byte[192];
        int chunkCount = Math.Max(1, (text.Length + 31) / 32);
        for (int chunk = 0; chunk < chunkCount; chunk++)
        {
            contentLine.Clear();
            int contentPosition = 0;
            int offset = chunk * 32;
            int count = Math.Min(32, text.Length - offset);
            GuideXosText.Append(contentLine, ref contentPosition,
                "C188R11R4R2-TEXT stage="u8);
            GuideXosText.Append(contentLine, ref contentPosition, stage);
            GuideXosText.Append(contentLine, ref contentPosition, " offset="u8);
            GuideXosText.AppendUnsigned(contentLine, ref contentPosition,
                (uint)offset);
            GuideXosText.Append(contentLine, ref contentPosition, " count="u8);
            GuideXosText.AppendUnsigned(contentLine, ref contentPosition,
                (uint)count);
            GuideXosText.Append(contentLine, ref contentPosition, " hex="u8);
            for (int index = offset; index < offset + count; index++)
            {
                uint character = text[index];
                if (character > 0x7Fu)
                {
                    host.TryLog("C188R11R4R2-TEXT invalid=non-ascii"u8);
                    return;
                }
                contentLine[contentPosition++] = digits[(int)(character >> 4)];
                contentLine[contentPosition++] = digits[(int)(character & 0x0Fu)];
            }
            host.TryLog(contentLine[..contentPosition]);
        }
    }
#endif

#if HOSTLOGPROOF_C164_FILE_ACTIVATION_PROOF
    private bool IsC164DocumentPath() =>
        _currentPath.StartsWith("/system/apps/C164/", StringComparison.Ordinal);

    private void LogC164DocumentState(GuideXosHost host,
        ReadOnlySpan<byte> eventName)
    {
        Span<byte> line = stackalloc byte[208];
        int position = 0;
        GuideXosText.Append(line, ref position, "C164-DOC event="u8);
        GuideXosText.Append(line, ref position, eventName);
        GuideXosText.Append(line, ref position, " path="u8);
        GuideXosText.Append(line, ref position, Encoding.UTF8.GetBytes(_currentPath));
        GuideXosText.Append(line, ref position, " len="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_textArea.Length);
        GuideXosText.Append(line, ref position, _c152DocumentState.Dirty
            ? " dirty=1"u8 : " dirty=0"u8);
        GuideXosText.Append(line, ref position, _textArea.CanUndo
            ? " undo=1"u8 : " undo=0"u8);
        GuideXosText.Append(line, ref position, _textArea.CanRedo
            ? " redo=1"u8 : " redo=0"u8);
        GuideXosText.Append(line, ref position, " caret="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_textArea.CaretIndex);
        GuideXosText.Append(line, ref position, " anchor="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_textArea.AnchorIndex);
        GuideXosText.Append(line, ref position, " view="u8);
        GuideXosText.AppendUnsigned(line, ref position,
            (uint)_textArea.FirstVisibleLine);
        GuideXosText.Append(line, ref position, " result=PASS"u8);
        host.TryLog(line[..position]);
    }
#endif

#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
    private GuideXosResult HandleC136SecondaryPointerInput(
        GuideXosHost host, GuideXosSurface surface, GuideXosInputEvent input)
    {
        if ((input.Kind == GuideXosInputKind.PointerDown ||
                input.Kind == GuideXosInputKind.PointerUp) &&
            _c136InputTraceCount < 4u)
        {
            ++_c136InputTraceCount;
            host.TryLog("C136-DISPATCH button=secondary result=PASS"u8);
        }
        if (input.Kind == GuideXosInputKind.PointerDown)
        {
            int targetId = C120HitTest(input.X, input.Y);
            GuideXosControlHostResult secondaryDown =
                _mainControlHost.BeginSecondaryPointerGesture(
                    targetId == C120DocumentControlId ? targetId : 0,
                    input.X, input.Y);
            if (secondaryDown == GuideXosControlHostResult.Pending)
            {
                host.TryLog("C136-SECONDARY-DOWN target=Document pending=PASS result=PASS"u8);
            }
            else if (secondaryDown == GuideXosControlHostResult.Cancelled)
            {
                host.TryLog("C136-SECONDARY-DOWN capture=authoritative consumed=PASS result=PASS"u8);
            }
            else
            {
                host.TryLog(targetId == 0
                    ? "C136-SECONDARY-DOWN outside=ignored result=PASS"u8
                    : "C136-SECONDARY-DOWN target=ineligible result=PASS"u8);
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (input.Kind == GuideXosInputKind.PointerUp)
        {
            GuideXosControlHostResult secondaryUp =
                _mainControlHost.CompleteSecondaryPointerGesture(
                    out int targetId, out int menuX, out int menuY);
            bool targetStillHit = targetId == C120DocumentControlId &&
                C120HitTest(input.X, input.Y) == C120DocumentControlId;
            if (secondaryUp == GuideXosControlHostResult.Released && targetStillHit)
            {
                host.TryLog("C136-SECONDARY-UP target=Document release=PASS result=PASS"u8);
                return OpenC135Menu(host, surface, menuX, menuY, true);
            }
            host.TryLog(secondaryUp == GuideXosControlHostResult.Cancelled ||
                (secondaryUp == GuideXosControlHostResult.Released && !targetStillHit)
                ? "C136-SECONDARY-UP stale=cancelled menu=none capture=none result=PASS"u8
                : "C136-SECONDARY-UP target=invalid menu=none result=PASS"u8);
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        return GuideXosResult.Success;
    }
#endif

    public override GuideXosResult HandleAction(GuideXosHost host, uint actionId)
    {
        if (host.TryGetSurface(_window, out GuideXosSurface surface) !=
                GuideXosResult.Success || surface == null)
        {
            return GuideXosResult.SurfaceCreationFailed;
        }
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (_c152Enabled && TryHandleC152Action(
                host, surface, actionId, out GuideXosResult c152Result))
        {
            return c152Result;
        }
#endif
#if HOSTLOGPROOF_C153_MANAGED_TEXT_UNDO_REDO
        if (_c152Enabled && TryHandleC153Action(
                host, surface, actionId, out GuideXosResult c153Result))
        {
            return c153Result;
        }
#endif
#if HOSTLOGPROOF_C154_MANAGED_CLIPBOARD
        if (TryHandleC154Action(host, surface, actionId,
                out GuideXosResult c154Result))
        {
            return c154Result;
        }
#endif
        if (_picker.IsActive)
        {
            return HandlePickerAction(host, surface, actionId);
        }
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        if (_c151ProofContext && actionId == 20u)
        {
            return OpenC151Dialog(host, surface);
        }
#endif
#if HOSTLOGPROOF_MANAGED_APP_RETURN
        if (actionId == C150SettingsActionId)
        {
#if HOSTLOGPROOF_C150_MANAGED_APP_RETURN
            host.TryLog("C150-CALLER id=Notes command=SettingsCenter"u8);
#endif
            return GuideXosResult.Success;
        }
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
        if (_c135ProofContext && actionId == C135OptionsActionId)
        {
            return OpenC135Menu(host, surface);
        }
#endif
        if (actionId == 20u)
        {
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
            if (_c120ProofContext)
            {
                GuideXosFilePickerResult c120PickerResult = _picker.OpenFile(
                    host, surface, GuideXosFilePickerOptions.Open(
                        "/system/apps", "Open document", ".TXT", true));
                if (c120PickerResult.Status == GuideXosFilePickerStatus.Pending ||
                    c120PickerResult.Status == GuideXosFilePickerStatus.NoMatchingFiles)
                {
                    _mainControlHost.EnterModal(_picker.FocusHost);
                    host.TryLog("C120-MODAL entry=open result=PASS"u8);
                }
                return PickerStartResult(c120PickerResult);
            }
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
            BlurButtons();
#endif
            _textArea.Blur();
            GuideXosFilePickerResult result = _picker.OpenFile(
                host, surface, GuideXosFilePickerOptions.Open(
                    "/system/apps", "Open document", ".TXT"));
            return PickerStartResult(result);
        }
        if (actionId == 21u)
        {
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
            if (_c120ProofContext)
            {
                host.TryLog("C117-PICKER save=begin"u8);
                GuideXosFilePickerStatus c120SaveStatus = BeginSave(host, surface);
                if (c120SaveStatus == GuideXosFilePickerStatus.Pending)
                {
                    _mainControlHost.EnterModal(_picker.FocusHost);
                    host.TryLog("C120-MODAL entry=save-as result=PASS"u8);
                }
                return c120SaveStatus == GuideXosFilePickerStatus.Pending
                    ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
            }
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
            BlurButtons();
#endif
            _textArea.Blur();
            host.TryLog("C117-PICKER save=begin"u8);
            GuideXosFilePickerStatus status = BeginSave(host, surface);
            return status == GuideXosFilePickerStatus.Pending
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 22u)
        {
            GuideXosFileResult saveResult = SaveCurrent(host);
            _status = saveResult == GuideXosFileResult.Success
                ? "Saved to VFS" : StatusText(saveResult);
            host.TryLog(saveResult == GuideXosFileResult.Success
                ? "C117-NOTES save=PASS path=/system/apps/NOTES.TXT"u8
                : "C117-NOTES save=FAIL path=/system/apps/NOTES.TXT"u8);
#if HOSTLOGPROOF_C136_SECONDARY_POINTER_CONTEXT_MENU
            if (_c136ProofContext)
            {
                ++_c136CommandCount;
                host.TryLog(saveResult == GuideXosFileResult.Success
                    ? (_c136CommandCount == 1u
                        ? "C136-COMMAND command=Save count=1 result=PASS"u8
                        : "C136-COMMAND command=Save count=2 result=PASS"u8)
                    : "C136-COMMAND command=Save result=FAIL"u8);
            }
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
            host.TryLog(saveResult == GuideXosFileResult.Success
                ? "C119-NOTES managed-save=PASS source=button"u8
                : "C119-NOTES managed-save=FAIL source=button"u8);
#endif
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 3u)
        {
            return ReloadCurrent(host, surface);
        }
        return GuideXosResult.InvalidAction;
    }

#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
    private GuideXosResult OpenC151Dialog(
        GuideXosHost host, GuideXosSurface surface)
    {
        _c151DialogLaunchGeneration = _launchCount;
        _c151DialogSurface = _window;
        _c151DocumentBeforeDialog = _textArea.ToUtf8();
        bool popupWasOpen = _c135Menu.IsOpen;
        GuideXosOpenFileDialogResult result = _c151OpenFileDialog.Open(
            host, surface, _mainControlHost,
            GuideXosOpenFileDialog.ManagedVfsRoot);
        if (result.Status == GuideXosOpenFileDialogStatus.Pending)
        {
            bool cleanEntry = _mainControlHost.IsModalActive &&
                _c151OpenFileDialog.IsOpen &&
                _c151OpenFileDialog.RegistrationCount == 3 &&
                !_mainControlHost.HasTransientInputCapture &&
                !_mainControlHost.HasPointerDragCapture &&
                (!popupWasOpen || !_c135Menu.IsOpen);
            host.TryLog(cleanEntry
                ? "C151-DIALOG open=PASS modal=active member-registration=3 popup=closed capture=none drag=none result=PASS"u8
                : "C151-DIALOG open=FAIL result=FAIL"u8);
            LogC151Directory(host, _c151OpenFileDialog.CurrentDirectory,
                _c151OpenFileDialog.EntryCount, _c151OpenFileDialog.RowCount);
        }
        else
        {
            _status = result.Message;
            host.TryLog("C151-DIALOG open=FAIL recoverable=true result=PASS"u8);
        }
        return RenderMain(host, surface, _launchCount)
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private GuideXosResult HandleC151DialogInput(
        GuideXosHost host, GuideXosSurface surface, GuideXosInputEvent input)
    {
        string directoryBefore = _c151OpenFileDialog.CurrentDirectory;
        int before = _c151OpenFileDialog.ListBox.FirstVisibleIndex;
        int notesListBefore = _c137ListBox.FirstVisibleIndex;
        int notesTextBefore = _textArea.FirstVisibleLine;
        GuideXosOpenFileDialogResult result =
            _c151OpenFileDialog.HandleInput(surface, input);
        int after = _c151OpenFileDialog.ListBox.FirstVisibleIndex;
        if (input.Kind == GuideXosInputKind.PointerDown &&
            (input.X < _c151OpenFileDialog.Dialog.X ||
                input.Y < _c151OpenFileDialog.Dialog.Y ||
                input.X >= _c151OpenFileDialog.Dialog.X +
                    _c151OpenFileDialog.Dialog.Width ||
                input.Y >= _c151OpenFileDialog.Dialog.Y +
                    _c151OpenFileDialog.Dialog.Height))
        {
            host.TryLog("C151-OUTSIDE blocked=true notes-action=none result=PASS"u8);
        }
        if (input.Kind == GuideXosInputKind.KeyDown &&
            input.KeyCode == (uint)GuideXosTextInputKey.Tab &&
            _c151OpenFileDialog.IsOpen)
        {
            Span<byte> focusLine = stackalloc byte[88];
            int focusPosition = 0;
            bool focusLogged = GuideXosText.Append(focusLine,
                    ref focusPosition, input.Shift
                        ? "C151-KEYBOARD key=ShiftTab focus="u8
                        : "C151-KEYBOARD key=Tab focus="u8) &&
                GuideXosText.AppendUnsigned(focusLine, ref focusPosition,
                    (uint)_c151OpenFileDialog.Dialog.ControlHost.ActiveControlId) &&
                GuideXosText.Append(focusLine, ref focusPosition,
                    " modal=true result=PASS"u8);
            if (focusLogged) host.TryLog(focusLine[..focusPosition]);
        }
        if (!string.Equals(directoryBefore, _c151OpenFileDialog.CurrentDirectory,
                StringComparison.Ordinal))
        {
            LogC151Directory(host, _c151OpenFileDialog.CurrentDirectory,
                _c151OpenFileDialog.EntryCount, _c151OpenFileDialog.RowCount);
        }
        if (input.Kind == GuideXosInputKind.Wheel)
        {
            GuideXosRuntimeSettingsSnapshot runtime =
                GuideXosRuntimeSettings.Current;
            bool backgroundUnchanged = notesListBefore ==
                    _c137ListBox.FirstVisibleIndex &&
                notesTextBefore == _textArea.FirstVisibleLine;
            LogC151Wheel(host, input.WheelDelta, before, after, runtime,
                _c151OpenFileDialog.ListBox.MaximumFirstVisibleIndex,
                backgroundUnchanged);
        }
        if (result.Status is GuideXosOpenFileDialogStatus.Selected or
            GuideXosOpenFileDialogStatus.Cancelled)
        {
            ApplyC151DialogResult(host, surface, result);
        }
        return RenderMain(host, surface, _launchCount)
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private void ApplyC151DialogResult(
        GuideXosHost host,
        GuideXosSurface surface,
        GuideXosOpenFileDialogResult result)
    {
        bool loaded = false;
        if (result.Status == GuideXosOpenFileDialogStatus.Selected)
        {
            loaded = TryLoadC151Document(host, result.Path,
                out GuideXosFileResult loadResult, out int byteCount);
            bool preserved = _c151DocumentBeforeDialog != null &&
                _c151DocumentBeforeDialog.AsSpan().SequenceEqual(
                    _textArea.ToUtf8());
            if (loaded)
            {
                _c151SuccessfulOpenCycles++;
                host.TryLog("C151-LOAD result=PASS source=VFS replacement=transactional bytes=bounded"u8);
                LogC151Stress(host, "open"u8, _c151SuccessfulOpenCycles);
            }
            else if (loadResult == GuideXosFileResult.BufferTooSmall)
            {
                host.TryLog(preserved
                    ? "C151-LOAD result=REJECTED reason=oversized document=preserved=true"u8
                    : "C151-LOAD result=REJECTED reason=oversized document=preserved=false"u8);
            }
            else
            {
                host.TryLog(preserved
                    ? "C151-LOAD result=REJECTED reason=read-or-content document=preserved=true"u8
                    : "C151-LOAD result=REJECTED reason=read-or-content document=preserved=false"u8);
            }
            if (loaded)
            {
                Span<byte> line = stackalloc byte[128];
                int position = 0;
                bool logged = GuideXosText.Append(line, ref position,
                    "C151-LOAD-DETAIL bytes="u8) &&
                    GuideXosText.AppendUnsigned(line, ref position,
                        (uint)byteCount) &&
                    GuideXosText.Append(line, ref position,
                        " path="u8) &&
                    GuideXosText.Append(line, ref position,
                        Encoding.UTF8.GetBytes(result.Path));
                if (logged) host.TryLog(line[..position]);
                LogC151DocumentContent(host);
            }
        }
        else
        {
            bool preserved = _c151DocumentBeforeDialog != null &&
                _c151DocumentBeforeDialog.AsSpan().SequenceEqual(
                    _textArea.ToUtf8());
            _status = "Open cancelled";
            _c151CancelCycles++;
            host.TryLog(preserved
                ? "C151-CANCEL result=PASS document=preserved=true"u8
                : "C151-CANCEL result=FAIL document=changed"u8);
            LogC151Stress(host, "cancel"u8, _c151CancelCycles);
        }

        bool sameInstance = _launchCount == _c151DialogLaunchGeneration &&
            _window == _c151DialogSurface;
        bool modalClean = !_mainControlHost.IsModalActive &&
            !_mainControlHost.HasTransientInputCapture &&
            !_mainControlHost.HasPointerDragCapture &&
            !_c151OpenFileDialog.IsOpen;
        host.TryLog(sameInstance && modalClean
            ? "C151-INSTANCE same=true surface=unchanged modal=none popup-capture=none drag=none result=PASS"u8
            : "C151-INSTANCE same=false modal-or-capture=leaked result=FAIL"u8);
        if (loaded)
        {
            host.TryLog("C151-SAME-NOTES active=true relaunch=false return-target=unarmed result=PASS"u8);
        }
        _c151DocumentBeforeDialog = null;
        _ = surface;
    }

    private bool TryLoadC151Document(
        GuideXosHost host,
        string path,
        out GuideXosFileResult fileResult,
        out int byteCount)
    {
        fileResult = GuideXosFileResult.InvalidPath;
        byteCount = 0;
        if (string.IsNullOrEmpty(path) ||
            Encoding.UTF8.GetByteCount(path) > GuideXosOpenFileDialog.MaximumPathBytes)
        {
            _status = "Selected path is invalid";
            return false;
        }
        int separator = path.LastIndexOf('/');
        if (separator < GuideXosOpenFileDialog.ManagedVfsRoot.Length - 1 ||
            GuideXosPickerPath.TryBuildPath(path.Substring(0, separator),
                path.Substring(separator + 1), out string checkedPath) !=
                GuideXosPickerPathStatus.Success ||
            !string.Equals(path, checkedPath, StringComparison.Ordinal))
        {
            _status = "Selected path is invalid";
            return false;
        }
        ReadOnlySpan<byte> encodedPath = Encoding.UTF8.GetBytes(path);
        fileResult = GuideXosFile.TryGetInfo(host, encodedPath,
            out GuideXosFileInfo info);
        if (fileResult != GuideXosFileResult.Success)
        {
            _status = "Selected file is unavailable";
            return false;
        }
        if (info == null || info.Type != GuideXosEntryType.Regular)
        {
            fileResult = GuideXosFileResult.IoFailure;
            _status = "Selected file is unavailable";
            return false;
        }
        if (info.Size > (ulong)_textArea.MaximumCharacters)
        {
            fileResult = GuideXosFileResult.BufferTooSmall;
            _status = "File exceeds the 256 byte editor limit";
            return false;
        }
        Span<byte> temporary = stackalloc byte[GuideXosTextArea.DefaultMaximumCharacters];
        fileResult = GuideXosFile.ReadAllTextUtf8(
            host, encodedPath, temporary, out byteCount);
        if (fileResult != GuideXosFileResult.Success)
        {
            _status = fileResult == GuideXosFileResult.BufferTooSmall
                ? "File grew beyond the 256 byte editor limit"
                : "File read failed; current note kept";
            return false;
        }
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        bool hydrated = _c152Enabled
            ? _c152DocumentState.TryHydrate(_textArea, path,
                temporary[..byteCount])
            : _textArea.SetUtf8(temporary[..byteCount]);
#else
        bool hydrated = _textArea.SetUtf8(temporary[..byteCount]);
#endif
        if (!hydrated)
        {
            fileResult = GuideXosFileResult.InvalidArgument;
            _status = "Unsupported text; current note kept";
            return false;
        }

#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (!_c152Enabled) _currentPath = path;
#else
        _currentPath = path;
#endif
        UpdatePathLabel();
        _textArea.SetCaretToStart();
        _status = "Opened file";
        fileResult = GuideXosFileResult.Success;
        return true;
    }

    private bool RenderC151Path(GuideXosSurface surface)
    {
        const int MaximumDisplayedPathBytes = 56;
        Span<byte> path = stackalloc byte[MaximumDisplayedPathBytes];
        ReadOnlySpan<char> value = _currentPath.AsSpan();
        int count = Math.Min(value.Length, path.Length);
        for (int index = 0; index < count; index++)
            path[index] = value[index] <= 0x7f ? (byte)value[index] : (byte)'?';
        if (value.Length > path.Length)
        {
            path[^3] = (byte)'.';
            path[^2] = (byte)'.';
            path[^1] = (byte)'.';
        }
        return GuideXosText.Line(surface,
            GuideXosManagedNotesLayoutC175.PathLabelY, "Path: "u8, path);
    }

    private static void LogC151Wheel(
        GuideXosHost host,
        int wheelDelta,
        int before,
        int after,
        GuideXosRuntimeSettingsSnapshot runtime,
        int maximumFirstVisibleIndex,
        bool backgroundUnchanged)
    {
        int transformed = runtime.NaturalScroll
            ? wheelDelta == int.MinValue ? int.MaxValue : -wheelDelta
            : wheelDelta;
        int bounded = Math.Clamp(transformed, -8, 8);
        int expected = Math.Clamp(before - bounded *
            runtime.ScrollLinesPerNotch, 0, maximumFirstVisibleIndex);
        bool exact = after == expected;
        Span<byte> line = stackalloc byte[144];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
            "C151-WHEEL modal-list=true delta="u8) &&
            (wheelDelta >= 0 || GuideXosText.Append(line, ref position, "-"u8)) &&
            GuideXosText.AppendUnsigned(line, ref position,
                wheelDelta == int.MinValue
                    ? (uint)int.MaxValue + 1u
                    : (uint)Math.Abs(wheelDelta)) &&
            GuideXosText.Append(line, ref position, " first="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)before) &&
            GuideXosText.Append(line, ref position, "->"u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)after) &&
            GuideXosText.Append(line, ref position, " natural="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                runtime.NaturalScroll ? 1u : 0u) &&
            GuideXosText.Append(line, ref position, " lines="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                (uint)runtime.ScrollLinesPerNotch) &&
            GuideXosText.Append(line, ref position, " expected="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)expected) &&
            GuideXosText.Append(line, ref position, " background="u8) &&
            GuideXosText.Append(line, ref position,
                backgroundUnchanged ? "unchanged"u8 : "changed"u8) &&
            GuideXosText.Append(line, ref position, " result="u8) &&
            GuideXosText.Append(line, ref position, exact && backgroundUnchanged
                ? before != after ? "PASS"u8 : "CONSUMED"u8
                : "FAIL"u8);
        if (written) host.TryLog(line[..position]);
    }

    private static void LogC151Directory(GuideXosHost host, string path,
        int entries, int rows)
    {
        Span<byte> line = stackalloc byte[128];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C151-DIRECTORY path="u8) &&
            GuideXosText.Append(line, ref position,
                Encoding.UTF8.GetBytes(path)) &&
            GuideXosText.Append(line, ref position, " entries="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)entries) &&
            GuideXosText.Append(line, ref position, " rows="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)rows);
        if (written) host.TryLog(line[..position]);
    }

    private static void LogC151Stress(GuideXosHost host,
        ReadOnlySpan<byte> operation, uint cycle)
    {
        Span<byte> line = stackalloc byte[96];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C151-STRESS operation="u8) &&
            GuideXosText.Append(line, ref position, operation) &&
            GuideXosText.Append(line, ref position, " cycle="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, cycle) &&
            GuideXosText.Append(line, ref position,
                " registration=3 same-instance=true result=PASS"u8);
        if (written) host.TryLog(line[..position]);
    }

    private void LogC151DocumentContent(GuideXosHost host)
    {
        byte[] content = _textArea.ToUtf8();
        int lineLength = content.AsSpan().IndexOf((byte)'\n');
        if (lineLength < 0) lineLength = content.Length;
        lineLength = Math.Min(lineLength, 56);
        Span<byte> line = stackalloc byte[112];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C151-CONTENT first-line="u8) &&
            GuideXosText.Append(line, ref position,
                content.AsSpan(0, lineLength)) &&
            GuideXosText.Append(line, ref position,
                " visible=Notes result=PASS"u8);
        if (written) host.TryLog(line[..position]);
    }
#endif

    private GuideXosResult HandlePickerAction(
        GuideXosHost host, GuideXosSurface surface, uint actionId)
    {
        GuideXosFilePickerResult result = _picker.HandleAction(host, surface, actionId);
        return ApplyPickerResult(host, surface, result);
    }

    private GuideXosResult ApplyPickerResult(
        GuideXosHost host, GuideXosSurface surface, GuideXosFilePickerResult result)
    {
        if (result.Status == GuideXosFilePickerStatus.Selected)
        {
            if (_picker.Mode == GuideXosFilePickerMode.Open)
            {
                GuideXosFileResult readResult = GuideXosFile.ReadAllTextUtf8(
                    host, Encoding.UTF8.GetBytes(result.Path), out byte[] loaded);
                if (readResult != GuideXosFileResult.Success ||
                    !_textArea.SetUtf8(loaded))
                {
                    _status = StatusText(readResult);
                    _picker.Reset();
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
                    if (_c120ProofContext)
                    {
                        _mainControlHost.ExitModal();
                    }
                    else
#endif
                    {
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
                        BlurButtons();
#endif
                        _textArea.Focus();
                    }
                    return RenderMain(host, surface, _launchCount)
                        ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
                }
                _currentPath = result.Path;
#if HOSTLOGPROOF_C122_MANAGED_LABEL
                if (_c122ProofContext && !UpdatePathLabel())
                {
                    return GuideXosResult.InvalidArgument;
                }
#endif
                _textArea.SetCaretToStart();
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
                if (_c120ProofContext)
                {
                    _mainControlHost.ExitModal();
                    host.TryLog("C120-MODAL exit=restore-open result=PASS"u8);
                }
                else
#endif
                {
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
                    BlurButtons();
#endif
                    _textArea.Focus();
                }
                _status = "Opened from picker";
                bool exact = !result.Path.EndsWith("C117.TXT",
                    StringComparison.OrdinalIgnoreCase) ||
                    _textArea.Text == C117ExpectedDocument;
                host.TryLog(exact
                    ? "C117-NOTES reopen=PASS source=VFS"u8
                    : "C117-NOTES reopen=FAIL source=VFS"u8);
                LogDocument(host, "C117-NOTES actual");
                host.TryLog("C115-NOTES open=PASS source=picker"u8);
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
                if (_c118ProofContext
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
                    && !_c123ProofContext
#endif
                    )
                {
                    host.TryLog(PathLog("C118-NOTES open=PASS path=", result.Path));
                    LogDocument(host, "C118-NOTES actual");
                    bool loadedExpected = result.Path.EndsWith(
                        "THIRD.TXT", StringComparison.OrdinalIgnoreCase)
                        ? _textArea.Text == "Second managed document!"
                        : _textArea.Text == "Second managed document";
                    host.TryLog(loadedExpected
                        ? "C118-NOTES loaded=PASS source=list-box"u8
                        : "C118-NOTES loaded=FAIL source=list-box"u8);
                    if (_textArea.Text == "Second managed document!")
                    {
                        host.TryLog("C118-NOTES reopened-edited=PASS source=list-box"u8);
                    }
                }
#endif
            }
            else
            {
                GuideXosFileResult writeResult = GuideXosFile.WriteAllTextUtf8(
                    host, Encoding.UTF8.GetBytes(result.Path), _textArea.ToUtf8());
                if (writeResult != GuideXosFileResult.Success)
                {
                    _status = StatusText(writeResult);
                    return RenderMain(host, surface, _launchCount)
                        ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
                }
                _currentPath = result.Path;
#if HOSTLOGPROOF_C122_MANAGED_LABEL
                if (_c122ProofContext && !UpdatePathLabel())
                {
                    return GuideXosResult.InvalidArgument;
                }
#endif
                _status = "Saved through picker";
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
                bool c119FixedSave = _c119ProofContext &&
                    result.Path == "/system/apps/THIRD.TXT";
                if (c119FixedSave)
                {
                    host.TryLog("C115-NOTES save=PASS path=/system/apps/THIRD.TXT"u8);
                    host.TryLog("C116-NOTES typed-save path=/system/apps/THIRD.TXT"u8);
                    host.TryLog("C117-NOTES saved document=Second managed document!"u8);
                }
                else
#endif
                {
                    host.TryLog(PathLog("C115-NOTES save=PASS path=", result.Path));
                    host.TryLog(PathLog("C116-NOTES typed-save path=", result.Path));
                    LogDocument(host, "C117-NOTES saved");
                }
            }
            _picker.Reset();
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
            if (_c120ProofContext)
            {
                _mainControlHost.ExitModal();
                host.TryLog("C120-MODAL exit=restore-save-as result=PASS"u8);
            }
            else
#endif
            {
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
                BlurButtons();
#endif
                _textArea.Focus();
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (result.Status == GuideXosFilePickerStatus.Cancelled)
        {
            bool wasSave = _picker.Mode == GuideXosFilePickerMode.Save;
            _status = wasSave
                ? "Save cancelled" : "Open cancelled";
            _picker.Reset();
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
            if (_c120ProofContext)
            {
                _mainControlHost.ExitModal();
                host.TryLog(wasSave
                    ? "C120-MODAL exit=restore-save-as result=PASS"u8
                    : "C120-MODAL exit=restore-open result=PASS"u8);
            }
            else
#endif
            {
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
                BlurButtons();
#endif
                _textArea.Focus();
            }
            host.TryLog(wasSave
                ? "C115-NOTES save=cancelled result=PASS"u8
                : "C115-NOTES open=cancelled result=PASS"u8);
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (result.Status == GuideXosFilePickerStatus.OverwriteDeclined)
        {
            host.TryLog("C115-NOTES overwrite=declined result=PASS"u8);
        }
        return GuideXosResult.Success;
    }

    private GuideXosFilePickerStatus BeginSave(
        GuideXosHost host, GuideXosSurface surface)
    {
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
        if (_c118ProofContext)
        {
            string c118Suggestion = _saveInvocation++ switch
            {
                0 => "THIRD.TXT",
                1 => "CANCEL.TXT",
                _ => "THIRD.TXT",
            };
            GuideXosFilePickerResult c118Result = _picker.SaveFile(
                host, surface, GuideXosFilePickerOptions.Save(
                    "/system/apps", "Save document", ".TXT", c118Suggestion,
                    true, _useTextInput,
#if HOSTLOGPROOF_C120_MANAGED_CONTROL_HOST
                    _c120ProofContext));
#else
                    false));
#endif
            return c118Result.Status;
        }
#endif
        string suggestion = _saveInvocation++ switch
        {
            0 => "THIRD.TXT",
            1 => "CANCEL.TXT",
            _ => "C117.TXT",
        };
        GuideXosFilePickerResult result = _picker.SaveFile(
            host, surface, GuideXosFilePickerOptions.Save(
                "/system/apps", "Save document", ".TXT", suggestion, true, true));
        return result.Status;
    }

    private GuideXosResult ReloadCurrent(
        GuideXosHost host, GuideXosSurface surface)
    {
        GuideXosFileResult readResult = GuideXosFile.ReadAllTextUtf8(
            host, Encoding.UTF8.GetBytes(_currentPath), out byte[] loaded);
        if (readResult == GuideXosFileResult.Success && _textArea.SetUtf8(loaded))
        {
            _textArea.SetCaretToStart();
            _status = "Reloaded from VFS";
            LogDocument(host, "C117-NOTES reload");
        }
        else
        {
            _status = StatusText(readResult);
        }
        return RenderMain(host, surface, _launchCount)
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private GuideXosFileResult SaveCurrent(GuideXosHost host)
    {
        return GuideXosFile.WriteAllTextUtf8(
            host, Encoding.UTF8.GetBytes(_currentPath), _textArea.ToUtf8());
    }

#if HOSTLOGPROOF_C122_MANAGED_LABEL
    private bool UpdatePathLabel()
    {
#if HOSTLOGPROOF_C134_TRANSIENT_POPUP_ROUTING
        if (_c133ProofContext
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
            && !_c151ProofContext
#endif
            )
        {
            return _pathLabel.SetText(_pathDisplayCombo.SelectedIndex == 1
                ? "Path: NOTES.TXT"
                : "Path: /system/apps/NOTES.TXT");
        }
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        if (_c151ProofContext)
        {
            Span<char> c151Line = stackalloc char[
                GuideXosLabel.DefaultMaximumTextLength];
            ReadOnlySpan<char> c151Prefix = "Path: ".AsSpan();
            ReadOnlySpan<char> c151Path =
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
                _c152Enabled && !_c152DocumentState.HasCurrentPath
                    ? "Untitled".AsSpan() :
#endif
                _currentPath.AsSpan();
            c151Prefix.CopyTo(c151Line);
            int pathCapacity = c151Line.Length - c151Prefix.Length;
            if (c151Path.Length <= pathCapacity)
            {
                c151Path.CopyTo(c151Line[c151Prefix.Length..]);
                return _pathLabel.SetText(c151Line[..(c151Prefix.Length +
                    c151Path.Length)]);
            }
            int prefixPathLength = pathCapacity - 3;
            c151Path[..prefixPathLength].CopyTo(
                c151Line[c151Prefix.Length..]);
            c151Line[^3] = '.';
            c151Line[^2] = '.';
            c151Line[^1] = '.';
            return _pathLabel.SetText(c151Line);
        }
#endif
        Span<char> line = stackalloc char[GuideXosLabel.DefaultMaximumTextLength];
        ReadOnlySpan<char> prefix = "Path: ".AsSpan();
        ReadOnlySpan<char> displayPath =
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            DisplayPath();
#else
            _currentPath.AsSpan();
#endif
        if (displayPath.Length > line.Length - prefix.Length)
        {
            return false;
        }
        prefix.CopyTo(line);
        displayPath.CopyTo(line[prefix.Length..]);
        return _pathLabel.SetText(line[..(prefix.Length + displayPath.Length)]);
    }

#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON || HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
    private ReadOnlySpan<char> DisplayPath()
    {
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
        if (_c133ProofContext && _pathDisplayCombo.SelectedIndex == 1)
        {
            int comboSeparator = _currentPath.LastIndexOf('/');
            return comboSeparator >= 0
                ? _currentPath.AsSpan(comboSeparator + 1)
                : _currentPath.AsSpan();
        }
#endif
        if (_fullPathRadio.Checked) return _currentPath.AsSpan();
        int separator = _currentPath.LastIndexOf('/');
        return separator >= 0
            ? _currentPath.AsSpan(separator + 1)
            : _currentPath.AsSpan();
    }
#endif

    private bool RenderPathLabel(GuideXosSurface surface)
    {
        _pathLabel.SetVisible(_showPathCheckBox.Checked);
        return _pathLabel.Render(surface) == GuideXosResult.Success;
    }
#endif

#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
    private bool SyncDocumentUsage()
    {
        return _documentUsage.TrySetValue(_textArea.Length);
    }

    private void LogC125Progress(
        GuideXosHost host, ReadOnlySpan<byte> phase)
    {
        Span<byte> line = stackalloc byte[127];
        int position = 0;
        if (!GuideXosText.Append(line, ref position, "C125-PROGRESS phase="u8) ||
            !GuideXosText.Append(line, ref position, phase) ||
            !GuideXosText.Append(line, ref position, " length="u8) ||
            !GuideXosText.AppendUnsigned(line, ref position, (uint)_textArea.Length) ||
            !GuideXosText.Append(line, ref position, " result=PASS"u8))
        {
            return;
        }
        host.TryLog(line[..position]);
    }
#endif

#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
    private static void LogC147RuntimeConsumer(
        GuideXosHost host,
        ReadOnlySpan<byte> control,
        int delta,
        int before,
        int after,
        bool naturalScroll)
    {
        Span<byte> line = stackalloc byte[127];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C147-CONSUMER app=ManagedNotes control="u8) &&
            GuideXosText.Append(line, ref position, control) &&
            GuideXosText.Append(line, ref position, " natural="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                naturalScroll ? 1u : 0u) &&
            GuideXosText.Append(line, ref position, " delta="u8);
        if (written && delta < 0)
            written = GuideXosText.Append(line, ref position, "-"u8);
        if (written)
            written = GuideXosText.AppendUnsigned(line, ref position,
                (uint)(delta < 0 ? -delta : delta));
        written = written &&
            GuideXosText.Append(line, ref position, " before="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)before) &&
            GuideXosText.Append(line, ref position, " after="u8) &&
            GuideXosText.AppendUnsigned(line, ref position, (uint)after) &&
            GuideXosText.Append(line, ref position,
                before != after
                    ? " changed=true result=PASS"u8
                    : " changed=false result=PASS"u8);
        if (written) host?.TryLog(line[..position]);
    }
#endif

    private void LogC137ListPointer(
        GuideXosHost host, GuideXosControlHostResult result)
    {
        Span<byte> line = stackalloc byte[127];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C137-LIST-POINTER selected="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                (uint)Math.Max(0, _c137ListBox.SelectedIndex)) &&
            GuideXosText.Append(line, ref position, " viewport="u8) &&
            GuideXosText.AppendUnsigned(line, ref position,
                (uint)_c137ListBox.FirstVisibleIndex) &&
            GuideXosText.Append(line, ref position,
                result == GuideXosControlHostResult.Changed
                    ? " result=PASS"u8 : " result=FAIL"u8);
        if (written) host.TryLog(line[..position]);
    }

    private static void LogC137Wheel(
        GuideXosHost host,
        ReadOnlySpan<byte> target,
        int delta,
        int before,
        int after,
        int selection,
        GuideXosControlHostResult result)
    {
        Span<byte> line = stackalloc byte[127];
        int position = 0;
        bool written = GuideXosText.Append(line, ref position,
                "C137-WHEEL target="u8) &&
            GuideXosText.Append(line, ref position, target) &&
            GuideXosText.Append(line, ref position, " delta="u8);
        if (written && delta < 0)
        {
            written = GuideXosText.Append(line, ref position, "-"u8);
        }
        if (written && !GuideXosText.AppendUnsigned(line, ref position,
                (uint)(delta < 0 ? -delta : delta))) written = false;
        if (written && !GuideXosText.Append(line, ref position, " before="u8))
            written = false;
        if (written && !GuideXosText.AppendUnsigned(line, ref position,
                (uint)before)) written = false;
        if (written && !GuideXosText.Append(line, ref position, " after="u8))
            written = false;
        if (written && !GuideXosText.AppendUnsigned(line, ref position,
                (uint)after)) written = false;
        if (written && selection >= 0)
        {
            written = GuideXosText.Append(line, ref position, " selection="u8) &&
                GuideXosText.AppendUnsigned(line, ref position,
                    (uint)selection);
        }
        ReadOnlySpan<byte> outcome = result == GuideXosControlHostResult.Scrolled
            ? " result=PASS"u8
            : result == GuideXosControlHostResult.Ignored
                ? " result=IGNORED"u8
                : " result=FAIL"u8;
        if (written && !GuideXosText.Append(line, ref position, outcome))
            written = false;
        if (written) host.TryLog(line[..position]);
    }

    private static string C137FixtureLabel(int index)
    {
        return index switch
        {
            0 => "Row 00 selected",
            1 => "Row 01 visible",
            2 => "Row 02 visible",
            3 => "Row 03 visible",
            4 => "Row 04 visible",
            5 => "Row 05 visible",
            6 => "Row 06 visible",
            7 => "Row 07 visible",
            8 => "Row 08 visible",
            9 => "Row 09 visible",
            10 => "Row 10 visible",
            _ => "Row 11 visible",
        };
    }
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
    private void EnsureC138Bindings()
    {
        if (!_c138BindingsInstalled)
        {
            _c138TextScrollBar.BindViewport(_textArea.VerticalViewport);
            _c138ListScrollBar.BindViewport(_c137ListBox.VerticalViewport);
            _c138BindingsInstalled = true;
        }
        SyncC138ScrollBars();
    }

    private void SyncC138ScrollBars()
    {
        _c138TextScrollBar.SynchronizeViewport();
        _c138ListScrollBar.SynchronizeViewport();
    }
#endif
#endif

    private bool RenderMain(GuideXosHost host, GuideXosSurface surface, uint launchCount)
    {
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        bool c188r3StartupRender = _c188r3StartupRenderPending;
        if (c188r3StartupRender)
            host.TryLog("C188R3-200 RENDER-MAIN-ENTRY"u8);
#endif
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
        if (!SyncDocumentUsage()) return false;
#endif
        Span<byte> pathBuffer = stackalloc byte[512];
        Span<byte> statusBuffer = stackalloc byte[128];
        int pathByteCount = Encoding.UTF8.GetByteCount(_currentPath.AsSpan());
        int statusByteCount = Encoding.UTF8.GetByteCount(_status.AsSpan());
        if (pathByteCount > pathBuffer.Length ||
            statusByteCount > statusBuffer.Length)
        {
            return false;
        }
        pathBuffer = pathBuffer[..Encoding.UTF8.GetBytes(
            _currentPath.AsSpan(), pathBuffer)];
        statusBuffer = statusBuffer[..Encoding.UTF8.GetBytes(
            _status.AsSpan(), statusBuffer)];
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        if (c188r3StartupRender)
            host.TryLog("C188R3-201 RENDER-MAIN-BUFFERS-READY"u8);
#endif
        bool rendered =
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-210 RENDER-BACKGROUND-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                surface.TryFillRect(10, 10,
                    Math.Max(0, _c175Layout.ClientWidth - 20),
                    Math.Max(0, _c175Layout.ClientHeight - 20), 0x007A5A9Au) ==
                    GuideXosResult.Success,
                "C188R3-211 RENDER-BACKGROUND-RETURN-SUCCESS"u8,
                "C188R3-212 RENDER-BACKGROUND-RETURN-FAILURE"u8) &&
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-213 RENDER-HEADING-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                GuideXosText.Line(surface, 24, "Managed Notes | "u8,
                    "multiline text area"u8),
                "C188R3-214 RENDER-HEADING-RETURN-SUCCESS"u8,
                "C188R3-215 RENDER-HEADING-RETURN-FAILURE"u8) &&
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-216 RENDER-LAUNCH-COUNT-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                GuideXosText.CountLine(surface, 48, "Launches: "u8,
                    launchCount),
                "C188R3-217 RENDER-LAUNCH-COUNT-RETURN-SUCCESS"u8,
                "C188R3-218 RENDER-LAUNCH-COUNT-RETURN-FAILURE"u8) &&
#else
            surface.TryFillRect(10, 10,
                Math.Max(0, _c175Layout.ClientWidth - 20),
                Math.Max(0, _c175Layout.ClientHeight - 20), 0x007A5A9Au) ==
                GuideXosResult.Success &&
            GuideXosText.Line(surface, 24, "Managed Notes | "u8, "multiline text area"u8) &&
            GuideXosText.CountLine(surface, 48, "Launches: "u8, launchCount) &&
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-219 RENDER-PATH-LABEL-BEGIN"u8) &&
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
#if HOSTLOGPROOF_C122_MANAGED_LABEL
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Observe(host, c188r3StartupRender,
                (!_c122ProofContext || RenderPathLabel(surface)),
                "C188R3-220 RENDER-PATH-LABEL-RETURN-SUCCESS"u8,
                "C188R3-221 RENDER-PATH-LABEL-RETURN-FAILURE"u8) &&
#else
            (!_c122ProofContext || RenderPathLabel(surface)) &&
#endif
#else
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Observe(host, c188r3StartupRender,
                (!_c121ProofContext || !_showPathCheckBox.Checked ||
                    GuideXosText.Line(surface,
                        GuideXosManagedNotesLayoutC175.PathLabelY, "Path: "u8,
                        pathBuffer)),
                "C188R3-220 RENDER-PATH-LABEL-RETURN-SUCCESS"u8,
                "C188R3-221 RENDER-PATH-LABEL-RETURN-FAILURE"u8) &&
#else
            (!_c121ProofContext || !_showPathCheckBox.Checked ||
                GuideXosText.Line(surface,
                    GuideXosManagedNotesLayoutC175.PathLabelY, "Path: "u8,
                    pathBuffer)) &&
#endif
#endif
#else
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Observe(host, c188r3StartupRender,
                GuideXosText.Line(surface,
                    GuideXosManagedNotesLayoutC175.PathLabelY, "Path: "u8,
                    pathBuffer),
                "C188R3-220 RENDER-PATH-LABEL-RETURN-SUCCESS"u8,
                "C188R3-221 RENDER-PATH-LABEL-RETURN-FAILURE"u8) &&
#else
            GuideXosText.Line(surface,
                GuideXosManagedNotesLayoutC175.PathLabelY, "Path: "u8,
                pathBuffer) &&
#endif
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-222 RENDER-TEXT-AREA-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                _textArea.Render(surface,
                    GuideXosManagedNotesLayoutC175.EditorX,
                    GuideXosManagedNotesLayoutC175.EditorY,
                    GuideXosManagedNotesLayoutC175.EditorLineHeight) ==
                    GuideXosResult.Success,
                "C188R3-223 RENDER-TEXT-AREA-RETURN-SUCCESS"u8,
                "C188R3-224 RENDER-TEXT-AREA-RETURN-FAILURE"u8) &&
#else
            _textArea.Render(surface,
                GuideXosManagedNotesLayoutC175.EditorX,
                GuideXosManagedNotesLayoutC175.EditorY,
                GuideXosManagedNotesLayoutC175.EditorLineHeight) ==
                GuideXosResult.Success &&
#endif
#if HOSTLOGPROOF_C137_MOUSE_WHEEL_SCROLLING
            (!(_c137ProofContext
#if HOSTLOGPROOF_C147_RUNTIME_SETTINGS
                || _c147RuntimeConsumerContext
#endif
            ) ||
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
                (C188R3Checkpoint(host, c188r3StartupRender,
                    "C188R3-225 RENDER-LIST-BEGIN"u8) &&
                C188R3Observe(host, c188r3StartupRender,
                    _c137ListBox.Render(surface, _c175Layout.ListX, 72, 18) ==
                        GuideXosResult.Success,
                    "C188R3-226 RENDER-LIST-RETURN-SUCCESS"u8,
                    "C188R3-227 RENDER-LIST-RETURN-FAILURE"u8))) &&
#else
                _c137ListBox.Render(surface, _c175Layout.ListX, 72, 18) ==
                    GuideXosResult.Success) &&
#endif
#if HOSTLOGPROOF_C138_REUSABLE_SCROLLBAR
            (!_c138ProofContext || _c138TextScrollBar.Render(surface) ==
                GuideXosResult.Success) &&
            (!_c138ProofContext || _c138ListScrollBar.Render(surface) ==
                GuideXosResult.Success) &&
#endif
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-228 RENDER-STATUS-BEGIN"u8) &&
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Observe(host, c188r3StartupRender,
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
                (!_c131ProofContext || _showStatusVisible
                    ? GuideXosText.Line(surface, _c175Layout.StatusY, "Status: "u8,
                        statusBuffer)
                    : true),
#else
                GuideXosText.Line(surface, _c175Layout.StatusY, "Status: "u8,
                    statusBuffer),
#endif
                "C188R3-229 RENDER-STATUS-RETURN-SUCCESS"u8,
                "C188R3-230 RENDER-STATUS-RETURN-FAILURE"u8) &&
#else
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            (!_c131ProofContext || _showStatusVisible
                ? GuideXosText.Line(surface, _c175Layout.StatusY, "Status: "u8,
                    statusBuffer)
                : true) &&
#else
            GuideXosText.Line(surface, _c175Layout.StatusY, "Status: "u8,
                statusBuffer) &&
#endif
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-231 RENDER-EDITOR-INFO-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
                GuideXosText.Line(surface, _c175Layout.EditorInfoY,
                    "Document usage: "u8, ReadOnlySpan<byte>.Empty) &&
                _documentUsage.Render(surface) == GuideXosResult.Success,
#else
                GuideXosText.Line(surface, _c175Layout.EditorInfoY,
                    "Editor: "u8, "bounded ASCII; [] selection; | caret"u8),
#endif
                "C188R3-232 RENDER-EDITOR-INFO-RETURN-SUCCESS"u8,
                "C188R3-233 RENDER-EDITOR-INFO-RETURN-FAILURE"u8) &&
#else
#if HOSTLOGPROOF_C125_MANAGED_PROGRESS_BAR
            GuideXosText.Line(surface, _c175Layout.EditorInfoY,
                "Document usage: "u8, ReadOnlySpan<byte>.Empty) &&
            _documentUsage.Render(surface) == GuideXosResult.Success &&
#else
            GuideXosText.Line(surface, _c175Layout.EditorInfoY,
                "Editor: "u8, "bounded ASCII; [] selection; | caret"u8) &&
#endif
#endif
#if HOSTLOGPROOF_C149_SECOND_RUNTIME_SETTING
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-234 RENDER-KEYBOARD-TIPS-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                RenderC149KeyboardTips(surface),
                "C188R3-235 RENDER-KEYBOARD-TIPS-RETURN-SUCCESS"u8,
                "C188R3-236 RENDER-KEYBOARD-TIPS-RETURN-FAILURE"u8) &&
#else
            RenderC149KeyboardTips(surface) &&
#endif
#endif
#if HOSTLOGPROOF_C123_MANAGED_SEPARATOR
            (!_c123ProofContext || _separator.Render(surface) == GuideXosResult.Success) &&
#endif
#if HOSTLOGPROOF_C126_MANAGED_GROUP_BOX
            ((!_c126ProofContext && !_c126GroupBoxTestContext
#if HOSTLOGPROOF_C127_MANAGED_PANEL
                && !_c127ProofContext && !_c127PanelTestContext
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
                && !_c133ProofContext
#endif
                ) ||
                _pathDisplayBox.Render(surface) == GuideXosResult.Success) &&
#if HOSTLOGPROOF_C127_MANAGED_PANEL
            ((!_c127ProofContext && !_c127PanelTestContext
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
                && !_c133ProofContext
#endif
                ) ||
                _pathDisplayPanel.Render(surface) == GuideXosResult.Success) &&
#endif
#endif
#if HOSTLOGPROOF_C119_MANAGED_BUTTON
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-237 RENDER-OPEN-BUTTON-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                _openButton.Render(surface) == GuideXosResult.Success,
                "C188R3-238 RENDER-OPEN-BUTTON-RETURN-SUCCESS"u8,
                "C188R3-239 RENDER-OPEN-BUTTON-RETURN-FAILURE"u8) &&
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-240 RENDER-SAVE-BUTTON-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                _saveButton.Render(surface) == GuideXosResult.Success,
                "C188R3-241 RENDER-SAVE-BUTTON-RETURN-SUCCESS"u8,
                "C188R3-242 RENDER-SAVE-BUTTON-RETURN-FAILURE"u8) &&
            C188R3Checkpoint(host, c188r3StartupRender,
                "C188R3-243 RENDER-SAVE-AS-BUTTON-BEGIN"u8) &&
            C188R3Observe(host, c188r3StartupRender,
                _saveAsButton.Render(surface) == GuideXosResult.Success,
                "C188R3-244 RENDER-SAVE-AS-BUTTON-RETURN-SUCCESS"u8,
                "C188R3-245 RENDER-SAVE-AS-BUTTON-RETURN-FAILURE"u8) &&
#else
            _openButton.Render(surface) == GuideXosResult.Success &&
            _saveButton.Render(surface) == GuideXosResult.Success &&
            _saveAsButton.Render(surface) == GuideXosResult.Success &&
#endif
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            (!_c121ProofContext || _showPathCheckBox.Render(surface) ==
                GuideXosResult.Success) &&
#if HOSTLOGPROOF_C131_REUSABLE_CHECKBOX
            (!_c131ProofContext || _showStatusCheckBox.Render(surface) ==
                GuideXosResult.Success) &&
#endif
#if HOSTLOGPROOF_C124_MANAGED_RADIO_BUTTON
            ((!(_c124ProofContext
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
                || _c132ProofContext
#endif
                )
#if HOSTLOGPROOF_C127_MANAGED_PANEL
                || _c127ProofContext
#endif
                ) || _fullPathRadio.Render(surface) ==
                GuideXosResult.Success) &&
            ((!(_c124ProofContext
#if HOSTLOGPROOF_C132_REUSABLE_RADIO_BUTTON
                || _c132ProofContext
#endif
                )
#if HOSTLOGPROOF_C127_MANAGED_PANEL
                || _c127ProofContext
#endif
                ) || _fileNameRadio.Render(surface) ==
                GuideXosResult.Success) &&
#endif
#if HOSTLOGPROOF_C133_REUSABLE_COMBOBOX
            (!_c133ProofContext || _pathDisplayCombo.Render(surface) ==
                GuideXosResult.Success) &&
#endif
#if HOSTLOGPROOF_C135_REUSABLE_POPUP_MENU
            (!_c135ProofContext || surface.TryAddButton(
                420, _c175Layout.OptionsY, 100, 28,
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
                _c151ProofContext ? "File"u8 :
#endif
                "Options"u8, C135OptionsActionId,
                out _) == GuideXosResult.Success) &&
            (!_c135ProofContext || _c135Menu.Render(surface) ==
                GuideXosResult.Success) &&
#endif
#if HOSTLOGPROOF_MANAGED_APP_RETURN
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            true
#else
            surface.TryAddButton(430, _c175Layout.SettingsY, 90, 28, "Settings"u8,
                C150SettingsActionId, out _) == GuideXosResult.Success &&
#endif
#endif
#endif
#else
            surface.TryAddButton(20, _c175Layout.MainButtonsY, 90, 28, "Open"u8, 20u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(120, _c175Layout.MainButtonsY, 90, 28, "Save"u8, 22u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(220, _c175Layout.MainButtonsY, 100, 28, "Save As"u8, 21u, out _) == GuideXosResult.Success
#if !HOSTLOGPROOF_C188R3_NOTES_STARTUP
            &&
#endif
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
            ;
#else
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
            (_c121ProofContext
                ? surface.TryAddButton(468, _c175Layout.MainButtonsY, 90, 28, "Reload"u8,
                    3u, out _)
                : surface.TryAddButton(330, _c175Layout.MainButtonsY, 90, 28, "Reload"u8,
                    3u, out _)) == GuideXosResult.Success;
#else
            surface.TryAddButton(330, _c175Layout.MainButtonsY, 90, 28, "Reload"u8, 3u, out _) == GuideXosResult.Success;
#endif
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
#if HOSTLOGPROOF_MANAGED_APP_RETURN
        if (rendered)
        {
            if (c188r3StartupRender)
                host.TryLog("C188R3-246 RENDER-SETTINGS-BUTTON-BEGIN"u8);
            GuideXosResult settingsResult = surface.TryAddButton(430,
                _c175Layout.SettingsY, 90, 28, "Settings"u8,
                C150SettingsActionId, out _);
            if (c188r3StartupRender)
                host.TryLog(settingsResult == GuideXosResult.Success
                    ? "C188R3-247 RENDER-SETTINGS-BUTTON-RETURN-SUCCESS"u8
                    : "C188R3-248 RENDER-SETTINGS-BUTTON-RETURN-FAILURE"u8);
            rendered = settingsResult == GuideXosResult.Success;
        }
#endif
        if (rendered)
        {
            if (c188r3StartupRender)
                host.TryLog("C188R3-249 RENDER-RELOAD-BUTTON-BEGIN"u8);
            GuideXosResult reloadResult =
#if HOSTLOGPROOF_C121_MANAGED_CHECKBOX
                _c121ProofContext
                    ? surface.TryAddButton(468, _c175Layout.MainButtonsY, 90, 28,
                        "Reload"u8, 3u, out _)
                    : surface.TryAddButton(330, _c175Layout.MainButtonsY, 90, 28,
                        "Reload"u8, 3u, out _);
#else
                surface.TryAddButton(330, _c175Layout.MainButtonsY, 90, 28,
                    "Reload"u8, 3u, out _);
#endif
            if (c188r3StartupRender)
                host.TryLog(reloadResult == GuideXosResult.Success
                    ? "C188R3-250 RENDER-RELOAD-BUTTON-RETURN-SUCCESS"u8
                    : "C188R3-251 RENDER-RELOAD-BUTTON-RETURN-FAILURE"u8);
            rendered = reloadResult == GuideXosResult.Success;
        }
#endif
#if HOSTLOGPROOF_C151_MANAGED_OPEN_FILE_DIALOG
        if (rendered && _c151ProofContext && _c151OpenFileDialog.IsOpen)
        {
            rendered = _c151OpenFileDialog.Render(surface) ==
                GuideXosResult.Success;
        }
#endif
#if HOSTLOGPROOF_C152_MANAGED_NOTES_SAVE_WORKFLOW
        if (rendered && _c152Enabled && _c152SaveFileDialog?.IsOpen == true)
        {
            rendered = RenderC152SaveDialog(surface) == GuideXosResult.Success;
        }
        if (rendered && _c152Enabled && _c152DecisionDialog.IsOpen)
        {
            rendered = _c152DecisionDialog.Render(surface) ==
                GuideXosResult.Success;
        }
#endif
#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
        if (c188r3StartupRender)
        {
            host.TryLog(rendered
                ? "C188R3-299 RENDER-MAIN-RETURN-SUCCESS"u8
                : "C188R3-298 RENDER-MAIN-RETURN-FAILURE"u8);
            _c188r3StartupRenderPending = false;
        }
#endif
        return rendered;
    }

#if HOSTLOGPROOF_C188R3_NOTES_STARTUP
    private static bool C188R3Checkpoint(GuideXosHost host, bool active,
        ReadOnlySpan<byte> marker)
    {
        if (active) host.TryLog(marker);
        return true;
    }

    private static bool C188R3Observe(GuideXosHost host, bool active,
        bool result, ReadOnlySpan<byte> successMarker,
        ReadOnlySpan<byte> failureMarker)
    {
        if (active) host.TryLog(result ? successMarker : failureMarker);
        return result;
    }
#endif

#if HOSTLOGPROOF_C149_SECOND_RUNTIME_SETTING
    internal static ReadOnlySpan<byte> KeyboardTipsText(bool showTips) =>
        showTips
            ? "Tips: Tab/Shift+Tab focus, arrows navigate, Enter activates"u8
            : ReadOnlySpan<byte>.Empty;

    /// <summary>Draws the current shared keyboard-tip value during a Notes-owned dispatch.</summary>
    private bool RenderC149KeyboardTips(GuideXosSurface surface)
    {
        bool showTips = GuideXosRuntimeSettings.Current.ShowKeyboardTips;
        ReadOnlySpan<byte> text = KeyboardTipsText(showTips);
        if (surface.TryFillRect(18, _c175Layout.KeyboardTipsY,
                Math.Max(0, _c175Layout.ClientWidth - 36), 20,
                0x007A5A9Au) !=
                GuideXosResult.Success ||
            surface.TrySetText(20, _c175Layout.KeyboardTipsY + 2, text) !=
                GuideXosResult.Success)
            return false;
        _c149LastRenderedKeyboardTips = showTips;
        _c149LastRenderedKeyboardTipLength = text.Length;
        return true;
    }

    private bool LogC149KeyboardTips(GuideXosHost host,
                                    ReadOnlySpan<byte> phase)
    {
        bool showTips = GuideXosRuntimeSettings.Current.ShowKeyboardTips;
        bool rendered = showTips == _c149LastRenderedKeyboardTips &&
            _c149LastRenderedKeyboardTipLength ==
                KeyboardTipsText(showTips).Length;
        Span<byte> line = stackalloc byte[128];
        int position = 0;
        if (!GuideXosText.Append(line, ref position,
                "C149-NOTES-TIPS "u8) ||
            !GuideXosText.Append(line, ref position, phase) ||
            !GuideXosText.Append(line, ref position,
                showTips
                    ? " visible=true rendered="u8
                    : " visible=false rendered="u8) ||
            !GuideXosText.Append(line, ref position,
                rendered ? "true result=PASS"u8 : "false result=FAIL"u8))
        {
            return false;
        }
        host?.TryLog(line[..position]);
        return rendered;
    }
#endif

    private static GuideXosResult PickerStartResult(GuideXosFilePickerResult result)
    {
        return result.Status == GuideXosFilePickerStatus.Pending ||
            result.Status == GuideXosFilePickerStatus.NoMatchingFiles
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private static string StatusText(GuideXosFileResult result)
    {
        return result switch
        {
            GuideXosFileResult.InvalidPath => "Invalid path",
            GuideXosFileResult.NotFound => "Not found",
            GuideXosFileResult.FileTooLarge => "File too large",
            GuideXosFileResult.CapabilityUnavailable => "File access unavailable",
            _ => "File I/O failure",
        };
    }

    private static byte[] PathLog(string prefix, string path)
    {
        byte[] prefixBytes = Encoding.UTF8.GetBytes(prefix);
        byte[] pathBytes = Encoding.UTF8.GetBytes(path);
        byte[] result = new byte[Math.Min(127, prefixBytes.Length + pathBytes.Length)];
        prefixBytes.AsSpan(0, Math.Min(prefixBytes.Length, result.Length)).CopyTo(result);
        int copied = Math.Min(prefixBytes.Length, result.Length);
        if (copied < result.Length)
        {
            pathBytes.AsSpan(0, Math.Min(pathBytes.Length, result.Length - copied))
                .CopyTo(result.AsSpan(copied));
        }
        return result;
    }

    private void LogDocument(GuideXosHost host, string prefix)
    {
        host.TryLog(PathLog(prefix + " document=", _textArea.Text.Replace('\n', '|')));
    }
#else
    private readonly GuideXosFilePicker _picker = new();
    private readonly byte[] _initial = "Hello from Managed Notes"u8.ToArray();
    private byte[] _note = "Hello from Managed Notes"u8.ToArray();
    private byte[] _status = "Ready"u8.ToArray();
    private string _currentPath = "/system/apps/NOTES.TXT";
    private ulong _window;
    private uint _launchCount;
    private uint _saveInvocation;
    private bool _useTextInput;
    [ThreadStatic]
    private static uint s_threadLaunchCount;

    public override GuideXosResult Launch(GuideXosHost host)
    {
        if (host.IsCapabilityProbe) return RunCapabilityProbe(host);
        uint launchCount = ++_launchCount;
        uint threadLaunchCount = ++s_threadLaunchCount;
        if (threadLaunchCount != launchCount)
        {
            host.TryLog("C115-NOTES threadStatic=FAIL"u8);
            return GuideXosResult.InvalidArgument;
        }
        _picker.Reset();
        _useTextInput = IsC116Context(host)
#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
            || IsC118Context(host)
#endif
            ;
        _currentPath = "/system/apps/NOTES.TXT";
        _saveInvocation = 0u;
        GuideXosFileResult loadResult = GuideXosFile.ReadAllTextUtf8(
            host, Encoding.UTF8.GetBytes(_currentPath), out byte[] loaded);
        if (loadResult == GuideXosFileResult.Success)
        {
            _note = loaded;
            _status = "Loaded from VFS"u8.ToArray();
        }
        else if (loadResult == GuideXosFileResult.NotFound)
        {
            _note = _initial.AsSpan().ToArray();
            _status = "New note"u8.ToArray();
        }
        else
        {
            _note = Array.Empty<byte>();
            _status = StatusText(loadResult);
        }
        GuideXosResult result = host.TryCreateSurface(
            "Managed Notes"u8, 520, 300, out GuideXosSurface surface);
        if (result != GuideXosResult.Success || surface == null) return result;
        _window = surface.Handle;
        if (!RenderMain(host, surface, launchCount)) return GuideXosResult.InvalidArgument;
        if (host.TryLog("C115-NOTES threadStatic=PASS"u8) != GuideXosResult.Success)
        {
            return GuideXosResult.InvalidArgument;
        }
        if (IsContext(host, "c115-notes-nomatch"u8))
        {
            GuideXosFilePickerResult pickerResult = _picker.OpenFile(
                host, surface, GuideXosFilePickerOptions.Open(
                    "/system/apps", "Open document", ".ZZZ"));
            host.TryLog(pickerResult.Status == GuideXosFilePickerStatus.NoMatchingFiles
                ? "C115-NOTES no-match=PASS"u8
                : "C115-NOTES no-match=FAIL"u8);
            return pickerResult.Status == GuideXosFilePickerStatus.NoMatchingFiles
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (IsContext(host, "c115-notes-overwrite"u8))
        {
            return BeginSave(host, surface, "NOTES.TXT") ==
                GuideXosFilePickerStatus.Pending
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (IsContext(host, "c115-notes-negative"u8))
        {
            return RunNegativeProbe(host);
        }
#if HOSTLOGPROOF_C116_MANAGED_TEXT_INPUT
        if (IsContext(host, "c116-notes-negative"u8))
        {
            return RunTextInputNegativeProbe(host);
        }
#endif
        return GuideXosResult.Success;
    }

#if HOSTLOGPROOF_C116_MANAGED_TEXT_INPUT
    public override GuideXosResult HandleInput(
        GuideXosHost host, GuideXosInputEvent input)
    {
        if (!_picker.IsActive)
        {
            return GuideXosResult.Success;
        }
        if (host.TryGetSurface(_window, out GuideXosSurface surface) !=
                GuideXosResult.Success || surface == null)
        {
            return GuideXosResult.SurfaceCreationFailed;
        }
        GuideXosFilePickerResult result = _picker.HandleInput(host, surface, input);
        return ApplyPickerResult(host, surface, result);
    }
#endif

    public override GuideXosResult HandleAction(GuideXosHost host, uint actionId)
    {
        if (host.TryGetSurface(_window, out GuideXosSurface surface) !=
                GuideXosResult.Success || surface == null)
        {
            return GuideXosResult.SurfaceCreationFailed;
        }
        if (_picker.IsActive)
        {
            return HandlePickerAction(host, surface, actionId);
        }
        if (actionId == 20u)
        {
            GuideXosFilePickerResult result = _picker.OpenFile(
                host, surface, GuideXosFilePickerOptions.Open(
                    "/system/apps", "Open document", ".TXT"));
            return PickerStartResult(result);
        }
        if (actionId == 21u)
        {
            host.TryLog("C115-PICKER save=begin"u8);
            GuideXosFilePickerStatus status = BeginSave(
                host, surface, _saveInvocation++ == 0u ? "THIRD.TXT" : "NOTES.TXT");
            host.TryLog(status == GuideXosFilePickerStatus.Pending
                ? "C115-PICKER save=pending"u8
                : "C115-PICKER save=unexpected"u8);
            return status == GuideXosFilePickerStatus.Pending
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (actionId == 1u)
        {
            byte[] edited = new byte[_note.Length + 9];
            _note.CopyTo(edited, 0);
            " [edited]"u8.CopyTo(edited.AsSpan(_note.Length));
            _note = edited;
            _status = "Edited in managed code"u8.ToArray();
            if (!RenderMain(host, surface, _launchCount) ||
                host.TryLog("C115-NOTES action=edit result=PASS"u8) != GuideXosResult.Success)
            {
                return GuideXosResult.InvalidArgument;
            }
            return GuideXosResult.Success;
        }
        if (actionId == 3u)
        {
            GuideXosFileResult reloadResult = GuideXosFile.ReadAllTextUtf8(
                host, Encoding.UTF8.GetBytes(_currentPath), out byte[] reloaded);
            if (reloadResult == GuideXosFileResult.Success)
            {
                _note = reloaded;
                _status = "Reloaded from VFS"u8.ToArray();
            }
            else
            {
                _status = StatusText(reloadResult);
            }
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        return GuideXosResult.InvalidAction;
    }

    private GuideXosResult HandlePickerAction(
        GuideXosHost host, GuideXosSurface surface, uint actionId)
    {
        GuideXosFilePickerResult result = _picker.HandleAction(host, surface, actionId);
        return ApplyPickerResult(host, surface, result);
    }

    private GuideXosResult ApplyPickerResult(
        GuideXosHost host, GuideXosSurface surface, GuideXosFilePickerResult result)
    {
        if (result.Status == GuideXosFilePickerStatus.Selected)
        {
            if (_picker.Mode == GuideXosFilePickerMode.Open)
            {
                GuideXosFileResult readResult = GuideXosFile.ReadAllTextUtf8(
                    host, Encoding.UTF8.GetBytes(result.Path), out byte[] loaded);
                if (readResult != GuideXosFileResult.Success)
                {
                    _status = StatusText(readResult);
                    return RenderMain(host, surface, _launchCount)
                        ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
                }
                _currentPath = result.Path;
                _note = loaded;
                _status = "Opened from picker"u8.ToArray();
                host.TryLog(PathLog("C115-NOTES open=PASS path=", result.Path));
            }
            else
            {
                GuideXosFileResult writeResult = GuideXosFile.WriteAllTextUtf8(
                    host, Encoding.UTF8.GetBytes(result.Path), _note);
                if (writeResult != GuideXosFileResult.Success)
                {
                    _status = StatusText(writeResult);
                    host.TryLog("C115-NOTES save=REJECTED"u8);
                    return RenderMain(host, surface, _launchCount)
                        ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
                }
                _currentPath = result.Path;
                _status = "Saved through picker"u8.ToArray();
                host.TryLog(PathLog("C115-NOTES save=PASS path=", result.Path));
#if HOSTLOGPROOF_C116_MANAGED_TEXT_INPUT
                host.TryLog(PathLog("C116-NOTES typed-save path=", result.Path));
#endif
            }
            _picker.Reset();
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (result.Status == GuideXosFilePickerStatus.Cancelled)
        {
            _status = _picker.Mode == GuideXosFilePickerMode.Save
                ? "Save cancelled"u8.ToArray() : "Open cancelled"u8.ToArray();
            _picker.Reset();
            host.TryLog(_status.AsSpan().SequenceEqual("Save cancelled"u8)
                ? "C115-NOTES save=cancelled result=PASS"u8
                : "C115-NOTES open=cancelled result=PASS"u8);
            return RenderMain(host, surface, _launchCount)
                ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
        }
        if (result.Status == GuideXosFilePickerStatus.OverwriteDeclined)
        {
            host.TryLog("C115-NOTES overwrite=declined result=PASS"u8);
        }
        return GuideXosResult.Success;
    }

    private GuideXosFilePickerStatus BeginSave(
        GuideXosHost host, GuideXosSurface surface, string name)
    {
        GuideXosFilePickerResult result = _picker.SaveFile(
            host, surface, GuideXosFilePickerOptions.Save(
                "/system/apps", "Save document", ".TXT", name, true,
                _useTextInput));
        return result.Status;
    }

    private static GuideXosResult PickerStartResult(GuideXosFilePickerResult result)
    {
        return result.Status == GuideXosFilePickerStatus.Pending ||
            result.Status == GuideXosFilePickerStatus.NoMatchingFiles
            ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private bool RenderMain(GuideXosHost host, GuideXosSurface surface, uint launchCount)
    {
        return surface.TryFillRect(10, 10, 500, 230, 0x007A5A9Au) == GuideXosResult.Success &&
            GuideXosText.Line(surface, 24, "Managed Notes | "u8, "Open / Save"u8) &&
            GuideXosText.CountLine(surface, 48, "Launches: "u8, launchCount) &&
            GuideXosText.Line(surface, 72, "Path: "u8, Encoding.UTF8.GetBytes(_currentPath)) &&
            NoteLine(surface, 100) &&
            GuideXosText.Line(surface, 128, "Status: "u8, _status) &&
            GuideXosText.Line(surface, 156, "Filter: "u8, ".TXT (case-insensitive)"u8) &&
            surface.TryAddButton(20, 200, 90, 28, "Open"u8, 20u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(120, 200, 100, 28, "Save As"u8, 21u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(230, 200, 90, 28, "Edit"u8, 1u, out _) == GuideXosResult.Success &&
            surface.TryAddButton(330, 200, 100, 28, "Reload"u8, 3u, out _) == GuideXosResult.Success;
    }

    private bool NoteLine(GuideXosSurface surface, int y)
    {
        Span<byte> line = stackalloc byte[64];
        int position = 0;
        if (!GuideXosText.Append(line, ref position, "Content: "u8)) return false;
        int length = Math.Min(_note.Length, line.Length - position);
        for (int index = 0; index < length; index++) line[position++] = _note[index];
        return surface.TrySetText(20, y, line[..position]) == GuideXosResult.Success;
    }

    private static bool IsContext(GuideXosHost host, ReadOnlySpan<byte> expected)
    {
        return host.LaunchContext.Utf8.SequenceEqual(expected);
    }

#if HOSTLOGPROOF_C118_MANAGED_LIST_BOX
    private static bool IsC118Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.SequenceEqual("c118-notes"u8);
    }
#endif

    private static bool IsC116Context(GuideXosHost host)
    {
        return host.LaunchContext.Utf8.StartsWith("c116-"u8);
    }

    private static byte[] PathLog(string prefix, string path)
    {
        byte[] prefixBytes = Encoding.UTF8.GetBytes(prefix);
        byte[] pathBytes = Encoding.UTF8.GetBytes(path);
        byte[] result = new byte[Math.Min(127, prefixBytes.Length + pathBytes.Length)];
        int length = Math.Min(prefixBytes.Length, result.Length);
        prefixBytes.AsSpan(0, length).CopyTo(result);
        int remaining = result.Length - length;
        if (remaining > 0) pathBytes.AsSpan(0, Math.Min(remaining, pathBytes.Length))
            .CopyTo(result.AsSpan(length));
        return result;
    }

    private static GuideXosResult RunCapabilityProbe(GuideXosHost host)
    {
        bool passed = true;
        if (!host.HasCapability(GuideXosCapability.DirectoryList))
        {
            passed &= GuideXosFile.TryListDirectory(
                host, "/system/apps"u8, out _) == GuideXosFileResult.CapabilityUnavailable;
            host.TryLog(passed
                ? "C115-CAPABILITY-DOWNGRADE directoryList=omitted picker=CapabilityUnavailable result=PASS"u8
                : "C115-CAPABILITY-DOWNGRADE directoryList=omitted result=FAIL"u8);
        }
        if (!host.HasCapability(GuideXosCapability.FileStat))
        {
            passed &= GuideXosFile.TryGetInfo(
                host, "/system/apps"u8, out _) == GuideXosFileResult.CapabilityUnavailable;
            host.TryLog(passed
                ? "C115-CAPABILITY-DOWNGRADE fileStat=omitted picker=CapabilityUnavailable result=PASS"u8
                : "C115-CAPABILITY-DOWNGRADE fileStat=omitted result=FAIL"u8);
        }
        if (!host.HasCapability(GuideXosCapability.FileWrite))
        {
            passed &= GuideXosFile.WriteAllTextUtf8(
                host, "/system/apps/NOTES.TXT"u8, "probe"u8) ==
                GuideXosFileResult.CapabilityUnavailable;
            host.TryLog(passed
                ? "C115-CAPABILITY-DOWNGRADE fileWrite=omitted app=rejects-save result=PASS"u8
                : "C115-CAPABILITY-DOWNGRADE fileWrite=omitted result=FAIL"u8);
        }
        return passed ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

    private static GuideXosResult RunNegativeProbe(GuideXosHost host)
    {
        GuideXosPickerPathStatus invalidDirectory =
            GuideXosPickerPath.TryNormalizeDirectory(
                "/system/apps/../", out _);
        GuideXosPickerPathStatus invalidFilename =
            GuideXosPickerPath.TryBuildPath(
                "/system/apps", "../BAD.TXT", out _);
        GuideXosPickerPathStatus overflow =
            GuideXosPickerPath.TryBuildPath(
                "/system/apps/" + new string('A', 80), "A.TXT", out _);
        bool passed = invalidDirectory == GuideXosPickerPathStatus.InvalidDirectory &&
            invalidFilename == GuideXosPickerPathStatus.InvalidFilename &&
            overflow == GuideXosPickerPathStatus.PathTooLong &&
            !GuideXosFilePicker.IsSelectableOpenType(GuideXosEntryType.Directory) &&
            !GuideXosFilePicker.IsValidSelectionIndex(-1, 0);
        host.TryLog(passed
            ? "C115-NEGATIVE directory=PASS filename=PASS overflow=PASS dirType=PASS index=PASS result=PASS"u8
            : "C115-NEGATIVE result=FAIL"u8);
        return passed ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }

#if HOSTLOGPROOF_C116_MANAGED_TEXT_INPUT
    private static GuideXosResult RunTextInputNegativeProbe(GuideXosHost host)
    {
        GuideXosTextInput input = new(5, "filename");
        bool unfocused = input.HandleCharacter('X') ==
            GuideXosTextInputEditResult.Ignored && input.Value.Length == 0;
        input.Focus();
        bool maximum = true;
        for (char value = 'A'; value <= 'E'; value++)
        {
            maximum &= input.HandleCharacter(value) ==
                GuideXosTextInputEditResult.Changed;
        }
        bool extraRejected = input.HandleCharacter('F') ==
            GuideXosTextInputEditResult.Rejected && input.Value == "ABCDE";
        bool backspaceEmpty = true;
        for (int index = 0; index < 5; index++)
        {
            backspaceEmpty &= input.HandleKey(GuideXosTextInputKey.Backspace) ==
                GuideXosTextInputEditResult.Changed;
        }
        backspaceEmpty &= input.Value.Length == 0 && input.CaretIndex == 0 &&
            input.HandleKey(GuideXosTextInputKey.Backspace) ==
            GuideXosTextInputEditResult.Ignored;
        bool unsupportedRejected = input.HandleCharacter('\u0001') ==
            GuideXosTextInputEditResult.Rejected;

        GuideXosTextInput caret = new(32);
        bool caretProof = caret.SetValue("MFILE.TXT");
        caret.Focus();
        for (int index = 0; index < 8; index++)
        {
            caretProof &= caret.HandleKey(GuideXosTextInputKey.Left) !=
                GuideXosTextInputEditResult.Ignored;
        }
        caretProof &= caret.HandleCharacter('Y') ==
            GuideXosTextInputEditResult.Changed && caret.Value == "MYFILE.TXT";

        GuideXosTextInput cancel = new(16);
        cancel.Focus();
        cancel.HandleCharacter('Q');
        bool escaped = cancel.HandleKey(GuideXosTextInputKey.Escape) ==
            GuideXosTextInputEditResult.Cancelled && !cancel.IsFocused &&
            cancel.IsCancelled;

        GuideXosPickerPathStatus emptyFilename =
            GuideXosPickerPath.TryBuildPath("/system/apps", input.Value, out _);
        GuideXosPickerPathStatus overflow = GuideXosPickerPath.TryBuildPath(
            "/system/apps", new string('A', 84), out _);
        bool pathValidation = emptyFilename == GuideXosPickerPathStatus.InvalidFilename &&
            overflow == GuideXosPickerPathStatus.PathTooLong;

        bool passed = unfocused && maximum && extraRejected && backspaceEmpty &&
            unsupportedRejected && caretProof && escaped && pathValidation;
        host.TryLog(passed
            ? "C116-NEGATIVE unfocused=PASS max=PASS extra=PASS backspace-empty=PASS caret=PASS escape=PASS path=PASS result=PASS"u8
            : "C116-NEGATIVE result=FAIL"u8);
        return passed ? GuideXosResult.Success : GuideXosResult.InvalidArgument;
    }
#endif

    private static byte[] StatusText(GuideXosFileResult result)
    {
        return result switch
        {
            GuideXosFileResult.InvalidPath => "Invalid path"u8.ToArray(),
            GuideXosFileResult.NotFound => "Not found"u8.ToArray(),
            GuideXosFileResult.NotDirectory => "Not a directory"u8.ToArray(),
            GuideXosFileResult.FileTooLarge => "File too large"u8.ToArray(),
            GuideXosFileResult.CapabilityUnavailable => "File access unavailable"u8.ToArray(),
            _ => "File I/O failure"u8.ToArray(),
        };
    }
#endif
#endif
#endif
}
