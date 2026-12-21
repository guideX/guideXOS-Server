# S22R47 protected application qualification

Outcome `S22R47_PROTECTED_APPLICATION_MIGRATION_ACCEPTED`

The selected application is Calculator. Production continues through the desktop AppManager Calculator route. The diagnostic profile launches the pinned protected Calculator with F11.

## Build identity

The diagnostic source was clean at `4748f0b716739850a4a098317a6a9e9a856632d6`. The default-off build was clean at `ffb855d6c6dae682b50a1cf1ea3eef8ac64fec46`. The intervening diagnostic change corrects probe selection. Subsequent changes affect guest checks, documentation and evidence only.

The qualified ISO SHA-256 is `ccc21040aa32184993d5e946a4d93155f69c48ac54ab3bc823a5d0491b669aca`.

The Calculator ELF SHA-256 is `4ddac04ac4d002c3406a8918af7825d64a065159b52d92b3c9a0c1a7060b8a5d` and its size is 8208 bytes. Both build receipts report clean source. The default kernel flags contain only the public preview security profile. The diagnostic build enables the protected window and Calculator profiles. The ISO boot image, all 16 FAT files and the embedded ELF were verified. Kernel and loader hashes are in [build verification](evidence/s22r47/build-verification.json).

## Managed guest evidence

Both profiles used QAC 2.0 reservations with one CPU. FXSAVE reservation `f451ee4eb0a9418bb29d2d4f24329dc3` and XSAVE reservation `38a07030657845abb6036718f4890489` exited with code 0 and were released. The source data image remained unchanged. The final QAC census showed zero QEMU processes and zero managed, queued or blocked sessions.

| Gate | FXSAVE and XSAVE observations |
| --- | --- |
| A | F11 produced desktop-launch=PASS, authorized launch and window creation. |
| B | Launch authenticated the pinned ELF and created private mappings. The Calculator guard fault recorded CS 0x23 and CR2 0x7f8000002000, confirming CPL3. |
| C | Keyboard 2 + 3 = matched the independently entered 5. Screenshots capture the result. |
| D | Keyboard events changed the displayed value. Mouse button input produced the same 5 result. |
| E | The second window moved across the first. The moved screenshot and subsequent survivor input show the exposed window remained usable. |
| F | File Explorer mouse selection and keyboard navigation passed after focus changes. Refocusing Calculator restored keyboard input. |
| G | Two windows had distinct task owners. The second changed to 8 while the first remained live. Cross-owner lookup was denied. |
| H | The kernel probe on the live Calculator caller denied an ungranted window request, resource open and a guard-page upload. The Calculator did not issue these negative requests itself. |
| I | Titlebar cancellation reaped its owner. A separate guard fault reaped the faulting task and the survivor accepted new input. |
| J | Q closed normally. A subsequent F11 launch and close succeeded. |
| K | Desktop interaction continued and PIT heartbeat ticks advanced in both profiles. |
| L | All zero-process reaping snapshots matched their preceding baselines. Each profile recorded three baseline restorations and eight accounting snapshots. The initial baseline had 4096 free frames and zero invalid frees. Legacy desktop allocations were included in later baselines. |

The [guest verification](evidence/s22r47/guest-verification.json) contains numeric snapshots and original screenshot hashes. Each profile has a serial excerpt, PNG previews and a preview manifest. Full serial, QMP, QAC logs and original PPM screenshots are retained in `D:/CodexArtifacts/S22R47/fxsave-v2` and `D:/CodexArtifacts/S22R47/xsave-v2`.

## Hosted checks

All 18 hosted regression checks passed. The pinned Calculator executed in Unicorn against a bounded window model for arithmetic, signed results, limits, keyboard, mouse, independent ownership, denied grants, invalid bounds, allocation failure and fault cleanup. The prior tally fixture also passed. Hosted results are in [hosted results](evidence/s22r47/hosted-results.json). The live guest checks cover actual allocation, composition and teardown.

## Qualification scope

The migration supports signed integer arithmetic from -999 to 999. Division truncates toward zero. Overflow and division by zero clear the display. Decimal arithmetic remains on the production route. The diagnostic profile is default off. Arbitrary ELF admission, dynamic linking, general TLS and SMP remain outside the supported contract.
