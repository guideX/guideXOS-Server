using System.Text;
using HostLogProof;

// RECOVERY3-R3A4. Notes routes keyboard input through its C120 control host
// to the document TextArea (ManagedNotes.HandleC120Input). This host drives
// the same two production classes, with Notes' editor limits, to show:
//   1. before the document control is focused, a character is ignored
//      (so the guest run must focus the editor first, as a click does);
//   2. once focused, characters change the document exactly;
//   3. how many managed bytes routing one character allocates. On the
//      never-collected 64 KiB arena that cost is permanent; rendering is
//      not included here and is measured only by guest telemetry.
const int DocumentControlId = 7;
int cases = 0, failures = 0;
void Check(string name, bool condition)
{
    cases++;
    if (!condition) { failures++; Console.WriteLine($"R3A4-NOTES-INPUT-HOSTED FAIL {name}"); }
}

string Text(GuideXosTextArea area)
{
    Span<byte> buffer = stackalloc byte[GuideXosTextArea.MaximumSupportedCharacters * 3];
    return area.TryCopyUtf8To(buffer, out int written) ? Encoding.UTF8.GetString(buffer[..written]) : "<unavailable>";
}

var host = new GuideXosControlHost(10);
var editor = new GuideXosTextArea(256, 32, 4, 32);
Check("register-document", host.TryRegisterTextArea(DocumentControlId, editor) == GuideXosControlHostResult.Registered);
Check("unfocused-active-none", host.ActiveControlId == 0 && !editor.IsFocused);
Check("unfocused-char-ignored", host.HandleCharacter('q') == GuideXosControlHostResult.Ignored && editor.Length == 0);
Check("focus-document", host.TryFocus(DocumentControlId) == GuideXosControlHostResult.Focused &&
    host.ActiveControlId == DocumentControlId && editor.IsFocused);

// Warm the path once so the measured keystrokes are steady-state.
Check("warm-char-changed", host.HandleCharacter('w') == GuideXosControlHostResult.Changed);
Check("warm-backspace", host.HandleKey(GuideXosTextInputKey.Backspace) == GuideXosControlHostResult.Changed && editor.Length == 0);

const string Typed = "gx r3a4";
long maxPerChar = 0, total = 0;
foreach (char c in Typed)
{
    long before = GC.GetAllocatedBytesForCurrentThread();
    GuideXosControlHostResult result = host.HandleCharacter(c);
    long bytes = GC.GetAllocatedBytesForCurrentThread() - before;
    total += bytes;
    maxPerChar = Math.Max(maxPerChar, bytes);
    Check($"char-{(int)c}-changed", result == GuideXosControlHostResult.Changed);
}
Check("document-text-exact", Text(editor) == Typed && editor.Length == Typed.Length && editor.CaretIndex == Typed.Length);
Check("active-still-document", host.ActiveControlId == DocumentControlId);

// The evidence marker reads the document with TryCopyUtf8To into a stack
// buffer; confirm that read allocates nothing.
Span<byte> probe = stackalloc byte[256 * 3];
long readBefore = GC.GetAllocatedBytesForCurrentThread();
bool copied = editor.TryCopyUtf8To(probe, out int probeWritten);
long readBytes = GC.GetAllocatedBytesForCurrentThread() - readBefore;
Check("evidence-read-allocation-free", copied && probeWritten == Typed.Length && readBytes == 0);

Console.WriteLine($"R3A4-NOTES-INPUT-HOSTED typed={Typed.Length} totalRouteBytes={total} maxRouteBytesPerChar={maxPerChar} evidenceReadBytes={readBytes} text=[{Text(editor)}] cases={cases} failures={failures} result={(failures == 0 ? "PASS" : "FAIL")}");
return failures == 0 ? 0 : 1;
