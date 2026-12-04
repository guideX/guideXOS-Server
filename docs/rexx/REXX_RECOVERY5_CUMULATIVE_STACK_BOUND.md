# RECOVERY5 cumulative stack bound

**Result:** no complete cumulative upper bound was established. The 1 MiB private stack remains a provisional capacity, not a qualified budget.

## Measured frames

The fresh integration build used x86_64-w64-mingw32 GCC/G++ 15.2.0, -O2, freestanding AMD64 flags, and GCC .su/.ci reports. All 14 REXX .su files match the RECOVERY4 reports byte-for-byte. The largest REXX-defined static frames are:

| Function | Bytes |
| --- | ---: |
| rexx_compiler_compile | 6,368 |
| rexx_decimal_multiply | 6,368 |
| rexx_decimal_add | 5,392 |
| rexx_cli_execute_source | 5,344 |
| decimal_integer_operation | 3,424 |
| binary_decimal | 2,400 |
| rexx_decimal_power | 2,288 |
| rexx_builtin_random | 2,272 |
| rexx_decimal_divide | 1,760 |
| compare_values | 1,744 |

The reports account for static frames in these translation units; they do not bound dynamic callback targets or lower-level services. The largest frame exceeds one 4 KiB page. With stack probing disabled, a frame allocation can cross a page boundary without a compiler-generated probe.

## Interpreter recursion dimensions

Source guards reject before entering the next bounded level:

| Dimension | Source ceiling | Meaning |
| --- | ---: | --- |
| Parser nesting | 128 | Recursive parse/destruction paths |
| Compiler nesting | 128 | Expression, clause, and loop compilation paths |
| VM routine depth | 64 | Routine call-frame depth |
| VM DO depth | 64 | Active DO frame depth |
| VM INTERPRET depth | 16 | Nested dynamic source execution |

Parser/compiler source construction completes before VM execution; these maxima are phase-separated and must not all be added as if simultaneously live. The VM mostly executes bytecode iteratively, while routine and INTERPRET work can call back into compilation or execution paths.

RECOVERY3 reported seven recursive SCC groups and a longest collapsed CLI path envelope of 110,272 bytes. Its method multiplied the measured frames in each recursive SCC by the applicable source ceiling, collapsed the SCC graph, and selected the longest entry path. The seven group contributions were 10,240; 14,336; 26,624; 30,720; 45,056; 57,344; and 10,240 bytes. They are not all summed together; the reported 110,272 is the longest collapsed path. RECOVERY5 confirms unchanged parser/compiler/VM .su reports against the prior integration record, but does not independently recreate the full SCC path traversal. Retain 110,272 only as a prior internal estimate, not a certified maximum.

## Nominal capacity arithmetic

The helper allocates 1,048,576 bytes for the private stack, plus a 64-byte low canary and up to 15 alignment bytes. Subtracting the prior internal envelope gives 938,304 bytes of nominal difference; capacity is about 9.51 times the estimate. That difference is not usable safety margin because the envelope omits or does not close:

- caller shell and private-stack wrapper frames on the original kernel stack;
- assembly return address and 32-byte Microsoft x64 shadow area;
- VFS, allocator, console/output, and other kernel service callees;
- configurable callback implementations and callback-induced reentry;
- process-global operation registration and SMP interaction;
- asynchronous exception entry while executing at CPL0;
- a preventive boundary or remaining-stack check.

The previous hosted high-water observations were 13,712 bytes for the CLI callback case and 80,704 bytes during deep error unwind. They are finite observations, not maximum-stack bounds; RECOVERY5 did not repeat the private-stack high-water harness.

## Cumulative-bound decision

No reviewed path combines a proven recursive interpreter maximum, every concrete callback and downstream service, switch/ABI costs, and asynchronous entry with a defined reserve. The 110,272 figure and the 938,304 arithmetic must not be described as the stack margin. Execution stays disabled.
