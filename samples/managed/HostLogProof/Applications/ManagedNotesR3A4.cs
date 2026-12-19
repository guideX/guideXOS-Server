#if HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE
using System;

namespace HostLogProof.Applications;

// RECOVERY3-R3A4: guest-observable evidence that the ordinary production
// Notes editor processed keyboard input. It runs after the real C120 control
// host has routed the event, reads only editor state, and writes one bounded
// line per keyboard event through the existing host log. It is allocation-free:
// the line and the UTF-8 copy of the document live on the stack, and
// TryCopyUtf8To writes into that span without creating a string. It never
// changes Notes state or the routing result.
public sealed partial class ManagedNotes
{
    private const int R3A4InputEvidenceLimit = 32;
    private const int R3A4InputEvidenceTextBytes = 48;
    private int _r3a4InputEvidenceCount;

    private void LogR3A4NotesInput(
        GuideXosHost host,
        GuideXosInputEvent input,
        GuideXosControlHostResult routeResult)
    {
        // RECOVERY3-R3A5: the bounded caret-relative document line
        // (ManagedNotesR3A5.cs); this R3A4 line is kept unchanged.
        LogR3A5NotesDocument(host, input, routeResult);
        if (input.Kind is not (GuideXosInputKind.KeyChar or GuideXosInputKind.KeyDown) ||
            _r3a4InputEvidenceCount >= R3A4InputEvidenceLimit)
        {
            return;
        }
        _r3a4InputEvidenceCount++;

        Span<byte> line = stackalloc byte[224];
        int position = 0;
        GuideXosText.Append(line, ref position, "R3A4-NOTES-INPUT seq="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_r3a4InputEvidenceCount);
        GuideXosText.Append(line, ref position,
            input.Kind == GuideXosInputKind.KeyChar ? " kind=key-char value="u8 : " kind=key-down value="u8);
        GuideXosText.AppendUnsigned(line, ref position,
            input.Kind == GuideXosInputKind.KeyChar ? input.Character : input.KeyCode);
        GuideXosText.Append(line, ref position, " route="u8);
        GuideXosText.Append(line, ref position, routeResult switch
        {
            GuideXosControlHostResult.Changed => "changed"u8,
            GuideXosControlHostResult.Moved => "moved"u8,
            GuideXosControlHostResult.Ignored => "ignored"u8,
            GuideXosControlHostResult.Rejected => "rejected"u8,
            GuideXosControlHostResult.Traversed => "traversed"u8,
            GuideXosControlHostResult.Focused => "focused"u8,
            _ => "other"u8,
        });
        GuideXosText.Append(line, ref position,
            _mainControlHost.ActiveControlId == C120DocumentControlId
                ? " active=document"u8
                : _mainControlHost.ActiveControlId == 0 ? " active=none"u8 : " active=control"u8);
        GuideXosText.Append(line, ref position, " focused="u8);
        GuideXosText.AppendUnsigned(line, ref position, _textArea.IsFocused ? 1u : 0u);
        GuideXosText.Append(line, ref position, " len="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)Math.Max(0, _textArea.Length));
        GuideXosText.Append(line, ref position, " caret="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)Math.Max(0, _textArea.CaretIndex));

        // The editor holds at most MaximumCharacters UTF-16 units (256 for
        // Notes); three UTF-8 bytes each bound the copy.
        Span<byte> text = stackalloc byte[
            Math.Min(_textArea.MaximumCharacters, GuideXosTextArea.MaximumSupportedCharacters) * 3];
        if (_textArea.TryCopyUtf8To(text, out int written))
        {
            int shown = Math.Min(written, R3A4InputEvidenceTextBytes);
            GuideXosText.Append(line, ref position, " text=["u8);
            for (int index = 0; index < shown && position < line.Length - 2; index++)
            {
                byte value = text[index];
                line[position++] = value >= 0x20 && value < 0x7F && value != (byte)']'
                    ? value : (byte)'.';
            }
            GuideXosText.Append(line, ref position,
                written > shown ? "]+"u8 : "]"u8);
        }
        else
        {
            GuideXosText.Append(line, ref position, " text=unavailable"u8);
        }
        host.TryLog(line[..position]);
    }
}
#endif
