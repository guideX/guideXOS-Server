using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace HostLogProof;

// RECOVERY3-R3B2: the smallest managed program that proves where NativeAOT
// allocates. It allocates one array and one object with ordinary 'new', fills
// and re-reads them, and leaves addresses and results in the record on its
// owning task's data page. No windows, files, input or dialogs.

// Mirrors guidexos_nativeaot_task_arena_record (dotnet_task_arena_contract.h).
[StructLayout(LayoutKind.Sequential, Size = 80)]
public struct TaskArenaRecord
{
    public uint Magic;
    public uint Version;
    public uint Command;
    public uint TaskId;
    public ulong ArenaBase;
    public ulong ArenaBytes;
    public uint EntryMarker;
    public uint CompletionMarker;
    public ulong ArrayObject;
    public ulong ArrayData;
    public uint ArrayLength;
    public uint Checksum;
    public ulong NodeObject;
    public uint NodeValue;
    public uint Reserved;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct TaskArenaHostTable
{
    public uint Size;
    public uint Version;
    public delegate* unmanaged[Cdecl]<TaskArenaAppContext*, byte*, int> Log;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct TaskArenaAppContext
{
    public uint Size;
    public uint ApiVersion;
    public TaskArenaHostTable* Host;
    public TaskArenaRecord* Record;
}

public sealed class TaskArenaNode
{
    public uint Value;

    public TaskArenaNode(uint value)
    {
        Value = value;
    }
}

public static unsafe class ManagedTaskArenaFixture
{
    private const uint RecordMagic = 0x52334232;
    private const uint EntryMarker = 0x5233454E;
    private const uint CompletionMarker = 0x5233444E;
    private const uint CommandRun = 0;
    private const uint CommandExhaust = 0xEA;
    private const int ExpectedReturn = 0x3B2;

    public static void Main()
    {
    }

    [UnmanagedCallersOnly(
        EntryPoint = "ManagedMain",
        CallConvs = new[] { typeof(CallConvCdecl) })]
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int ManagedMain(TaskArenaAppContext* context)
    {
        if (context == null || context->Host == null || context->Record == null)
            return -1;
        TaskArenaRecord* record = context->Record;
        if (record->Magic != RecordMagic || record->Version != 1)
            return -2;
        Log(context, "C102-MANAGED-ENTRY"u8);
        record->EntryMarker = EntryMarker;
        if (record->Command == CommandExhaust)
            return Exhaust(record);
        if (record->Command != CommandRun)
            return -3;

        uint task = record->TaskId;
        byte[] data = AllocateArray(256);
        for (int i = 0; i < data.Length; i++)
        {
            if (data[i] != 0)
                return -4; // a fresh allocation must be zero
            data[i] = unchecked((byte)((uint)i * 7u + task));
        }
        uint checksum = 2166136261;
        foreach (byte value in data)
            checksum = unchecked((checksum ^ value) * 16777619u);
        TaskArenaNode node = AllocateNode(checksum ^ task);

        // Nothing moves objects here: this image has no collector running.
        record->ArrayObject = (ulong)*(nint*)Unsafe.AsPointer(ref data);
        fixed (byte* first = data)
            record->ArrayData = (ulong)first;
        record->ArrayLength = (uint)data.Length;
        record->Checksum = checksum;
        record->NodeObject = (ulong)*(nint*)Unsafe.AsPointer(ref node);
        record->NodeValue = node.Value;

        ulong end = record->ArenaBase + record->ArenaBytes;
        if (record->ArrayObject < record->ArenaBase || record->ArrayData + 256 > end ||
            record->NodeObject < record->ArenaBase || record->NodeObject + 16 > end)
            return -5;
        record->CompletionMarker = CompletionMarker;
        Log(context, "C102-MANAGED-PASS"u8);
        return ExpectedReturn;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static byte[] AllocateArray(int length) => new byte[length];

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static TaskArenaNode AllocateNode(uint value) => new TaskArenaNode(value);

    // Hosted harness only: allocates until the runtime refuses. The refusal is
    // the runtime's bounded fail-fast, so this never returns.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Exhaust(TaskArenaRecord* record)
    {
        while (true)
        {
            byte[] block = AllocateArray(4096);
            record->ArrayObject = (ulong)*(nint*)Unsafe.AsPointer(ref block);
            record->ArrayLength++;
        }
    }

    private static void Log(TaskArenaAppContext* context, System.ReadOnlySpan<byte> message)
    {
        fixed (byte* text = message)
            context->Host->Log(context, text);
    }
}
