# IA64-RECOVERY7 systemd journal diagnostics

**Outcome B — `IA64_RECOVERY7_FAILURE_BOUNDARY_NARROWED`.** The single approved root journal command completed. The current boot records a successful root session and user manager start. The earlier launch hang remains unexplained.

## Repository and scope

The starting branch was `IA64_SUPPORT` at `4c619298bcb18a584f818f5ea7ccd6262cf8a00c`, two commits ahead and zero behind the local `origin/IA64_SUPPORT` reference. No fetch was performed. The pre-existing untracked `docs/IA64_REPOSITORY_RESTORATION_RECOVERY1.md` and historical evidence and caches were preserved. The final HEAD is the local commit containing this report, the support update and the bounded supervisor. Its full SHA is recorded in the local RECOVERY7 evidence file `repository-final.json` and is available with `git rev-parse HEAD`.

## Earlier warning and trace

RECOVERY6 records the separately supplied manual warning `Failed to start the systemd user session for 'root'`. The original full console line, timestamp, time zone, exit status and error code were not retained in the report. Its originating process and instance cannot be established from that manual record. WSL 2.7.11's Linux init code can print a localized systemd-session warning to stderr after a failed login-session transaction. The code then continues toward command execution. That is a possible origin for the manual warning.

The preserved RECOVERY6 `events-lr.xml`, `wsl-events.json`, `summary.txt`, `supervisor.log`, and probe output contain no matching user-session warning. The trace was recorded at `D:\dev\IA64_RECOVERY6_EVIDENCE\20261220-163036-0054e3b9bc6343a58cac4e59fc6c40fc`. The provider `Microsoft.Windows.Lxss.Manager` associated Ubuntu-24.04 with instance `{ea1e83f0-97b5-416a-b6df-7ad9c047f031}`. The client started at 2026-12-20 16:32:05.297 UTC−08:00. The host sent `LxInitMessageInitialize` at 16:32:19.310819, with no matching initialization reply or requested process-creation acknowledgment captured before the timeout. The zero activity IDs do not establish a unique client association. The manual warning cannot be placed before or after this launch. No HRESULT is attributable to it. The other recorded configuration-file and connectivity errors are separate events.

The unobserved interval remains between the guest receiving initialization configuration and the host receiving its response, followed by session leader acquisition, process creation and acknowledgment. The trace alone does not establish which operation waited.

## Configuration and implementation

Microsoft documents `[boot] systemd=true` in `/etc/wsl.conf` and describes WSL launching systemd as PID 1 and waiting for running or degraded state. The returned journal shows `systemd[1]`, logind and user units in the current boot, supporting effective systemd enablement. The exact installed `/etc/wsl.conf` and earlier boot configuration were not independently read.

In the [WSL 2.7.11 init implementation](https://github.com/microsoft/WSL/blob/2.7.11/src/linux/init/init.cpp#L628-L655), when the systemd init PID is present, process setup requests a login session before selecting the supplied executable. A false result prints the warning and execution can continue. The [session handler](https://github.com/microsoft/WSL/blob/2.7.11/src/linux/init/config.cpp#L2509-L2588) forks `/bin/login -f <user>`, caches sessions by UID, and polls `systemctl is-active user@<uid>.service` at 250 ms intervals when the configured timeout is positive. A failed unit or timeout returns false. The [default timeout](https://github.com/microsoft/WSL/blob/2.7.11/src/linux/init/WslDistributionConfig.h#L55-L56) is 10,000 ms and [boot.initTimeout](https://github.com/microsoft/WSL/blob/2.7.11/src/linux/init/WslDistributionConfig.cpp#L48-L50) can override it. A nonpositive timeout skips this polling. These limits do not bound all host/guest operations or prove that the earlier request reached this code.

The [boot wait](https://github.com/microsoft/WSL/blob/2.7.11/src/linux/init/init.cpp#L3205-L3245) polls for running or degraded systemd state at 250 ms intervals when the timeout is positive. A timeout is logged and the function returns. The same configured timeout also controls the user-session polling described above.

The [host initialization code](https://github.com/microsoft/WSL/blob/2.7.11/src/windows/service/exe/WslCoreInstance.cpp#L328-L393) sends configuration and receives its reply before marking the instance initialized. Its [process path](https://github.com/microsoft/WSL/blob/2.7.11/src/windows/service/exe/WslCoreInstance.cpp#L192-L213) obtains the session leader and sends a create-process transaction. PAM login and systemd-user, logind, `user-runtime-dir@0.service`, `user@0.service` and the interop channel can participate. Unit activation is not an unconditional prerequisite for execution after a returned false result.

References also include [Microsoft systemd documentation](https://learn.microsoft.com/en-us/windows/wsl/systemd), [WSL technical documentation](https://github.com/microsoft/WSL/blob/master/doc/docs/technical-documentation/systemd.md) and the [journalctl manual](https://www.freedesktop.org/software/systemd/man/latest/journalctl.html). Ubuntu Noble's [systemd package file list](https://packages.ubuntu.com/noble/amd64/systemd/filelist) includes `/usr/bin/journalctl`. The command's success confirms it was available for this attempt.

## Authorization and execution

The owner explicitly approved one bounded root journal attempt for this phase. No prior phase's approval was reused. Windows build 26300, WSL 2.7.11.0 and kernel 6.18.33.2-2 were recorded. The host distribution listing showed Ubuntu-24.04 Running before launch.

```powershell
wsl.exe --distribution Ubuntu-24.04 --user root --exec /usr/bin/journalctl --boot --no-pager --output=short-iso --lines=250
```

The request reads up to 250 entries for the current boot without a login shell or pager. WSL may initialize or synchronize a session. The supervisor limited the client to 15 seconds, bounded stdout to 512 KiB and stderr to 64 KiB, and would kill only its own process on timeout. One client, PID 3656, ran from 2026-12-22 14:43:39.9396770 to 14:43:45.6182179 UTC−08:00. The monotonic elapsed time was 5.5043503 seconds. Exit code was 0, stderr empty, neither stream truncated, and process exit was confirmed. No retry occurred.

Raw output, preflight and probe records are local at `D:\dev\IA64_RECOVERY7_EVIDENCE\20261222-144339-c34826065cac447c8aef0bef7f857635`. The supervisor is `scripts/ia64-recovery7-journal.ps1`. Earlier recovery reports and their accessible host exports were checked for journal excerpts. No earlier guest journal export was identified.

## Journal findings

The 250 returned entries span December 22, approximately 14:38–14:43 UTC−08:00. Output ordering near the end is not strictly chronological. They do not include the December 20 RECOVERY6 attempt. The current boot cannot establish the earlier boot's unit state.

| Time, UTC−08:00 | Evidence and interpretation |
|---|---|
| 14:38:18–20 | `systemd-logind.service` started and logind reported seat0. |
| 14:38:26–35 | UID 1000's PAM login opened, its runtime directory and user manager started. `session-3.scope` failed with result `resources` for guidex. This is a real session-scope failure for UID 1000, with no recorded link to the earlier root launch. |
| 14:38:58 | Journald renamed and replaced `/var/log/journal/3264c18258a3438188e9f64bece04ab0/user-1000.journal` as corrupted or uncleanly shut down. This indicates a persistent user-journal path existed. Retention of the earlier system journal is unknown. |
| 14:39:00–01 | Multi-user target reached; systemd reported startup in 1min 39.799s. |
| 14:43:42 | `login[1138]` reported missing `pam_lastlog.so` and a faulty module. Subsequent successful login shows this message did not prevent this root session. |
| 14:43:44 | PAM opened root UID 0; logind created session 5, `user-runtime-dir@0.service` finished, `user@0.service` started, and `session-5.scope` started. The user manager reported startup in 346 ms. `login[1223]` logged `ROOT LOGIN`. |

The root events coincide with the approved command's launch interval and its successful return. They support successful root-session handling on this attempt. The UID 1000 scope failure, journal replacement and repeated WSL Pro agent connection warnings do not establish a causal chain to the RECOVERY6 hang. No root-unit failure is established in the returned excerpt. Missing records cannot exclude an earlier failure.

## Remaining uncertainty and next operation

The earlier host-to-guest initialization response remains unobserved, and the manual warning cannot be correlated to it. A successful command on the later running instance narrows the issue to a state-dependent or earlier startup path. It does not prove a persistent systemd defect. The smallest useful next diagnostic is a separately approved, time-correlated capture of WSL initialization and login-session transactions if the hang recurs, with guest journal timestamps where available.

If live command execution becomes unavailable, consider a separately authorized offline inspection only after identifying the registered VHDX, checking active workloads and distribution state, and arranging a consistent Windows-supported snapshot or backup. Such a plan must establish available disk space, required permissions, snapshot consistency and a read-only inspection environment. The registered base path is `C:\Users\guideX\AppData\Local\wsl\{e5c586a6-69f8-4aec-b3f3-5eccf6d00270}`. No disk was mounted or copied. Persistent system journal retention remains unverified.

No WSL termination, shutdown, restart, service modification, configuration repair, filesystem repair, IA-64 build or IA-64 guest execution occurred. Nothing was pushed.
