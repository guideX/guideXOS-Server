#if HOSTLOGPROOF_R3A4_NOTES_INPUT_EVIDENCE
using System;

namespace HostLogProof.Applications;

// RECOVERY3-R3A5: compact, caret-relative evidence that the ordinary
// production Notes document changed. It replaces the R3A4 line as the guest
// acceptance evidence. The R3A4 line prints the first 48 bytes of the whole
// document; Notes opens on a multi-line fixture, so that line is longer than
// GuideXosHost.TryLog's 127-byte bound and the host rejects it. This line is
// at most 127 bytes and shows the UTF-8 bytes immediately before the caret,
// where typed characters land, so a guest log can prove the exact inserted
// text even when the click places the caret inside the fixture text.
//
// It is called from the R3A4 hook (after the real C120 HandleInput), reads
// only editor state, writes through the existing host log, never changes
// Notes state or routing, and is allocation-free: the line and the UTF-8 copy
// of the document live on the stack.
//
// R3A5-NOTES-DOC n=N k=c|d v=N r=ROUTE a=doc|none|ctl f=0|1 len=N caret=N pre=[BYTES]
public sealed partial class ManagedNotes
{
    private const int R3A5DocumentEvidenceLimit = 48;
    private const int R3A5DocumentEvidencePreBytes = 32;
    private const int R3A5DocumentEvidenceLineBytes = 127;
    private int _r3a5DocumentEvidenceCount;

    private void LogR3A5NotesDocument(
        GuideXosHost host,
        GuideXosInputEvent input,
        GuideXosControlHostResult routeResult)
    {
        if (input.Kind is not (GuideXosInputKind.KeyChar or GuideXosInputKind.KeyDown) ||
            _r3a5DocumentEvidenceCount >= R3A5DocumentEvidenceLimit)
        {
            return;
        }
        _r3a5DocumentEvidenceCount++;

        Span<byte> line = stackalloc byte[R3A5DocumentEvidenceLineBytes];
        int position = 0;
        GuideXosText.Append(line, ref position, "R3A5-NOTES-DOC n="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)_r3a5DocumentEvidenceCount);
        GuideXosText.Append(line, ref position,
            input.Kind == GuideXosInputKind.KeyChar ? " k=c v="u8 : " k=d v="u8);
        GuideXosText.AppendUnsigned(line, ref position,
            input.Kind == GuideXosInputKind.KeyChar ? input.Character : input.KeyCode);
        GuideXosText.Append(line, ref position, routeResult switch
        {
            GuideXosControlHostResult.Changed => " r=changed"u8,
            GuideXosControlHostResult.Moved => " r=moved"u8,
            GuideXosControlHostResult.Ignored => " r=ignored"u8,
            GuideXosControlHostResult.Rejected => " r=rejected"u8,
            GuideXosControlHostResult.Traversed => " r=traversed"u8,
            GuideXosControlHostResult.Focused => " r=focused"u8,
            _ => " r=other"u8,
        });
        GuideXosText.Append(line, ref position,
            _mainControlHost.ActiveControlId == C120DocumentControlId
                ? " a=doc"u8
                : _mainControlHost.ActiveControlId == 0 ? " a=none"u8 : " a=ctl"u8);
        GuideXosText.Append(line, ref position, _textArea.IsFocused ? " f=1"u8 : " f=0"u8);
        GuideXosText.Append(line, ref position, " len="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)Math.Max(0, _textArea.Length));
        int caret = Math.Max(0, _textArea.CaretIndex);
        GuideXosText.Append(line, ref position, " caret="u8);
        GuideXosText.AppendUnsigned(line, ref position, (uint)caret);

        Span<byte> text = stackalloc byte[
            Math.Min(_textArea.MaximumCharacters, GuideXosTextArea.MaximumSupportedCharacters) * 3];
        if (_textArea.TryCopyUtf8To(text, out int written))
        {
            // Map the caret (UTF-16 units) to a UTF-8 byte offset.
            int caretByte = 0;
            int units = 0;
            while (caretByte < written && units < caret)
            {
                byte lead = text[caretByte];
                int width = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
                units += width == 4 ? 2 : 1;
                caretByte = Math.Min(written, caretByte + width);
            }
            // Room left on the line for " pre=[" + bytes + "]".
            int room = R3A5DocumentEvidenceLineBytes - position - 7;
            int shown = Math.Max(0, Math.Min(Math.Min(caretByte, R3A5DocumentEvidencePreBytes), room));
            GuideXosText.Append(line, ref position, " pre=["u8);
            for (int index = caretByte - shown; index < caretByte; index++)
            {
                byte value = text[index];
                line[position++] = value >= 0x20 && value < 0x7F && value != (byte)']'
                    ? value : (byte)'.';
            }
            GuideXosText.Append(line, ref position, "]"u8);
        }
        else
        {
            GuideXosText.Append(line, ref position, " pre=unavailable"u8);
        }
        host.TryLog(line[..position]);
    }
}
#endif
