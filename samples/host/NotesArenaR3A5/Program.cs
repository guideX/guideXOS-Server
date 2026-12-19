using System.Runtime;
using System.Runtime.InteropServices;
using System.Text;
using HostLogProof;

// RECOVERY3-R3A5 hosted arena accounting. See NotesArenaR3A5.csproj.
unsafe
{
    bool verbose = args.Contains("--verbose");
    int cases = 0, failures = 0;
    void Check(string name, bool condition)
    {
        cases++;
        if (!condition) { failures++; Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED FAIL {name}"); }
    }

    NativeHostCallTable* table = (NativeHostCallTable*)NativeMemory.AllocZeroed((nuint)sizeof(NativeHostCallTable));
    table->size = GxAbi.HostCallTableSize;
    table->version = GxAbi.HostAbiVersion;
    table->log = &Stub.Log;
    table->requestWindow = &Stub.RequestWindow;
    table->drawText = &Stub.DrawText;
    table->drawRect = &Stub.DrawRect;
    table->addButton = &Stub.AddButton;
    table->closeWindow = &Stub.CloseWindow;
    table->addActionButton = &Stub.AddActionButton;
    table->capabilities = (ulong)(GuideXosCapability.Surface | GuideXosCapability.Text |
        GuideXosCapability.Primitive | GuideXosCapability.Action | GuideXosCapability.Close |
        GuideXosCapability.LaunchContext | GuideXosCapability.Log);

    delegate* unmanaged<NativeGxAppContext*, int> entry = &HostLogProof.Program.ManagedMain;
    NativeGxAppContext* context = (NativeGxAppContext*)NativeMemory.AllocZeroed((nuint)sizeof(NativeGxAppContext));

    const uint NotesSelector = 4u;
    uint generation = 0u;
    (int rc, long bytes) Call(uint flags)
    {
        context->size = GxAbi.AppContextLaunchPrefixSize;
        context->apiVersion = GxAbi.ApiVersion;
        context->host = table;
        context->userData = (void*)(nuint)(((ulong)generation << 32) | NotesSelector);
        context->launchFlags = flags;
        long before = GC.GetAllocatedBytesForCurrentThread();
        int rc = entry(context);
        long after = GC.GetAllocatedBytesForCurrentThread();
        return (rc, after - before);
    }
    uint Move(int x, int y) => GxAbi.LaunchFlagInput | (uint)((y & 0xFFF) << 12 | (x & 0xFFF));
    uint Down(int x, int y) => GxAbi.LaunchFlagInput | GxAbi.LaunchFlagInputPointerDown | (uint)((y & 0xFFF) << 12 | (x & 0xFFF));
    uint Up(int x, int y) => GxAbi.LaunchFlagInput | GxAbi.LaunchFlagInputPointerUp | (uint)((y & 0xFFF) << 12 | (x & 0xFFF));
    uint Char(char c) => GxAbi.LaunchFlagInput | GxAbi.LaunchFlagInputKeyChar | c;

    // Launch: the kernel sends generation 0 on first launch; the registry
    // assigns generation 1, which later callbacks carry.
    var launch = Call(0u);
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED launch rc={launch.rc} bytes={launch.bytes} windows={Stub.Windows}");
    Check("launch-success", launch.rc == 0 && Stub.Windows >= 1);
    generation = 1u;

    // Warm one of each kind so JIT/static-initialization effects are excluded
    // from the steady-state figures (TieredCompilation is off).
    Call(Move(300, 150)); Call(Move(301, 151));

    // A GC started elsewhere retires this thread's allocation context, which
    // makes GetAllocatedBytesForCurrentThread jump by the unused part of the
    // allocation quantum (an artifact, not an allocation). The measured
    // window therefore runs inside a no-GC region.
    bool noGc = GC.TryStartNoGCRegion(64L * 1024 * 1024);
    Check("measured-window-no-gc-region", noGc);

    // Pointer moves outside any drag (the R3A4 guest's 12 callbacks).
    const int Moves = 64;
    long moveTotal = 0, moveMax = 0, moveMin = long.MaxValue;
    for (int i = 0; i < Moves; i++)
    {
        var r = Call(Move(100 + (i % 40), 100 + (i % 7)));
        Check($"move-{i}-success", r.rc == 0);
        moveTotal += r.bytes; moveMax = Math.Max(moveMax, r.bytes); moveMin = Math.Min(moveMin, r.bytes);
    }
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED pointerMove events={Moves} totalBytes={moveTotal} minBytes={moveMin} maxBytes={moveMax}");

    // Click the editor (source-derived target (100,100)).
    int focusBefore = Stub.Count("C120-POINTER target=document result=PASS");
    var down = Call(Down(100, 100));
    var up = Call(Up(100, 100));
    Check("click-focused-document", down.rc == 0 && up.rc == 0 &&
        Stub.Count("C120-POINTER target=document result=PASS") == focusBefore + 1);
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED click downBytes={down.bytes} upBytes={up.bytes}");

    const string Typed = "R3A5 Notes Input";
    long charTotal = 0, charMax = 0, charMin = long.MaxValue;
    foreach (char c in Typed)
    {
        var r = Call(Char(c));
        Check($"char-{(int)c}-success", r.rc == 0);
        charTotal += r.bytes; charMax = Math.Max(charMax, r.bytes); charMin = Math.Min(charMin, r.bytes);
    }
    // Document evidence: one R3A5-NOTES-DOC line per typed character, each
    // route=changed on the focused document with len and caret +1, and the
    // bytes before the caret ending in the typed prefix.
    var docLines = Stub.All("R3A5-NOTES-DOC ");
    var parsed = docLines.Select(l => System.Text.RegularExpressions.Regex.Match(l,
        @"^R3A5-NOTES-DOC n=(\d+) k=c v=(\d+) r=(\w+) a=(\w+) f=([01]) len=(\d+) caret=(\d+) pre=\[([^\]]*)\]$")).ToList();
    Check("doc-line-per-char", parsed.Count == Typed.Length && parsed.All(m => m.Success));
    bool docOk = parsed.Count == Typed.Length;
    for (int i = 0; docOk && i < parsed.Count; i++)
    {
        var g = parsed[i].Groups;
        string prefix = Typed[..(i + 1)];
        string pre = g[8].Value;
        docOk = g[2].Value == ((int)Typed[i]).ToString() && g[3].Value == "changed" && g[4].Value == "doc" && g[5].Value == "1" &&
            pre.EndsWith(prefix.Length <= pre.Length ? prefix : prefix[^pre.Length..]) &&
            (i == 0 || (int.Parse(g[6].Value) == int.Parse(parsed[i - 1].Groups[6].Value) + 1 &&
                        int.Parse(g[7].Value) == int.Parse(parsed[i - 1].Groups[7].Value) + 1));
        if (!docOk) Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED doc mismatch at {i}: {docLines[i]}");
    }
    Check("document-text-exact", docOk && parsed.Count > 0 && parsed[^1].Groups[8].Value.EndsWith(Typed));
    Check("doc-lines-fit-host-log", docLines.All(l => l.Length <= 127));
    string lastEvidence = docLines.LastOrDefault();
    int r3a4Lines = Stub.All("R3A4-NOTES-INPUT ").Count;
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED r3a4EvidenceLines={r3a4Lines} (R3A4 line exceeds the 127-byte host log bound on the fixture document)");
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED keyChar events={Typed.Length} totalBytes={charTotal} minBytes={charMin} maxBytes={charMax}");
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED lastEvidence={lastEvidence} bytes={lastEvidence?.Length}");
    // Post-typing pointer moves must still be allocation-free.
    long postMoveTotal = 0;
    for (int i = 0; i < 16; i++) postMoveTotal += Call(Move(120 + i, 110)).bytes;
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED postTypingPointerMove events=16 totalBytes={postMoveTotal}");

    if (GCSettings.LatencyMode == GCLatencyMode.NoGCRegion) GC.EndNoGCRegion();

    // Startup-budget audit (informational). Each figure is the managed bytes
    // of a second construction, after a warm-up, so JIT and static
    // initialization are excluded. Object and array layouts match NativeAOT.
    long Measure(Func<object> make) { GC.KeepAlive(make()); long b = GC.GetAllocatedBytesForCurrentThread(); var o = make(); long a = GC.GetAllocatedBytesForCurrentThread(); GC.KeepAlive(o); return a - b; }
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT component=ManagedNotes.fieldGraph bytes={Measure(() => new HostLogProof.Applications.ManagedNotes())}");
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT component=GuideXosTextArea(256,32,4,32) bytes={Measure(() => new GuideXosTextArea(256, 32, 4, 32))}");
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT component=GuideXosFilePicker bytes={Measure(() => new GuideXosFilePicker())}");
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT component=GuideXosOpenFileDialog bytes={Measure(() => new GuideXosOpenFileDialog())}");
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT component=GuideXosControlHost(10) bytes={Measure(() => new GuideXosControlHost(10))}");
    // Warm relaunch: close generation 1, then launch again. The registry
    // assigns generation 2. This approximates the per-instance launch cost
    // (construction + Launch + first render) without first-use effects.
    var close = Call(GxAbi.LaunchFlagAction | GuideXosApplicationRegistry.LifetimeCloseActionId);
    generation = 2u;
    var relaunch = Call(0u);
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT close rc={close.rc} relaunch rc={relaunch.rc} relaunchBytes={relaunch.bytes}");
    var moveAfterRelaunch = Call(Move(150, 120));
    Console.WriteLine($"R3A5-NOTES-ARENA-AUDIT postRelaunchPointerMove rc={moveAfterRelaunch.rc} bytes={moveAfterRelaunch.bytes}");
    if (verbose) Stub.Dump(0);
    bool expectNoAlloc = args.Contains("--expect-allocation-free-pointer");
    if (expectNoAlloc)
    {
        Check("pointer-move-allocation-free", moveTotal == 0 && postMoveTotal == 0);
        Check("pointer-click-allocation-free", down.bytes == 0 && up.bytes == 0);
        Check("key-char-allocation-free", charTotal == 0);
    }
    Console.WriteLine($"R3A5-NOTES-ARENA-HOSTED cases={cases} failures={failures} result={(failures == 0 ? "PASS" : "FAIL")}");
    return failures == 0 ? 0 : 1;
}

static unsafe class Stub
{
    public static bool Verbose;
    public static int Windows;
    static ulong s_nextWindow = 0xA5000100u;
    // Allocation-free capture: lines are copied into preallocated storage so
    // the stub never allocates on the measured thread. Strings are built only
    // when the harness queries them, outside measured windows.
    const int Capacity = 8192, LineBytes = 256;
    static readonly byte[] s_lines = new byte[Capacity * LineBytes];
    static readonly int[] s_lengths = new int[Capacity];
    static int s_count;
    static IEnumerable<string> Lines()
    {
        for (int i = 0; i < Math.Min(s_count, Capacity); i++)
            yield return Encoding.UTF8.GetString(s_lines, i * LineBytes, s_lengths[i]);
    }
    public static int Count(string s) => Lines().Count(l => l.Contains(s));
    public static string Last(string prefix) => Lines().LastOrDefault(l => l.StartsWith(prefix));
    public static List<string> All(string prefix) => Lines().Where(l => l.StartsWith(prefix)).ToList();
    public static void Dump(int from) { int i = 0; foreach (var l in Lines()) { if (i++ >= from) Console.WriteLine("  [log] " + l); } }
    public static int LineCount => s_count;

    [UnmanagedCallersOnly]
    public static int Log(NativeGxAppContext* c, byte* m)
    {
        if (s_count < Capacity)
        {
            int n = 0;
            while (m[n] != 0 && n < LineBytes) { s_lines[s_count * LineBytes + n] = m[n]; n++; }
            s_lengths[s_count] = n;
        }
        s_count++;
        return 0;
    }
    [UnmanagedCallersOnly]
    public static int RequestWindow(NativeGxAppContext* c, byte* t, int w, int h, ulong* window)
    { if (window == null) return -2; *window = s_nextWindow++; Windows++; return 0; }
    [UnmanagedCallersOnly] public static int DrawText(NativeGxAppContext* c, ulong w, int x, int y, byte* t) => 0;
    [UnmanagedCallersOnly] public static int DrawRect(NativeGxAppContext* c, ulong w, int x, int y, int ww, int hh, uint color) => 0;
    [UnmanagedCallersOnly]
    public static int AddButton(NativeGxAppContext* c, ulong w, int x, int y, int ww, int hh, byte* l, int* widget)
    { if (widget == null) return -2; *widget = 1; return 0; }
    [UnmanagedCallersOnly] public static int CloseWindow(NativeGxAppContext* c, ulong w) => 0;
    [UnmanagedCallersOnly]
    public static int AddActionButton(NativeGxAppContext* c, ulong w, int x, int y, int ww, int hh, byte* l, uint a, int* widget)
    { if (widget == null) return -2; *widget = 1; return 0; }
}
