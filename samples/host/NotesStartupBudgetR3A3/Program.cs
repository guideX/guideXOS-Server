using HostLogProof;

// RECOVERY3-R3A3. The production C188 runtime pack gives the resident
// composite one Primary64KiB, image-backed, never-collected arena
// (tools/dotnet/runtime-pack/build-runtime-pack.ps1). Every byte a proof
// suite allocates on first Notes launch is therefore permanent. This host
// measures that demand with the real suite code; the CLR allocates the same
// objects, so the count is a lower bound of the arena cost (the arena adds
// no per-object header beyond the CLR's own).
const long ArenaBytes = 65536;
const int Repeats = 3;

long Measure(Func<bool> body, out bool passed)
{
    long before = GC.GetAllocatedBytesForCurrentThread();
    passed = body();
    return GC.GetAllocatedBytesForCurrentThread() - before;
}

// Warm static constructors and string literals once, so the measured runs
// count only per-run allocation (the arena would also pay the warm-up).
long firstRun = Measure(() => GuideXosNotesReturnSessionC155Tests.Run(null),
    out bool firstPassed);
long steady = 0;
bool allPassed = firstPassed;
for (int i = 0; i < Repeats; i++)
{
    long bytes = Measure(() => GuideXosNotesReturnSessionC155Tests.Run(null),
        out bool passed);
    allPassed &= passed;
    steady = Math.Max(steady, bytes);
}

Console.WriteLine($"R3A3-C155-SESSION-CORE firstRunBytes={firstRun} steadyRunBytes={steady} arenaBytes={ArenaBytes} cases={GuideXosNotesReturnSessionC155Tests.TotalCaseCount} suite={(allPassed ? "PASS" : "FAIL")}");
Console.WriteLine($"R3A3-C155-SESSION-CORE arenaFraction={(double)firstRun / ArenaBytes:F3}");
return allPassed ? 0 : 1;
