# S23 compatibility: selective fork integration, 2026-12-10

Input: local Termux audit at ~/Dev/idroid-fork-audit/report.md and its selected
commit JSONs. The snapshot compared 83 third-party default branches (29 ahead,
54 not ahead); non-default branches and newly created forks are not exhaustive.
Verified upstream/main at 79278cf727e75bc5b0904362b983cee4d5767127, 49 commits
after baseline e9d1ed20b7f54574c7f93b26e57e27ce1be28477. Our starting commit
was bf041ff. Reviewed upstream Git objects and selected fork diffs from the
snapshot, not an unrestricted merge of every fork. Foreign device results
are claims of their authors until reproduced on SM-S918B.

## Integrated
- GPL-3.0-or-later: upstream 00723eb (weishu), LICENSE, CONTRIBUTING and
  TRADEMARKS; 3b4a92c clarification. Preserve GPU components'
  GPL-2.0-or-later OR LGPL-3.0-or-later and blacktop's MIT license.
  Added matching SPDX notices to inherited and fork source. Original
  authors/commit IDs retained in attribution. No Apple firmware, proprietary
  shaders or signing materials are included. DCO signatures must come from
  authorized contributors, not fabricated for others. A public modified
  binary must have a distinct name, icon and Android package; retain existing
  package only for local development continuity. Plan migration and backup
  before any public binary release. No APK installed/distributed in this pass.
- [969d65a](https://github.com/tiann/iDroid/commit/969d65a1a9c857242bf0c506fc34f5f87c78986f)
  (iso2kx), adapted in cb1c60f: edge origin kept through moves, sibling
  reports and lift; reset on ID reuse. Retains transactional queue and
  multi-contact structure. Host and Android ARM64 test passed; actual Home
  gesture remains untested with this kernel.
- [447d7e3](https://github.com/tiann/iDroid/commit/447d7e361b7ee13d5d4332a3de3d312f6503dc7c)
  (fengnanrui), adapted in 432e520: element-row surface layout, correct
  float/half sizes, explicit minimum pitch, checked multiplication and plane
  extent/offset/allocation, safe odd chroma dimensions. Tested 35x33 tiles,
  XR pair with separate strides and invalid allocations. This is kernel
  surface layout, not implementation of GPU split storage on IOSurface.
- [b9134e3](https://github.com/tiann/iDroid/commit/b9134e36dac4b8086c788c8a5393ea78d00e3206)
  (Everett), adapted in 432e520: Darwin KAUTH_UID_NONE restores the
  process identity; requires process superuser and refuses nested assumes.
  Test covers fork ownership, nonroot and nested errors. Kept upstream
  settid and surfacetiles guest regressions; they have not run (need iOS
  SDK/guest test build). All three C++ tests passed natively on Kali and
  on SM-S918B; full Android ARM64 kernel build passed, with existing unused
  variable/getrandom warnings. Installed APK unchanged.

## CP2 decision matrix
| Source and commit | Decision and reason |
| --- | --- |
| [tanranv5 26e88ee](https://github.com/tanranv5/iDroid/commit/26e88ee6fa), [09e44bc](https://github.com/tanranv5/iDroid/commit/09e44bc729) | Sampled feedback for split over-buffer alpha, object identity matching instead of common hazard id, copied alpha layout and duplicate move guard. Our ordered input path already has a distinct contract. Audit matching and home-layout transitions during IOSurface integration; do not replace ordered input with sampled reads. |
| [tanranv5 81beb28](https://github.com/tanranv5/iDroid/commit/81beb280c5) | TU_DEBUG=noubwc is a diagnostic variable, not a production fix. Controlled results below. Their AImageReader top-band issue is not proof of our panel CPU-readback issue. |
| [upstream f0847dc](https://github.com/tiann/iDroid/commit/f0847dc), [study](https://github.com/tiann/iDroid/blob/79278cf727e75bc5b0904362b983cee4d5767127/docs/gpu/in-place-attachment-reads.md) | Adreno 840 proprietary driver: ordered-access already in our code; first-load ordering, DontCare initialization and >256 vertex low-coverage two-attachment repro are relevant. Two-subpass workaround is not evidence that Adreno 740 Turnip's dynamic local read must be disabled. Add the workload to regression and compare before changing backend. |
| [Kailian5922 3ae21fd](https://github.com/Kailian5922/iDroid/commit/3ae21fd62d), [6e28e73](https://github.com/Kailian5922/iDroid/commit/6e28e73dea) | Sampled destination-alpha blend and shadow copies. Compare additional blend factors; keep ordered reads and per-primitive ordering, no universal shadow fallback. |
| [Kailian5922 aa50165](https://github.com/Kailian5922/iDroid/commit/aa50165134) | 8 AImageReader buffers and CA_DISABLE_BACKDROP_COMPUTE=1. Not a Metal storage implementation; do not suppress compositor work. Buffer count only relevant to WSI path. |
| [Kailian5922 bccded7](https://github.com/Kailian5922/iDroid/commit/bccded7365), [hectorqin 318e14f](https://github.com/hectorqin/iDroid/commit/318e14f740) | Alternative Turnip loader/packaging. Existing loader works on S23. Evaluate libadrenotools/zero-copy presentation and source/binary license provenance in CP4; no binary imports or feature relaxations. |
| [tanranv5 31ffc3e](https://github.com/tanranv5/iDroid/commit/31ffc3e0df) | SURFACE_CACHE_EVERY, overflow checks and process-specific WebKit format rewrite. Integrate general checked layout via upstream, audit surface coherency before advertising capabilities, reject WebKit b3a8-to-RGhA rewrite. |
| d53bfcc027 (snapshot commit JSON) | Format-query cache and redundant inter-pass barrier elision. Our Core::image_format_properties calls the driver. Candidate for CP4 with complete bounded cache keys (including relevant pNext), measurements, and no synchronization removal without proof. |
| Other inspected forks | No complete general split XR10 storage-write translator identified in this sample. Keep our CP2. |

## CP3–CP5 integration queue
- c219de2 + 30f3e81 (Everett): upstream hardens mach_vm_copy for all mapping
  and protection ranges, fault-safe byte copies and file-tail zeroing. Reconcile
  together with ceebb0b, retain shared-destination and cross-process behavior.
  Security/correctness candidate; upstream 30f3e81 corrects earlier unsafe
  staging. Run our vmcopyshared and upstream vmcopy before acceptance.
- d45058c + 772c02c: shared semaphore, IPC/JIT alias and IOSurface port lifetime
  hardening. Review coupled changes together, not a partial port that loses
  reference ownership. CP3, relevant prerequisite to guest IOSurface validation.
- 593b272 + 429dd4d + 15e1521: outbound guest Internet socket/DNS bridge,
  Darwin timeval and kevent fd-close corrections, loopback-only listener.
  Integrate as a reviewed set in CP3; respect Android permissions, validate guest
  pointer/range/descriptor boundaries, no LAN exposure of guest services.
  Networking not yet implemented/tested by this pass. DNS guest binary needs
  source build and no proprietary binary redistribution.
- iamr0s f6cfd40145, 54dc9bfa35, 218d6c84d8: sensor, NECP/network status,
  battery, Bluetooth BLE/RFCOMM and daemon storm. Consider after host socket
  correctness, in CP5. Bluetooth permission, guest bridge protocol and lifecycle
  require separate security/compatibility tests. Do not enable chronod blindly.
- upstream c2e222d overlaps our contact cleanup; a38708f surface callback
  ownership is a separate Android lifecycle candidate. No replacement of our
  input queue, display safety or previous VM shared mapping fixes.
- CP4: profile persistent pipeline cache (#22), heap-size cache (#73), host
  exit (#109), wakeup (#110), IPC allocations (#111), refresh rate (#71) and
  battery (#107) before porting; PR status/results are from the snapshot.
- miku-l5225 aggregates kernel/net/GPU changes: prefer reviewed upstream.
  tqmane iPad/Adreno 8xx and 0xkabeno2 Lite are not S23 priorities.
  crisazas DarwinKMS direct DRM/root takeover is incompatible with ordinary
  no-root Android app. frostmoon-rui vm_copy regression is covered by the
  above upstream review queue.

## CP2 follow-up: intermittent split XR10 readback

Hardware SM-S918B / Turnip, same authored AIR and linked SPIR-V as bf041ff.
Existing uncalibrated GPU opt-in and no Vulkan Validation Layer. Each runtime
run checks eight cases, exact RGB/alpha bytes, no retries or tolerances.

| Experiment | Passed / total |
| --- | ---: |
| Initial baseline translated, pooled, sequential | 19/24 |
| Same with TU_DEBUG=noubwc | 24/24 |
| Interleaved baseline translated (v3) | 11/12 |
| Interleaved noubwc translated (v3) | 12/12 |
| Interleaved baseline clear-only (v3) | 12/12 |
| Interleaved noubwc clear-only (v3) | 12/12 |
| Additional first baseline clear-only invocation (v3) | 0/1 |
| Dedicated allocations, baseline translated (v4) | 22/24 |
| Dedicated allocations, baseline clear-only (v4) | 23/24 |
| Independent Vulkan clear-only, baseline (four configurations/run) | 24/24 |
| Independent Vulkan compute, baseline (four configurations/run) | 24/24 |

The baseline failure includes a null resource and no-dispatch control:
white RGB word 0xffffffff became 0xc0000000 (or 0). AIR execution cannot
explain the clear-only failure; pool allocation is not required for it.
The test-only DedicatedTest branch is absent in production builds. Independent
Vulkan probe uses different device configuration, descriptor layout and
memory/readback details, so passing it does not rule out driver or test
synchronization defects. TU_DEBUG=noubwc correlates with success (36/36
translated in two batches) but does not prove root cause or performance impact.
No global driver switch, no cache-version change, no production code path
activated, no modification of guest image or installed app.

Next CP2: isolate raw transfer clear/readback with identical image creation
flags, memory types and lifetime and capture mismatching byte patterns; inspect
compression metadata/driver behavior. Validate with Vulkan layers when
available. If a legal driver defect is reproduced, report minimized reproducer
upstream and select a capability-correct solution. Continue two-plane
synchronization, runtime variant selection and IOSurface only after deterministic
correctness. Retest real luma_boost_lph and backdrop_capture_compute_tile_lph
and UI reports; no claim that either shader or performance is fixed.

Final v4 regression: all four runtime readback/control tests passed once
with TU_DEBUG=noubwc (32 scenarios); not a production setting.
