# S22R51 protected Notepad qualification after QAC Recovery 4

**Notepad acceptance passed for the preserved diagnostic ISO and clean-shutdown persistence contract.**

The R3/R4 ISO SHA-256 is a81e84fa9696cf5911b2fc57cb553483de5453687001b7e2f70dccf7c71f07a5. All 114 R3 release inventory entries matched. The R4 recovery bundle also matched its recorded SHA-256 and verified with complete history. No Notepad source or executable was changed.

The QAC correction retained live ownership through history rotation. Four fresh acceptance reservations ran on the corrected coordinator. Every sampled ownership check reported the matching child as managed with no degraded state. Each QAC client exited 0 and each reservation reached Released.

| Boot | Reservation | Healthy samples | Document SHA-256 |
| --- | --- | ---: | --- |
| FXSAVE A | c701b80c425f4e5684484710a5c76cc8 | 43 | bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9 |
| FXSAVE B | a2ad7309401e4447a1a428eedf3fc8de | 16 | f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8 |
| XSAVE A | ef0d17dcfd9e4ff68a7e693ca4a12834 | 43 | bbfb79e82216bd2db1ad2c507d44ddf80aeb12f64f9562056afe93aad43154d9 |
| XSAVE B | ee447bbce766467198603b2b06888bad | 16 | f3220283d05d1ff2ae350cfe9e0e367cb5aef46e10efb203c8a53c678e2218c8 |

Each A boot exercised the protected editor, authorization denials, selection, multiple instances, fault cleanup, relaunch and baseline restoration. Each B boot reopened and resaved the same profile's data image. All four QMP transcripts recorded guest=true and reason guest-shutdown before host quit. Read-only offline checks confirmed equal FAT copies, valid cluster chains and no staging or backup files. The exact document bytes were alpha\nbeta and alpha\nbeta\ngamma.

The final coordinator census reported zero QEMU processes, managed sessions, queued requests and blocked requests. Crash durability and power-loss recovery remain untested. The production default-off build remains unchanged. S22R52 was not started.

Per-boot receipts and scoped coordinator events are in [qualification evidence](qualification/s22r51-qac-recovery4). Full serial logs, QMP transcripts, screenshots, ownership samples and writable qualification images are in D:/CodexArtifacts/QAC_RECOVERY4. The original functional evidence remains in the R3 release.
