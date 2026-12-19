# Protected launch and process lifecycle

The kernel selects a policy for the exact application ID. The launch driver
hashes the authenticated snapshot and checks the canonical manifest against
the policy. The policy contract clears the output grant on failure. Grants
are copied into each process record and are never inherited.

Process identity consists of a task ID and a generation. The record holds
the application ID, owner, effective grants, state, owned handle count,
terminal reason and cleanup status. The kernel-only query and cancellation
checks require the matching owner and generation. A repeated cancellation
request is rejected. Reaped records can be inspected until the slot is
reused, at which point the old generation is invalid.

Resource handles retain their own task ID and generation. Service access
checks the active address space and the process grant. A process record
does not confer access to another process's handles. The existing off-stack
reaper closes only the retiring task's handles and releases its mappings
before marking cleanup complete. Failed cleanup retains ownership.

The current driver runs at most two protected tasks on one CPU. Its
cancellation qualification uses the existing scheduler handoff for the
first task and preserves the second task. The process contract is
kernel-internal and does not expose a user-facing process management ABI.
