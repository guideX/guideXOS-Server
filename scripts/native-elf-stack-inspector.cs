// CPU7D4 Native ELF stack-compatibility inspector.
//
// Loaded by scripts/native-elf-stack-gate.psm1 through Add-Type. Written in
// C# 5 so Windows PowerShell 5.1 and PowerShell 7 compile the same source.
//
// What it proves, for the exact bytes it reads (see docs/CPU_IMPROVEMENTS_CPU7D4.md):
//
//   Let L be the lowest stack address the code has provably touched and
//   U = L - RSP the "untouched gap". The runtime guard (G = 16 KiB) catches
//   every stack overflow if the first access below the stack bottom lands in
//   the guard. Every implicit or RSP-relative stack access is at or above
//   RSP - 192 (exception frame on the interrupted stack), so it suffices that
//   U stays below the limit (15,360 = G - 1,024) at every instruction.
//
//   The analysis is a whole-program dataflow over every instruction of every
//   executable PT_LOAD segment (not sections, not symbols), with U as an upper
//   bound joined by maximum. Every instruction boundary is also an entry with
//   U = max(0, J), where J is the largest gap at any indirect jump that is not
//   a resolved compiler jump table, so code reached only indirectly is covered.
//
// Anything it cannot model is rejected: undecodable bytes, dynamic or
// frame-pointer RSP writes, unsupported stack/control instructions, direct
// branches into non-instructions, stack accesses below RSP, malformed or
// unsupported ELF layouts, and loader rebase windows that could alter an
// instruction's structure or a stack-relevant instruction.
//
// Assumptions it does not prove (documented, not hidden):
//   A1 indirect transfers land on instruction boundaries of the linear decode;
//      a compiler jump-table index stays inside its table;
//   A2 callees return to the call site with RSP restored (SysV/Microsoft x64);
//   A3 read-only segments are not written at run time;
//   A4 accesses through non-RSP pointers are not stack growth (the gate does
//      not stop wild writes; Native ELF code runs in ring 0).

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace GuideXOS.NativeElfStack
{
    public sealed class Policy
    {
        public long GuardBytes;
        public long MaxGapBytes;
        public long InterruptFrameBytes;
        public string Source;
    }

    public sealed class Finding
    {
        public string Rule;
        public ulong Address;
        public long FileOffset = -1;
        public string Instruction;
        public string Detail;

        public override string ToString()
        {
            StringBuilder sb = new StringBuilder();
            sb.Append(Rule);
            if (Address != 0) sb.Append(" at 0x").Append(Address.ToString("x"));
            if (FileOffset >= 0) sb.Append(" (file offset 0x").Append(FileOffset.ToString("x")).Append(")");
            if (!string.IsNullOrEmpty(Instruction)) sb.Append(" [").Append(Instruction).Append("]");
            if (!string.IsNullOrEmpty(Detail)) sb.Append(": ").Append(Detail);
            return sb.ToString();
        }
    }

    public sealed class LoadSegment
    {
        public int Index;
        public uint Flags;
        public ulong Offset;
        public ulong VAddr;
        public ulong FileSize;
        public ulong MemSize;
        public bool Executable { get { return (Flags & 1u) != 0; } }
        public bool Writable { get { return (Flags & 2u) != 0; } }
    }

    public enum InsnKind
    {
        Normal, RspAdjust, RspAlign, Push, Pop, Call, IndirectCall,
        Jump, IndirectJump, CondJump, Return, Stop, Unsupported
    }

    public sealed class MemOperand
    {
        public string Segment;
        public long Disp;
        public bool HasDisp;
        public string Base;
        public string Index;
        public int Scale;
    }

    public sealed class Instruction
    {
        public ulong Address;
        public int Length;
        public int SegmentIndex;
        public string Text;
        public string Prefixes = "";
        public string Mnemonic;
        public string[] Operands = new string[0];
        public bool Masked;
        public InsnKind Kind;
        public long Delta;
        public long AlignSlack;
        public bool HasTouch;
        public long TouchDisp;
        public ulong Target;
        public bool UsesStackPointer;
        public string UnsupportedRule;
        public string UnsupportedDetail;
        public List<ulong> TableTargets;
    }

    public sealed class Window
    {
        public ulong VAddr;
        public int Length;
        public int Pass;
        public ulong Origin;
    }

    public sealed class Result
    {
        public string Path;
        public string Sha256;
        public long Bytes;
        public bool Passed;
        public List<Finding> Findings = new List<Finding>();
        public string Disassembler;
        public string DisassemblerVersion;
        public long GuardBytes;
        public long MaxGapBytes;
        public long InterruptFrameBytes;
        public ulong Entry;
        public int ExecutableSegments;
        public long ExecutableBytes;
        public int Instructions;
        public long MaxGapObserved;
        public ulong MaxGapAddress;
        public long LargestSingleDescent;
        public ulong LargestSingleDescentAddress;
        public long IndirectEntryGap;
        public int IndirectCalls;
        public int IndirectJumps;
        public int ResolvedJumpTables;
        public int UnresolvedIndirectJumps;
        public int LoaderWindows;
        public List<Window> Windows = new List<Window>();
        public int FixpointPasses;
    }

    public static class Inspector
    {
        // CPU7D5: recorded in the kernel's admission table and matched against
        // kInspectorVersion (native_elf_admission.h). Raise both whenever a
        // change here could turn a previous PASS into a FAIL.
        public const int Version = 1;

        const uint PT_NULL = 0, PT_LOAD = 1, PT_NOTE = 4, PT_PHDR = 6;
        const uint PT_GNU_STACK = 0x6474e551u, PT_GNU_RELRO = 0x6474e552u, PT_GNU_PROPERTY = 0x6474e553u;
        const ulong PageMask = 0xFFFul;
        const long GapLow = -(1L << 20);
        const int WideningLimit = 64;

        static readonly HashSet<string> SpRegs = new HashSet<string>(new string[] { "%rsp", "%esp", "%sp", "%spl" });
        static readonly HashSet<string> BpRegs = new HashSet<string>(new string[] { "%rbp", "%ebp", "%bp", "%bpl" });
        static readonly HashSet<string> Reg16 = new HashSet<string>(new string[] {
            "%ax", "%bx", "%cx", "%dx", "%si", "%di", "%bp", "%sp",
            "%r8w", "%r9w", "%r10w", "%r11w", "%r12w", "%r13w", "%r14w", "%r15w" });
        static readonly HashSet<string> PrefixTokens = new HashSet<string>(new string[] {
            "lock", "rep", "repz", "repnz", "repe", "repne", "notrack", "bnd",
            "cs", "ds", "es", "ss", "fs", "gs", "data16", "data32", "addr16", "addr32",
            "xacquire", "xrelease" });
        static readonly HashSet<string> UnsupportedStackControl = new HashSet<string>(new string[] {
            "int", "int1", "into", "icebp", "syscall", "sysret", "sysretq", "sysretl", "sysenter", "sysexit",
            "sysexitq", "sysexitl", "iret", "iretd", "iretl", "lret", "lretq", "lretl", "lcall", "lcallq",
            "ljmp", "ljmpq", "enter", "enterq", "rsm", "vmcall", "vmmcall", "vmlaunch", "vmresume",
            "rdsspq", "rdsspd", "incsspq", "incsspd", "rstorssp", "saveprevssp", "setssbsy", "clrssbsy",
            "wrssq", "wrssd", "wrussq", "wrussd", "pusha", "popa", "pushal", "popal", "pushaw", "popaw",
            "lss", "uiret", "eretu", "erets", "tdcall", "seamcall", "seamret", "seamops", "enclu", "encls",
            "enclv", "xabort", "xbegin", "xend" });
        static readonly HashSet<string> StopMnemonics = new HashSet<string>(new string[] { "int3", "ud2", "ud1", "ud0", "ud1l", "ud1q" });
        static readonly HashSet<string> WideStack = new HashSet<string>(new string[] {
            "pushw", "popw", "pushfw", "popfw", "callw", "retw", "iretw", "lretw", "jmpw" });
        static readonly HashSet<string> ReadOnlyDest = new HashSet<string>(new string[] {
            "cmp", "cmpq", "cmpl", "cmpw", "cmpb", "test", "testq", "testl", "testw", "testb", "bt", "btq", "btl", "btw" });
        static readonly HashSet<string> RspExchange = new HashSet<string>(new string[] {
            "xchg", "xchgq", "xchgl", "xadd", "xaddq", "cmpxchg", "cmpxchgq" });
        static readonly HashSet<string> CondJumps = new HashSet<string>(new string[] {
            "jo", "jno", "jb", "jnae", "jc", "jae", "jnb", "jnc", "je", "jz", "jne", "jnz", "jbe", "jna",
            "ja", "jnbe", "js", "jns", "jp", "jpe", "jnp", "jpo", "jl", "jnge", "jge", "jnl", "jle", "jng",
            "jg", "jnle", "jrcxz", "jecxz", "loop", "loope", "loopz", "loopne", "loopnz", "loopq", "loopl" });

        static readonly Regex LineRegex = new Regex(@"^\s*([0-9a-f]+):\t([0-9a-f]{2}(?: [0-9a-f]{2})*) *\t(.*)$", RegexOptions.Compiled);
        static readonly Regex AddrOnlyRegex = new Regex(@"^\s*[0-9a-f]+:", RegexOptions.Compiled);
        static readonly Regex MemRegex = new Regex(@"^(?:%(?<seg>[a-z]{2}):)?(?<disp>-?(?:0x[0-9a-f]+|[0-9]+))?(?:\((?<base>%[a-z0-9]+)?(?:,(?<idx>%[a-z0-9]+)(?:,(?<sc>[1248]))?)?\))?$", RegexOptions.Compiled);
        static readonly Regex DecorationRegex = new Regex(@"\{[^}]*\}", RegexOptions.Compiled);
        static readonly Regex NumberRegex = new Regex(@"-?0x[0-9a-f]+|-?\b[0-9]+\b", RegexOptions.Compiled);

        // ------------------------------------------------------------------ entry

        public static Result Inspect(string elfPath, string objdumpPath, string workDirectory, Policy policy)
        {
            Result result = new Result();
            result.Path = Path.GetFullPath(elfPath);
            result.GuardBytes = policy.GuardBytes;
            result.MaxGapBytes = policy.MaxGapBytes;
            result.InterruptFrameBytes = policy.InterruptFrameBytes;
            result.Disassembler = objdumpPath;

            if (policy.GuardBytes <= 0 || policy.MaxGapBytes <= 0 || policy.InterruptFrameBytes <= 0 ||
                policy.MaxGapBytes + policy.InterruptFrameBytes > policy.GuardBytes)
            {
                Add(result, "policy-invalid", 0, -1, null, "guard=" + policy.GuardBytes + " limit=" + policy.MaxGapBytes +
                    " frame=" + policy.InterruptFrameBytes + "; limit + frame must not exceed the guard");
                return Finish(result);
            }

            byte[] bytes;
            try { bytes = File.ReadAllBytes(elfPath); }
            catch (Exception e)
            {
                Add(result, "elf-unreadable", 0, -1, null, e.Message);
                return Finish(result);
            }
            result.Bytes = bytes.Length;
            using (SHA256 sha = SHA256.Create()) result.Sha256 = Hex(sha.ComputeHash(bytes));

            List<LoadSegment> loads;
            ulong entry;
            if (!ParseElf(bytes, result, out loads, out entry)) return Finish(result);
            result.Entry = entry;

            string version = null;
            string versionError = ObjdumpVersion(objdumpPath, out version);
            result.DisassemblerVersion = version;
            if (versionError != null)
            {
                Add(result, "disassembler-unavailable", 0, -1, null, versionError);
                return Finish(result);
            }

            string work = Path.Combine(workDirectory, "nes-work-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(work);
            try
            {
                Analyze(bytes, loads, entry, objdumpPath, work, policy, result);
            }
            finally
            {
                try { Directory.Delete(work, true); } catch (Exception) { }
            }
            return Finish(result);
        }

        static Result Finish(Result r)
        {
            r.Passed = r.Findings.Count == 0;
            return r;
        }

        static void Add(Result r, string rule, ulong address, long fileOffset, string instruction, string detail)
        {
            Finding f = new Finding();
            f.Rule = rule;
            f.Address = address;
            f.FileOffset = fileOffset;
            f.Instruction = instruction;
            f.Detail = detail;
            r.Findings.Add(f);
        }

        public static string Hex(byte[] b)
        {
            StringBuilder sb = new StringBuilder(b.Length * 2);
            foreach (byte x in b) sb.Append(x.ToString("x2"));
            return sb.ToString();
        }

        // ------------------------------------------------------------------ ELF

        static ushort U16(byte[] b, ulong o) { return (ushort)(b[o] | (b[o + 1] << 8)); }
        static uint U32(byte[] b, ulong o) { return (uint)(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)); }
        static ulong U64(byte[] b, ulong o) { return U32(b, o) | ((ulong)U32(b, o + 4) << 32); }

        public static bool ParseElf(byte[] b, Result r, out List<LoadSegment> loads, out ulong entry)
        {
            loads = new List<LoadSegment>();
            entry = 0;
            ulong len = (ulong)b.Length;
            if (len < 64) { Add(r, "elf-truncated", 0, 0, null, "file is " + len + " bytes; an ELF64 header needs 64"); return false; }
            if (b[0] != 0x7F || b[1] != (byte)'E' || b[2] != (byte)'L' || b[3] != (byte)'F') { Add(r, "elf-magic", 0, 0, null, "not an ELF file"); return false; }
            if (b[4] != 2) { Add(r, "elf-class", 0, 4, null, "EI_CLASS=" + b[4] + "; ELFCLASS64 required"); return false; }
            if (b[5] != 1) { Add(r, "elf-data", 0, 5, null, "EI_DATA=" + b[5] + "; little-endian required"); return false; }
            if (b[6] != 1) { Add(r, "elf-version", 0, 6, null, "EI_VERSION=" + b[6]); return false; }
            ushort type = U16(b, 16), machine = U16(b, 18);
            uint version = U32(b, 20);
            entry = U64(b, 24);
            ulong phoff = U64(b, 32);
            ushort ehsize = U16(b, 52), phentsize = U16(b, 54), phnum = U16(b, 56);
            if (type != 2) { Add(r, "elf-type", 0, 16, null, "e_type=" + type + "; static ET_EXEC required (no ET_DYN/PIE)"); return false; }
            if (machine != 62) { Add(r, "elf-machine", 0, 18, null, "e_machine=" + machine + "; EM_X86_64 required"); return false; }
            if (version != 1) { Add(r, "elf-version", 0, 20, null, "e_version=" + version); return false; }
            if (ehsize != 64) { Add(r, "elf-header-size", 0, 52, null, "e_ehsize=" + ehsize); return false; }
            if (phentsize != 56) { Add(r, "elf-phentsize", 0, 54, null, "e_phentsize=" + phentsize + "; 56 required"); return false; }
            if (phnum == 0 || phnum > 32) { Add(r, "elf-phnum", 0, 56, null, "e_phnum=" + phnum + "; 1..32 required (loader limit)"); return false; }
            if (entry == 0) { Add(r, "elf-entry", 0, 24, null, "e_entry is zero"); return false; }
            ulong tableBytes = (ulong)phnum * 56ul;
            if (phoff > len || tableBytes > len - phoff) { Add(r, "elf-program-table-bounds", 0, 32, null, "e_phoff=0x" + phoff.ToString("x") + " + " + tableBytes + " exceeds " + len + " bytes"); return false; }

            bool ok = true;
            for (int i = 0; i < phnum; ++i)
            {
                ulong o = phoff + (ulong)i * 56ul;
                uint ptype = U32(b, o), flags = U32(b, o + 4);
                ulong off = U64(b, o + 8), vaddr = U64(b, o + 16), filesz = U64(b, o + 32), memsz = U64(b, o + 40);
                if (ptype == PT_NULL || ptype == PT_NOTE || ptype == PT_PHDR || ptype == PT_GNU_STACK ||
                    ptype == PT_GNU_PROPERTY || ptype == PT_GNU_RELRO) continue;
                if (ptype != PT_LOAD)
                {
                    Add(r, "elf-program-header-unsupported", 0, (long)o, null, "program header " + i + " type 0x" + ptype.ToString("x") +
                        " (dynamic linking, interpreters, TLS and unknown types are outside the static Native ELF profile)");
                    ok = false;
                    continue;
                }
                LoadSegment s = new LoadSegment();
                s.Index = i; s.Flags = flags; s.Offset = off; s.VAddr = vaddr; s.FileSize = filesz; s.MemSize = memsz;
                if ((flags & ~7u) != 0) { Add(r, "elf-segment-flags", vaddr, (long)o, null, "segment " + i + " flags 0x" + flags.ToString("x")); ok = false; }
                if (filesz > memsz) { Add(r, "elf-segment-bounds", vaddr, (long)o, null, "segment " + i + " p_filesz > p_memsz"); ok = false; }
                if (off > len || filesz > len - off) { Add(r, "elf-segment-bounds", vaddr, (long)o, null, "segment " + i + " file range exceeds the file (truncated input?)"); ok = false; }
                if (memsz == 0) { Add(r, "elf-segment-bounds", vaddr, (long)o, null, "segment " + i + " is empty"); ok = false; }
                if (vaddr + memsz < vaddr || vaddr + memsz > 0x0000800000000000ul) { Add(r, "elf-segment-bounds", vaddr, (long)o, null, "segment " + i + " address range overflows"); ok = false; }
                if (s.Executable)
                {
                    if (s.Writable) { Add(r, "elf-segment-wx", vaddr, (long)o, null, "segment " + i + " is writable and executable"); ok = false; }
                    if (filesz != memsz) { Add(r, "elf-executable-zero-fill", vaddr, (long)o, null, "segment " + i + " executes zero-filled bytes not present in the file"); ok = false; }
                }
                loads.Add(s);
            }
            if (!ok) return false;
            if (loads.Count == 0) { Add(r, "elf-no-load", 0, -1, null, "no PT_LOAD segment"); return false; }

            for (int i = 0; i < loads.Count; ++i)
                for (int j = i + 1; j < loads.Count; ++j)
                {
                    LoadSegment a = loads[i], c = loads[j];
                    if (a.VAddr < c.VAddr + c.MemSize && c.VAddr < a.VAddr + a.MemSize)
                    {
                        Add(r, "elf-segment-overlap", c.VAddr, -1, null, "segments " + a.Index + " and " + c.Index + " overlap in memory");
                        ok = false;
                    }
                }
            if (!ok) return false;

            bool anyX = false, entryInX = false;
            foreach (LoadSegment s in loads)
            {
                if (!s.Executable) continue;
                anyX = true;
                if (entry >= s.VAddr && entry - s.VAddr < s.MemSize) entryInX = true;
            }
            if (!anyX) { Add(r, "elf-no-executable-segment", 0, -1, null, "no PF_X PT_LOAD segment"); return false; }
            if (!entryInX) { Add(r, "elf-entry", entry, 24, null, "e_entry is outside every executable segment"); return false; }

            // The loader rebases aligned words over the page-aligned span of all
            // writable and of all read-only segments. Code inside either span
            // would be rewritten as data.
            ulong wMin, wMax, roMin, roMax, xMin, xMax, min, max;
            LoaderRanges(loads, out min, out max, out xMin, out xMax, out wMin, out wMax, out roMin, out roMax);
            foreach (LoadSegment s in loads)
            {
                if (!s.Executable) continue;
                ulong a = s.VAddr, e = s.VAddr + s.FileSize;
                if (wMax > wMin && a < wMax && wMin < e)
                {
                    Add(r, "elf-layout-rebase-overlap", a, -1, null, "executable segment " + s.Index + " lies inside the loader's writable-data rebase span 0x" + wMin.ToString("x") + "..0x" + wMax.ToString("x"));
                    ok = false;
                }
                if (roMax > roMin && a < roMax && roMin < e)
                {
                    Add(r, "elf-layout-rebase-overlap", a, -1, null, "executable segment " + s.Index + " lies inside the loader's read-only-data rebase span 0x" + roMin.ToString("x") + "..0x" + roMax.ToString("x"));
                    ok = false;
                }
            }
            return ok;
        }

        static ulong AlignDown(ulong v) { return v & ~PageMask; }
        static ulong AlignUp(ulong v) { return (v + PageMask) & ~PageMask; }

        // Mirrors native_elf_baremetal.cpp load_image().
        static void LoaderRanges(List<LoadSegment> loads, out ulong min, out ulong max, out ulong xMin, out ulong xMax,
                                 out ulong wMin, out ulong wMax, out ulong roMin, out ulong roMax)
        {
            min = ulong.MaxValue; max = 0; xMin = ulong.MaxValue; xMax = 0; wMin = ulong.MaxValue; wMax = 0; roMin = ulong.MaxValue; roMax = 0;
            foreach (LoadSegment s in loads)
            {
                ulong start = AlignDown(s.VAddr), end = AlignUp(s.VAddr + s.MemSize);
                if (start < min) min = start;
                if (end > max) max = end;
                if ((s.Flags & 1u) != 0) { if (start < xMin) xMin = start; if (end > xMax) xMax = end; }
                if ((s.Flags & 2u) != 0) { if (start < wMin) wMin = start; if (end > wMax) wMax = end; }
                if ((s.Flags & 3u) == 0) { if (start < roMin) roMin = start; if (end > roMax) roMax = end; }
            }
        }

        // ------------------------------------------------------------------ disassembly

        static string RunProcess(string exe, string args, out string stdout, out string stderr, out int exitCode)
        {
            stdout = null; stderr = null; exitCode = -1;
            try
            {
                ProcessStartInfo psi = new ProcessStartInfo(exe, args);
                psi.UseShellExecute = false;
                psi.RedirectStandardOutput = true;
                psi.RedirectStandardError = true;
                psi.CreateNoWindow = true;
                using (Process p = Process.Start(psi))
                {
                    var errTask = p.StandardError.ReadToEndAsync();
                    stdout = p.StandardOutput.ReadToEnd();
                    p.WaitForExit();
                    stderr = errTask.Result;
                    exitCode = p.ExitCode;
                }
                return null;
            }
            catch (Exception e)
            {
                return e.Message;
            }
        }

        static string ObjdumpVersion(string objdump, out string version)
        {
            version = null;
            if (string.IsNullOrEmpty(objdump) || !File.Exists(objdump)) return "objdump not found: " + (objdump ?? "(none)");
            string o, e; int code;
            string err = RunProcess(objdump, "--version", out o, out e, out code);
            if (err != null) return "objdump could not run: " + err;
            if (code != 0) return "objdump --version exited " + code;
            string first = (o ?? "").Split('\n')[0].Trim();
            version = first;
            if (!first.StartsWith("GNU objdump", StringComparison.Ordinal)) return "unsupported disassembler '" + first + "'; GNU objdump is required";
            return null;
        }

        // Disassembles exactly the given bytes, placed at vaddr, ignoring any
        // section headers or symbols. Returns null on success.
        static string Disassemble(string objdump, string work, string tag, byte[] code, ulong vaddr, int segIndex,
                                  List<Instruction> output)
        {
            string bin = Path.Combine(work, tag + ".bin");
            File.WriteAllBytes(bin, code);
            string args = "-D -b binary -m i386:x86-64 -M att -z --insn-width=15 --adjust-vma=0x" + vaddr.ToString("x") + " \"" + bin + "\"";
            string so, se; int code2;
            string err = RunProcess(objdump, args, out so, out se, out code2);
            if (err != null) return "objdump could not run: " + err;
            if (code2 != 0) return "objdump exited " + code2 + ": " + (se ?? "").Trim();
            if (!string.IsNullOrEmpty((se ?? "").Trim())) return "objdump reported: " + se.Trim();

            ulong expected = vaddr;
            int consumed = 0;
            foreach (string raw in so.Split('\n'))
            {
                string line = raw.TrimEnd('\r');
                if (line.Trim().Length == 0) continue;
                Match m = LineRegex.Match(line);
                if (!m.Success)
                {
                    if (AddrOnlyRegex.IsMatch(line)) return "instruction line without text at '" + line.Trim() + "'";
                    if (line.Contains("file format") || line.StartsWith("Disassembly of section", StringComparison.Ordinal) ||
                        Regex.IsMatch(line, @"^[0-9a-f]+ <[^>]*>:$")) continue;
                    return "unrecognized disassembler output '" + line.Trim() + "'";
                }
                ulong addr = ulong.Parse(m.Groups[1].Value, NumberStyles.HexNumber, CultureInfo.InvariantCulture);
                string[] hex = m.Groups[2].Value.Split(' ');
                if (addr != expected) return "disassembly is not contiguous at 0x" + addr.ToString("x") + " (expected 0x" + expected.ToString("x") + ")";
                for (int k = 0; k < hex.Length; ++k)
                {
                    if (consumed + k >= code.Length) return "disassembly runs past the segment at 0x" + addr.ToString("x");
                    if (byte.Parse(hex[k], NumberStyles.HexNumber, CultureInfo.InvariantCulture) != code[consumed + k])
                        return "disassembler bytes differ from the segment at 0x" + addr.ToString("x");
                }
                Instruction ins = new Instruction();
                ins.Address = addr;
                ins.Length = hex.Length;
                ins.SegmentIndex = segIndex;
                ins.Text = m.Groups[3].Value.Trim();
                output.Add(ins);
                consumed += hex.Length;
                expected = addr + (ulong)hex.Length;
            }
            if (consumed != code.Length) return "disassembly covers " + consumed + " of " + code.Length + " segment bytes";
            return null;
        }

        // ------------------------------------------------------------------ instruction model

        static List<string> SplitOperands(string s)
        {
            List<string> ops = new List<string>();
            if (string.IsNullOrEmpty(s)) return ops;
            int depth = 0, start = 0;
            for (int i = 0; i < s.Length; ++i)
            {
                char c = s[i];
                if (c == '(') ++depth;
                else if (c == ')') --depth;
                else if (c == ',' && depth == 0) { ops.Add(s.Substring(start, i - start)); start = i + 1; }
            }
            ops.Add(s.Substring(start));
            return ops;
        }

        static bool IsRegister(string op) { return op.StartsWith("%", StringComparison.Ordinal) && op.IndexOf('(') < 0 && op.IndexOf(':') < 0; }

        static MemOperand ParseMem(string op)
        {
            if (string.IsNullOrEmpty(op) || op.StartsWith("$", StringComparison.Ordinal) || IsRegister(op)) return null;
            Match m = MemRegex.Match(op);
            if (!m.Success) return null;
            bool hasParen = op.IndexOf('(') >= 0;
            if (!hasParen && !m.Groups["disp"].Success) return null;
            MemOperand mem = new MemOperand();
            mem.Segment = m.Groups["seg"].Success ? m.Groups["seg"].Value : null;
            mem.HasDisp = m.Groups["disp"].Success;
            mem.Disp = mem.HasDisp ? ParseSigned(m.Groups["disp"].Value) : 0;
            mem.Base = m.Groups["base"].Success ? m.Groups["base"].Value : null;
            mem.Index = m.Groups["idx"].Success ? m.Groups["idx"].Value : null;
            mem.Scale = m.Groups["sc"].Success ? int.Parse(m.Groups["sc"].Value, CultureInfo.InvariantCulture) : 1;
            return mem;
        }

        static long ParseSigned(string s)
        {
            bool neg = s.StartsWith("-", StringComparison.Ordinal);
            if (neg) s = s.Substring(1);
            ulong v = s.StartsWith("0x", StringComparison.Ordinal)
                ? ulong.Parse(s.Substring(2), NumberStyles.HexNumber, CultureInfo.InvariantCulture)
                : ulong.Parse(s, CultureInfo.InvariantCulture);
            long r = unchecked((long)v);
            return neg ? -r : r;
        }

        static bool TryImmediate(string op, out long value)
        {
            value = 0;
            if (op == null || !op.StartsWith("$", StringComparison.Ordinal)) return false;
            try { value = ParseSigned(op.Substring(1)); return true; } catch (Exception) { return false; }
        }

        static bool TryTarget(string op, out ulong target)
        {
            target = 0;
            if (op == null || !op.StartsWith("0x", StringComparison.Ordinal)) return false;
            return ulong.TryParse(op.Substring(2), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out target);
        }

        static string Normalize(string m)
        {
            switch (m)
            {
                case "callq": return "call";
                case "retq": case "retl": return "ret";
                case "jmpq": return "jmp";
                case "pushq": return "push";
                case "popq": return "pop";
                case "leaveq": case "leavel": return "leave";
                case "pushfq": return "pushf";
                case "popfq": return "popf";
                case "subq": return "sub";
                case "addq": return "add";
                case "andq": return "and";
                case "leaq": return "lea";
            }
            return m;
        }

        static void Unsupported(Instruction ins, string rule, string detail)
        {
            ins.Kind = InsnKind.Unsupported;
            ins.UnsupportedRule = rule;
            ins.UnsupportedDetail = detail;
        }

        static bool NoAccess(string m)
        {
            return m == "lea" || m.StartsWith("nop", StringComparison.Ordinal) || m.StartsWith("prefetch", StringComparison.Ordinal) ||
                m.StartsWith("clflush", StringComparison.Ordinal) || m == "clwb" || m == "cldemote" ||
                m.StartsWith("invlpg", StringComparison.Ordinal) || m.StartsWith("bnd", StringComparison.Ordinal) ||
                m.StartsWith("endbr", StringComparison.Ordinal) || m.Contains("maskmov");
        }

        // Parses the disassembly text and assigns the instruction's stack semantics.
        public static void Classify(Instruction ins)
        {
            string text = ins.Text;
            int hash = text.IndexOf('#');
            if (hash >= 0) text = text.Substring(0, hash);
            text = text.Trim();
            string[] tokens = Regex.Split(text, @"\s+");
            int t = 0;
            StringBuilder prefixes = new StringBuilder();
            while (t < tokens.Length && (PrefixTokens.Contains(tokens[t]) || Regex.IsMatch(tokens[t], @"^rex(\.[wrxb]+)?$") ||
                   Regex.IsMatch(tokens[t], @"^\{[a-z0-9]+\}$")))
            {
                prefixes.Append(tokens[t]).Append(' ');
                ++t;
            }
            ins.Prefixes = prefixes.ToString().Trim();
            if (text.Length == 0 || t >= tokens.Length)
            {
                ins.Mnemonic = "";
                Unsupported(ins, "standalone-prefix", "prefix bytes decode without an instruction");
                return;
            }
            ins.Mnemonic = tokens[t].ToLowerInvariant();
            if (tokens.Length - t > 2)
            {
                Unsupported(ins, "disassembly-unparsed", "unexpected operand text");
                return;
            }
            string operandText = tokens.Length - t == 2 ? tokens[t + 1] : "";
            ins.Masked = Regex.IsMatch(operandText, @"\{%k[1-7]\}");
            operandText = DecorationRegex.Replace(operandText, "");
            ins.Operands = SplitOperands(operandText).ToArray();
            if (ins.Mnemonic == "(bad)" || ins.Mnemonic.StartsWith(".", StringComparison.Ordinal))
            {
                Unsupported(ins, "undecodable", "the disassembler cannot decode these bytes");
                return;
            }

            string m = Normalize(ins.Mnemonic);
            string[] ops = ins.Operands;
            foreach (string op in ops)
            {
                string o = op.TrimStart('*');
                if (IsRegister(o) && SpRegs.Contains(o)) ins.UsesStackPointer = true;
                MemOperand mem = ParseMem(o);
                if (mem != null && ((mem.Base != null && SpRegs.Contains(mem.Base)) || (mem.Index != null && SpRegs.Contains(mem.Index))))
                    ins.UsesStackPointer = true;
                if (mem != null && mem.Base != null && mem.Base != "%rsp" && SpRegs.Contains(mem.Base))
                {
                    Unsupported(ins, "stack-address-width", "stack access through " + mem.Base);
                    return;
                }
            }

            if (StopMnemonics.Contains(m)) { ins.Kind = InsnKind.Stop; return; }
            if (UnsupportedStackControl.Contains(m))
            {
                Unsupported(ins, "unsupported-stack-control", m + " changes RSP or control flow outside the supported profile");
                return;
            }
            if (WideStack.Contains(m))
            {
                Unsupported(ins, "stack-operation-width", m + " is a 16-bit stack operation");
                return;
            }

            if (m == "ret") { ins.Kind = InsnKind.Return; return; }
            if (m == "call" || m == "jmp")
            {
                if (ops.Length != 1) { Unsupported(ins, "branch-target-unparsed", "operand count " + ops.Length); return; }
                string op = ops[0];
                if (op.StartsWith("*", StringComparison.Ordinal))
                {
                    ins.Kind = m == "call" ? InsnKind.IndirectCall : InsnKind.IndirectJump;
                    MemOperand mem = ParseMem(op.Substring(1));
                    if (mem != null && mem.Base == "%rsp" && mem.Index == null && mem.Segment == null)
                    {
                        if (mem.Disp < 0) { Unsupported(ins, "access-below-rsp", "reads below RSP"); return; }
                        ins.HasTouch = true; ins.TouchDisp = mem.Disp;
                    }
                    if (IsRegister(op.Substring(1)) && SpRegs.Contains(op.Substring(1)))
                    {
                        Unsupported(ins, "unsupported-stack-control", "indirect branch through RSP");
                        return;
                    }
                    return;
                }
                ulong target;
                if (!TryTarget(op, out target)) { Unsupported(ins, "branch-target-unparsed", op); return; }
                ins.Target = target;
                ins.Kind = m == "call" ? InsnKind.Call : InsnKind.Jump;
                return;
            }
            if (CondJumps.Contains(m))
            {
                ulong target;
                if (ops.Length != 1 || !TryTarget(ops[0], out target)) { Unsupported(ins, "branch-target-unparsed", ins.Text); return; }
                ins.Target = target;
                ins.Kind = InsnKind.CondJump;
                return;
            }
            if (m.StartsWith("j", StringComparison.Ordinal) && m != "jmp")
            {
                Unsupported(ins, "unsupported-stack-control", "unrecognized branch " + m);
                return;
            }

            if (m == "push" || m == "pushf")
            {
                if (ops.Length > 1 || (ops.Length == 1 && IsRegister(ops[0]) && Reg16.Contains(ops[0])))
                {
                    Unsupported(ins, "stack-operation-width", "16-bit or malformed push");
                    return;
                }
                if (ops.Length == 1)
                {
                    MemOperand mem = ParseMem(ops[0]);
                    if (mem != null && mem.Base == "%rsp" && mem.Index == null && mem.Segment == null)
                    {
                        if (mem.Disp < 0) { Unsupported(ins, "access-below-rsp", "reads below RSP"); return; }
                        ins.HasTouch = true; ins.TouchDisp = mem.Disp;
                    }
                }
                ins.Kind = InsnKind.Push;
                ins.Delta = -8;
                return;
            }
            if (m == "pop" || m == "popf")
            {
                if (ops.Length == 1 && IsRegister(ops[0]) && SpRegs.Contains(ops[0]))
                {
                    Unsupported(ins, "rsp-write-dynamic", "pop into RSP");
                    return;
                }
                if (ops.Length == 1 && ParseMem(ops[0]) != null)
                {
                    Unsupported(ins, "unsupported-stack-control", "pop to memory");
                    return;
                }
                if (ops.Length > 1 || (ops.Length == 1 && Reg16.Contains(ops[0])))
                {
                    Unsupported(ins, "stack-operation-width", "16-bit or malformed pop");
                    return;
                }
                ins.Kind = InsnKind.Pop;
                ins.Delta = 8;
                return;
            }
            if (m == "leave")
            {
                Unsupported(ins, "frame-pointer-rsp-restore", "RSP restored from RBP is outside the supported profile");
                return;
            }

            bool anySpRegister = false;
            foreach (string op in ops) if (IsRegister(op) && SpRegs.Contains(op)) anySpRegister = true;
            if (anySpRegister && RspExchange.Contains(m))
            {
                Unsupported(ins, "rsp-write-dynamic", m + " exchanges RSP");
                return;
            }
            string last = ops.Length > 0 ? ops[ops.Length - 1] : null;
            if (last != null && IsRegister(last) && SpRegs.Contains(last) && !ReadOnlyDest.Contains(m))
            {
                if (last != "%rsp") { Unsupported(ins, "rsp-partial-write", m + " writes " + last); return; }
                long imm;
                if ((m == "sub" || m == "add") && ops.Length == 2 && TryImmediate(ops[0], out imm))
                {
                    ins.Kind = InsnKind.RspAdjust;
                    ins.Delta = m == "sub" ? -imm : imm;
                    return;
                }
                if (m == "lea" && ops.Length == 2)
                {
                    MemOperand mem = ParseMem(ops[0]);
                    if (mem != null && mem.Base == "%rsp" && mem.Index == null && mem.Segment == null)
                    {
                        ins.Kind = InsnKind.RspAdjust;
                        ins.Delta = mem.Disp;
                        return;
                    }
                    if (mem != null && mem.Base != null && BpRegs.Contains(mem.Base) && mem.Index == null)
                    {
                        Unsupported(ins, "frame-pointer-rsp-restore", "RSP restored from RBP is outside the supported profile");
                        return;
                    }
                    Unsupported(ins, "rsp-write-dynamic", "lea into RSP from a non-constant address");
                    return;
                }
                if (m == "and" && ops.Length == 2 && TryImmediate(ops[0], out imm))
                {
                    if (imm < 0 && imm >= -(1L << 16) && ((-imm) & (-imm - 1)) == 0)
                    {
                        ins.Kind = InsnKind.RspAlign;
                        ins.AlignSlack = -imm - 1;
                        return;
                    }
                    Unsupported(ins, "rsp-alignment-unsupported", "and mask " + ops[0] + " is not a power-of-two alignment up to 64 KiB");
                    return;
                }
                if ((m == "mov" || m == "movq") && ops.Length == 2 && IsRegister(ops[0]) && BpRegs.Contains(ops[0]))
                {
                    Unsupported(ins, "frame-pointer-rsp-restore", "RSP restored from RBP is outside the supported profile");
                    return;
                }
                Unsupported(ins, "rsp-write-dynamic", m + " writes RSP with a value the gate cannot bound (dynamic allocation, alloca or stack switch)");
                return;
            }

            ins.Kind = InsnKind.Normal;
            long minTouch = long.MaxValue;
            foreach (string op in ops)
            {
                MemOperand mem = ParseMem(op);
                if (mem == null || mem.Base != "%rsp") continue;
                if (m == "lea")
                {
                    if (mem.Index == null && mem.Disp < 0)
                    {
                        Unsupported(ins, "pointer-below-rsp", "computes a stack pointer below RSP");
                        return;
                    }
                    continue;
                }
                if (mem.Segment != null || NoAccess(m) || ins.Masked) continue;
                if (mem.Index != null) continue;  // data-dependent address: not a provable touch
                if (mem.Disp < 0)
                {
                    Unsupported(ins, "access-below-rsp", "accesses the stack below RSP (red zone)");
                    return;
                }
                if (mem.Disp < minTouch) minTouch = mem.Disp;
            }
            if (minTouch != long.MaxValue) { ins.HasTouch = true; ins.TouchDisp = minTouch; }
        }

        // ------------------------------------------------------------------ loader rebase model

        // Exact model of kernel/native_elf_rebase.h rebase_static_absolute_words()
        // over the executable span. Since CPU7D4 the loader never scans bytes an
        // earlier rebase rewrote, so every decision depends on file bytes only and
        // every window here is a field the loader rewrites for any load address
        // (tests/native_elf_rebase_test.cpp cross-checks this against the kernel
        // implementation).

        static bool LoaderPrefix(byte p)
        {
            return p == 0xF0 || p == 0xF2 || p == 0xF3 || p == 0x2E || p == 0x36 || p == 0x3E ||
                p == 0x26 || p == 0x64 || p == 0x65 || p == 0x66 || p == 0x67 || (p >= 0x40 && p <= 0x4F);
        }

        static bool LoaderOpcodeHasModrm(byte op)
        {
            switch (op)
            {
                case 0x00: case 0x01: case 0x02: case 0x03: case 0x08: case 0x09: case 0x0A: case 0x0B:
                case 0x10: case 0x11: case 0x12: case 0x13: case 0x18: case 0x19: case 0x1A: case 0x1B:
                case 0x20: case 0x21: case 0x22: case 0x23: case 0x28: case 0x29: case 0x2A: case 0x2B:
                case 0x30: case 0x31: case 0x32: case 0x33: case 0x38: case 0x39: case 0x3A: case 0x3B:
                case 0x62: case 0x63: case 0x69: case 0x6B: case 0x80: case 0x81: case 0x82: case 0x83:
                case 0x84: case 0x85: case 0x86: case 0x87: case 0x88: case 0x89: case 0x8A: case 0x8B:
                case 0x8C: case 0x8D: case 0x8E: case 0x8F: case 0xC0: case 0xC1: case 0xC6: case 0xC7:
                case 0xD0: case 0xD1: case 0xD2: case 0xD3: case 0xD8: case 0xD9: case 0xDA: case 0xDB:
                case 0xDC: case 0xDD: case 0xDE: case 0xDF: case 0xF6: case 0xF7: case 0xFE: case 0xFF:
                    return true;
                default:
                    return false;
            }
        }

        static bool LoaderTwoByteHasModrm(byte op)
        {
            if ((op >= 0x10 && op <= 0x17) || (op >= 0x28 && op <= 0x2F) || (op >= 0x40 && op <= 0x4F) ||
                (op >= 0x50 && op <= 0x6F) || (op >= 0x70 && op <= 0x7F) || (op >= 0x90 && op <= 0x9F)) return true;
            switch (op)
            {
                case 0xA3: case 0xA4: case 0xA5: case 0xAB: case 0xAF: case 0xB0: case 0xB1: case 0xB3: case 0xB6:
                case 0xB7: case 0xBA: case 0xBB: case 0xBC: case 0xBD: case 0xBE: case 0xBF: case 0xC0: case 0xC1:
                case 0xC7: case 0xD0: case 0xD1: case 0xD2: case 0xD3: case 0xE6: case 0xE7:
                    return true;
                default:
                    return false;
            }
        }

        static bool LoaderDisp32Offset(byte[] b, long offset, long end, out long disp)
        {
            disp = 0;
            long cursor = offset;
            int prefixes = 0;
            while (cursor < end && prefixes < 6 && LoaderPrefix(b[cursor])) { ++cursor; ++prefixes; }
            if (cursor >= end) return false;
            byte op = b[cursor++];
            if (op == 0x0F)
            {
                if (cursor >= end) return false;
                byte ext = b[cursor++];
                if (ext == 0x38 || ext == 0x3A)
                {
                    if (cursor >= end) return false;
                    ++cursor;
                }
                else if (!LoaderTwoByteHasModrm(ext)) return false;
            }
            else if (!LoaderOpcodeHasModrm(op)) return false;
            if (cursor + 6 > end) return false;
            if ((b[cursor] & 0xC7) != 0x04 || (b[cursor + 1] & 0x07) != 0x05) return false;
            disp = cursor + 2;
            return true;
        }

        static bool AnyMarked(bool[] marks, long begin, long end)
        {
            for (long k = begin; k < end; ++k) if (marks[k]) return true;
            return false;
        }

        static ulong LittleEndian(byte[] b, long o, int width)
        {
            ulong v = 0;
            for (int k = 0; k < width; ++k) v |= (ulong)b[o + k] << (8 * k);
            return v;
        }

        public static List<Window> ModelLoaderRebase(byte[] file, List<LoadSegment> loads)
        {
            ulong min, max, xMin, xMax, wMin, wMax, roMin, roMax;
            LoaderRanges(loads, out min, out max, out xMin, out xMax, out wMin, out wMax, out roMin, out roMax);
            List<Window> windows = new List<Window>();
            long size = (long)(xMax - xMin);
            byte[] img = new byte[size];
            bool[] rewritten = new bool[size];
            foreach (LoadSegment s in loads)
            {
                for (ulong k = 0; k < s.FileSize; ++k)
                {
                    ulong va = s.VAddr + k;
                    if (va >= xMin && va < xMax) img[va - xMin] = file[s.Offset + k];
                }
            }

            for (long o = 0; o + 10 <= size; ++o)
            {
                if ((img[o] & 0xF8) != 0x48 || img[o + 1] < 0xB8 || img[o + 1] > 0xBF) continue;
                if (AnyMarked(rewritten, o, o + 10)) continue;
                ulong v = LittleEndian(img, o + 2, 8);
                if (v < min || v >= max) continue;
                Window w = new Window();
                w.VAddr = xMin + (ulong)(o + 2); w.Length = 8; w.Pass = 1; w.Origin = xMin + (ulong)o;
                windows.Add(w);
                for (long k = o + 2; k < o + 10; ++k) rewritten[k] = true;
            }

            long last = -1;
            for (long o = 0; o < size; ++o)
            {
                long d;
                if (!LoaderDisp32Offset(img, o, size, out d)) continue;
                if (d == last) continue;
                if (AnyMarked(rewritten, o, d + 4)) continue;
                last = d;
                ulong v = LittleEndian(img, d, 4);
                if (v < min || v >= max) continue;
                Window w = new Window();
                w.VAddr = xMin + (ulong)d; w.Length = 4; w.Pass = 2; w.Origin = xMin + (ulong)o;
                windows.Add(w);
                for (long k = d; k < d + 4; ++k) rewritten[k] = true;
            }
            return windows;
        }

        static string NormalizeNumbers(string text)
        {
            return NumberRegex.Replace(text, "#");
        }

        // ------------------------------------------------------------------ analysis

        static void Analyze(byte[] bytes, List<LoadSegment> loads, ulong entry, string objdump, string work, Policy policy, Result r)
        {
            List<Instruction> insns = new List<Instruction>();
            List<LoadSegment> xsegs = new List<LoadSegment>();
            foreach (LoadSegment s in loads) if (s.Executable) xsegs.Add(s);
            xsegs.Sort(delegate (LoadSegment a, LoadSegment b) { return a.VAddr.CompareTo(b.VAddr); });
            r.ExecutableSegments = xsegs.Count;

            Dictionary<int, byte[]> segBytes = new Dictionary<int, byte[]>();
            foreach (LoadSegment s in xsegs)
            {
                byte[] code = new byte[s.FileSize];
                Array.Copy(bytes, (long)s.Offset, code, 0, (long)s.FileSize);
                segBytes[s.Index] = code;
                r.ExecutableBytes += (long)s.FileSize;
                string err = Disassemble(objdump, work, "seg" + s.Index, code, s.VAddr, s.Index, insns);
                if (err != null) { Add(r, "disassembly-failed", s.VAddr, (long)s.Offset, null, err); return; }
            }
            r.Instructions = insns.Count;

            Dictionary<ulong, int> at = new Dictionary<ulong, int>();
            for (int i = 0; i < insns.Count; ++i) at[insns[i].Address] = i;
            foreach (Instruction ins in insns) Classify(ins);
            if (!at.ContainsKey(entry)) Add(r, "elf-entry", entry, -1, null, "e_entry is not an instruction boundary");

            Func<ulong, long> fileOffset = delegate (ulong va)
            {
                foreach (LoadSegment s in loads)
                    if (va >= s.VAddr && va - s.VAddr < s.FileSize) return (long)(s.Offset + (va - s.VAddr));
                return -1;
            };

            // Direct branch targets must be instruction boundaries.
            HashSet<ulong> directTargets = new HashSet<ulong>();
            foreach (Instruction ins in insns)
            {
                if (ins.Kind == InsnKind.Call || ins.Kind == InsnKind.Jump || ins.Kind == InsnKind.CondJump)
                {
                    if (!at.ContainsKey(ins.Target))
                        Add(r, "branch-target-invalid", ins.Address, fileOffset(ins.Address), ins.Text,
                            "target 0x" + ins.Target.ToString("x") + " is not an instruction boundary in an executable segment");
                    else directTargets.Add(ins.Target);
                }
            }

            // Loader rebase windows over executable bytes.
            List<Window> windows = ModelLoaderRebase(bytes, loads);
            List<Window> codeWindows = new List<Window>();
            foreach (Window w in windows)
            {
                foreach (LoadSegment s in xsegs)
                {
                    if (w.VAddr < s.VAddr + s.FileSize && s.VAddr < w.VAddr + (ulong)w.Length)
                    {
                        codeWindows.Add(w);
                        break;
                    }
                }
            }
            r.LoaderWindows = codeWindows.Count;
            r.Windows = windows;
            CheckWindows(insns, at, codeWindows, xsegs, segBytes, objdump, work, r, fileOffset);

            // Jump tables.
            foreach (Instruction ins in insns)
            {
                if (ins.Kind == InsnKind.IndirectJump) ++r.IndirectJumps;
                if (ins.Kind == InsnKind.IndirectCall) ++r.IndirectCalls;
            }
            for (int i = 0; i < insns.Count; ++i)
            {
                if (insns[i].Kind != InsnKind.IndirectJump) continue;
                List<ulong> targets = ResolveJumpTable(insns, i, at, directTargets, bytes, loads, windows);
                if (targets != null) { insns[i].TableTargets = targets; ++r.ResolvedJumpTables; }
                else ++r.UnresolvedIndirectJumps;
            }

            // Fall-through off a segment.
            for (int i = 0; i < insns.Count; ++i)
            {
                Instruction ins = insns[i];
                if (!FallsThrough(ins.Kind)) continue;
                if (!at.ContainsKey(ins.Address + (ulong)ins.Length))
                    Add(r, "falls-off-executable-segment", ins.Address, fileOffset(ins.Address), ins.Text, "execution continues past the end of the executable segment");
            }

            Dataflow(insns, at, policy, r, fileOffset);
        }

        static bool FallsThrough(InsnKind k)
        {
            return k == InsnKind.Normal || k == InsnKind.RspAdjust || k == InsnKind.RspAlign || k == InsnKind.Push ||
                k == InsnKind.Pop || k == InsnKind.Call || k == InsnKind.IndirectCall || k == InsnKind.CondJump;
        }

        static void CheckWindows(List<Instruction> insns, Dictionary<ulong, int> at, List<Window> windows, List<LoadSegment> xsegs,
                                 Dictionary<int, byte[]> segBytes, string objdump, string work, Result r, Func<ulong, long> fileOffset)
        {
            if (windows.Count == 0) return;
            // Locate the instruction(s) each window touches.
            List<ulong> starts = new List<ulong>(at.Keys);
            starts.Sort();
            HashSet<int> windowed = new HashSet<int>();
            HashSet<string> reported = new HashSet<string>();
            foreach (Window w in windows)
            {
                int first = -1, last = -1;
                bool outside = false;
                for (ulong va = w.VAddr; va < w.VAddr + (ulong)w.Length; ++va)
                {
                    int idx = Containing(insns, starts, at, va);
                    if (idx < 0) { outside = true; continue; }
                    if (first < 0) first = idx;
                    last = idx;
                }
                string kind = "pass-" + w.Pass + " window 0x" + w.VAddr.ToString("x") + "+" + w.Length;
                if (first < 0) continue;
                Instruction ins = insns[first];
                if (outside || first != last)
                {
                    if (reported.Add("spans:" + ins.Address.ToString("x"))) Add(r, "loader-rebase-spans-instructions", ins.Address, fileOffset(ins.Address), ins.Text,
                        kind + " (scan origin 0x" + w.Origin.ToString("x") + ") crosses an instruction or segment boundary; the loaded code would differ structurally from the inspected code");
                    continue;
                }
                bool allowed = false;
                if (ins.Kind == InsnKind.Normal && !ins.UsesStackPointer && !ins.HasTouch) allowed = true;
                if ((ins.Kind == InsnKind.IndirectJump || ins.Kind == InsnKind.IndirectCall) && !ins.UsesStackPointer && ins.Operands.Length == 1)
                {
                    MemOperand mem = ParseMem(ins.Operands[0].TrimStart('*'));
                    if (mem != null && mem.Base == null) allowed = true;
                }
                if (ins.Kind == InsnKind.Push && ins.Operands.Length == 1 && ins.Operands[0].StartsWith("$", StringComparison.Ordinal)) allowed = true;
                if (!allowed)
                {
                    if (reported.Add("stack:" + ins.Address.ToString("x"))) Add(r, "loader-rebase-in-stack-instruction", ins.Address, fileOffset(ins.Address), ins.Text,
                        kind + " (scan origin 0x" + w.Origin.ToString("x") + ") lies in a stack-relevant or control-transfer instruction");
                    continue;
                }
                windowed.Add(first);
            }

            // The rewritten bytes must be operand values only: decoding with the
            // windows set to all-zero and all-one bytes must give the same
            // instructions, differing only in numeric operand values.
            foreach (byte fill in new byte[] { 0x00, 0xFF })
            {
                List<Instruction> mutated = new List<Instruction>();
                foreach (LoadSegment s in xsegs)
                {
                    byte[] copy = (byte[])segBytes[s.Index].Clone();
                    foreach (Window w in windows)
                        for (ulong va = w.VAddr; va < w.VAddr + (ulong)w.Length; ++va)
                            if (va >= s.VAddr && va < s.VAddr + s.FileSize) copy[va - s.VAddr] = fill;
                    string err = Disassemble(objdump, work, "mut" + fill.ToString("x2") + "-" + s.Index, copy, s.VAddr, s.Index, mutated);
                    if (err != null) { Add(r, "loader-rebase-alters-instruction", s.VAddr, (long)s.Offset, null, "re-decoding with rebased operand values failed: " + err); return; }
                }
                if (mutated.Count != insns.Count)
                {
                    Add(r, "loader-rebase-alters-instruction", 0, -1, null, "re-decoding with rebased operand values changes the instruction count (" + insns.Count + " -> " + mutated.Count + ")");
                    return;
                }
                for (int i = 0; i < insns.Count; ++i)
                {
                    Instruction a = insns[i], b = mutated[i];
                    bool same = a.Address == b.Address && a.Length == b.Length;
                    if (same)
                    {
                        if (windowed.Contains(i)) same = NormalizeNumbers(a.Text) == NormalizeNumbers(b.Text);
                        else same = a.Text == b.Text;
                    }
                    if (!same)
                    {
                        Add(r, "loader-rebase-alters-instruction", a.Address, fileOffset(a.Address), a.Text,
                            "with rebased bytes 0x" + fill.ToString("x2") + " it decodes as [" + b.Text + "] length " + b.Length);
                        return;
                    }
                }
            }
        }

        static int Containing(List<Instruction> insns, List<ulong> starts, Dictionary<ulong, int> at, ulong va)
        {
            int lo = 0, hi = starts.Count - 1, best = -1;
            while (lo <= hi)
            {
                int mid = (lo + hi) / 2;
                if (starts[mid] <= va) { best = mid; lo = mid + 1; } else hi = mid - 1;
            }
            if (best < 0) return -1;
            int idx = at[starts[best]];
            Instruction ins = insns[idx];
            return va < ins.Address + (ulong)ins.Length ? idx : -1;
        }

        static List<ulong> ResolveJumpTable(List<Instruction> insns, int i, Dictionary<ulong, int> at, HashSet<ulong> directTargets,
                                            byte[] bytes, List<LoadSegment> loads, List<Window> windows)
        {
            Instruction jmp = insns[i];
            if (jmp.Operands.Length != 1) return null;
            string op = jmp.Operands[0].TrimStart('*');
            MemOperand table = null;
            if (IsRegister(op))
            {
                if (i == 0 || directTargets.Contains(jmp.Address)) return null;
                Instruction prev = insns[i - 1];
                if (prev.Address + (ulong)prev.Length != jmp.Address || prev.Kind != InsnKind.Normal) return null;
                string pm = prev.Mnemonic;
                if ((pm != "mov" && pm != "movq") || prev.Operands.Length != 2 || prev.Operands[1] != op || prev.Prefixes.Length != 0) return null;
                if (!op.StartsWith("%r", StringComparison.Ordinal) || op.EndsWith("d", StringComparison.Ordinal) ||
                    op.EndsWith("w", StringComparison.Ordinal) || op.EndsWith("b", StringComparison.Ordinal)) return null;
                table = ParseMem(prev.Operands[0]);
            }
            else table = ParseMem(op);
            if (table == null || table.Base != null || table.Index == null || table.Scale != 8 || table.Segment != null || !table.HasDisp) return null;
            ulong t = unchecked((ulong)table.Disp);
            if ((t & 7ul) != 0) return null;
            LoadSegment seg = null;
            foreach (LoadSegment s in loads)
                if (!s.Executable && !s.Writable && t >= s.VAddr && t - s.VAddr < s.FileSize) seg = s;
            if (seg == null) return null;
            List<ulong> targets = new List<ulong>();
            for (ulong e = t; e + 8 <= seg.VAddr + seg.FileSize; e += 8)
            {
                bool hit = false;
                foreach (Window w in windows)
                    if (e < w.VAddr + (ulong)w.Length && w.VAddr < e + 8) hit = true;
                if (hit) break;
                ulong v = U64(bytes, seg.Offset + (e - seg.VAddr));
                if (!at.ContainsKey(v)) break;
                targets.Add(v);
            }
            return targets.Count > 0 ? targets : null;
        }

        static void Dataflow(List<Instruction> insns, Dictionary<ulong, int> at, Policy policy, Result r, Func<ulong, long> fileOffset)
        {
            long limit = policy.MaxGapBytes;
            long high = limit * 4;
            int n = insns.Count;
            long[] state = new long[n];
            int[] raises = new int[n];
            bool[] queued = new bool[n];
            Queue<int> work = new Queue<int>();
            long seed = 0;
            for (int i = 0; i < n; ++i) { state[i] = seed; queued[i] = true; work.Enqueue(i); }

            Action<int, long> push = delegate (int idx, long u)
            {
                if (u < GapLow) u = GapLow;
                if (u > high) u = high;
                if (u <= state[idx]) return;
                if (++raises[idx] > WideningLimit) u = high;
                state[idx] = u;
                if (!queued[idx]) { queued[idx] = true; work.Enqueue(idx); }
            };

            int passes = 0;
            while (true)
            {
                ++passes;
                while (work.Count > 0)
                {
                    int i = work.Dequeue();
                    queued[i] = false;
                    Transfer(insns, i, state[i], at, limit, null, push, null);
                }
                // Indirect-entry level: the largest gap at any unresolved indirect jump.
                long j = 0;
                for (int i = 0; i < n; ++i)
                {
                    Instruction ins = insns[i];
                    if (ins.Kind != InsnKind.IndirectJump || ins.TableTargets != null) continue;
                    long u = state[i];
                    if (ins.HasTouch) u = Math.Min(u, ins.TouchDisp);
                    if (u > j) j = u;
                }
                if (j <= seed) break;
                seed = j;
                for (int i = 0; i < n; ++i) push(i, seed);
                if (passes > 64) break;
            }
            r.FixpointPasses = passes;
            r.IndirectEntryGap = seed;

            // Reporting pass over the converged states.
            Dictionary<string, bool> seen = new Dictionary<string, bool>();
            for (int i = 0; i < n; ++i)
            {
                Instruction ins = insns[i];
                if (ins.Kind == InsnKind.Unsupported)
                {
                    Add(r, ins.UnsupportedRule, ins.Address, fileOffset(ins.Address), ins.Text, ins.UnsupportedDetail);
                    continue;
                }
                if (ins.Kind == InsnKind.RspAdjust && ins.Delta < 0 && -ins.Delta > r.LargestSingleDescent)
                {
                    r.LargestSingleDescent = -ins.Delta;
                    r.LargestSingleDescentAddress = ins.Address;
                }
                Transfer(insns, i, state[i], at, limit, delegate (long gap, string what)
                {
                    if (gap > r.MaxGapObserved) { r.MaxGapObserved = gap; r.MaxGapAddress = ins.Address; }
                    if (gap >= limit)
                    {
                        string key = ins.Address.ToString("x");
                        if (seen.ContainsKey(key)) return;
                        seen[key] = true;
                        Add(r, "stack-gap-limit", ins.Address, fileOffset(ins.Address), ins.Text,
                            what + " leaves RSP " + (gap >= high ? (">= " + high) : gap.ToString()) + " bytes below the lowest stack address proven touched; policy limit is < " + limit +
                            " (guard " + policy.GuardBytes + ", exception frame " + policy.InterruptFrameBytes + ")" +
                            (state[i] > 0 && r.IndirectEntryGap > 0 && state[i] <= r.IndirectEntryGap ? "; entry gap includes the indirect-entry level " + r.IndirectEntryGap : ""));
                    }
                }, delegate (int idx, long u) { }, null);
            }
        }

        // Applies one instruction to the incoming gap. `check` sees each gap
        // the instruction creates; `edge` receives successor states.
        static void Transfer(List<Instruction> insns, int i, long u, Dictionary<ulong, int> at, long limit,
                             Action<long, string> check, Action<int, long> edge, object unused)
        {
            Instruction ins = insns[i];
            int next = -1;
            int ni;
            if (at.TryGetValue(ins.Address + (ulong)ins.Length, out ni)) next = ni;
            if (ins.HasTouch) u = Math.Min(u, ins.TouchDisp);
            switch (ins.Kind)
            {
                case InsnKind.Normal:
                    if (next >= 0) edge(next, u);
                    break;
                case InsnKind.RspAdjust:
                    u -= ins.Delta;
                    if (ins.Delta < 0 && check != null) check(u, "RSP descent of " + (-ins.Delta) + " bytes");
                    if (next >= 0) edge(next, u);
                    break;
                case InsnKind.RspAlign:
                    u += ins.AlignSlack;
                    if (check != null) check(u, "RSP alignment (up to " + ins.AlignSlack + " bytes)");
                    if (next >= 0) edge(next, u);
                    break;
                case InsnKind.Push:
                    u += 8;
                    if (check != null) check(u, "push");
                    u = Math.Min(u, 0);
                    if (next >= 0) edge(next, u);
                    break;
                case InsnKind.Pop:
                    u = Math.Min(u, 0) - 8;
                    if (next >= 0) edge(next, u);
                    break;
                case InsnKind.Call:
                case InsnKind.IndirectCall:
                {
                    long pushed = u + 8;
                    if (check != null) check(pushed, "call (return address push)");
                    int target;
                    if (ins.Kind == InsnKind.Call && at.TryGetValue(ins.Target, out target)) edge(target, Math.Min(pushed, 0));
                    if (next >= 0) edge(next, Math.Min(u, -8));
                    break;
                }
                case InsnKind.Jump:
                {
                    int target;
                    if (at.TryGetValue(ins.Target, out target)) edge(target, u);
                    break;
                }
                case InsnKind.CondJump:
                {
                    int target;
                    if (at.TryGetValue(ins.Target, out target)) edge(target, u);
                    if (next >= 0) edge(next, u);
                    break;
                }
                case InsnKind.IndirectJump:
                    if (ins.TableTargets != null)
                    {
                        foreach (ulong tv in ins.TableTargets)
                        {
                            int target;
                            if (at.TryGetValue(tv, out target)) edge(target, u);
                        }
                    }
                    break;
                default:
                    break;
            }
        }
    }
}
