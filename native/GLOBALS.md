# Verified `data_XXXXXXXX` Global Reference Catalog

ELF linker symbols `data_XXXXXXXX` remain unchanged in decompiled C code; this catalog maps high-confidence game/SDK globals to their verified roles and evidence in `native/`.

| Symbol | Reference name | Exact evidence |
|---|---|---|
| `data_00706E20` | `ActorMgr_InstancePtr` | `004C4AF4` receives the dereferenced word as manager. The handle table is at manager `+0x3DBBC`. [Spawn code](runtime/debug_spawn.c:103), [actor audit](gameplay/AUDIT.md:223) |
| `data_0070FB60` | `PlayerData_InstancePtr` | `00520FC0` returns the word at object `+0x1C`, used as Link’s `Vec3*` position. The equipment loader passes the same root to the equipment-level getter. [Position code](runtime/debug_spawn.c:26), [equipment access](compilefix/func_00345F20.c:65) |
| `data_00709DF8` | `SceneMgr_InstancePtr` | The dereferenced manager goes to `004EF418`. Current location starts at `+0x18` and pending location at `+0x48`. [Scene-change trace](route/ROUTE.md:47) |
| `data_007124F0` | `GameSingletonWithRandom_InstancePtr` | `0058A7D4` returns the dereferenced word plus `0x660`. The same address is passed as `this` to `Random::getU32`. [Random accessor and caller](core/sead_random.c:44) |
| `data_0070B728` | `EventFlags_InstancePtr` | Event injection raises the pointed-to object’s request gate at `+0x10` around `00503180`. The route audit also shows event/pause flag reads on the same object. [Event gate](runtime/debug_spawn.c:236), [flag read](route/ROUTE.md:207) |
| `data_0070A518` | `eft_SystemRef` | Particle calculation traces this `nw::eft` system back to `TaskRender::prepare` through `002E2F78`. [Effect trace](compilefix/func_003F4E98.c:11) |
| `data_0070C8E0` | `CollisionGridOwner_InstancePtr` | `00581A18` reads the grid base through the object’s `+0x38`, then indexes a per-layer `26 × 26` cell grid. [Grid accessor](gameplay/func_00581A18.c:1) |
| `data_00709D28` | `CollisionQueryGlobals` | The first word supplies the manager to `004A8030`. The per-entry KCL query stores its active entry at `+8`. [Hit-filter caller](gameplay/func_0018F62C.c:6), [active entry store](gameplay/func_004A9178.c:69) |
| `data_007307DC` | `KCL_QueryContext` | `00431F44` takes the symbol’s address directly and writes the segment endpoints and hit flags into it. [Context layout and writes](gameplay/func_00431F44.c:8) |
| `data_00711DE8` | `SaveFileSlots_InstancePtr` | The selected file is taken from `*data_00711DE8 + 0x9CC + slot * 0x1604`. The HUD code checks all three slots. [File selection](route/ROUTE.md:43), [slot reader](route/func_0045D9A8.c:1) |
| `data_00727C28` | `ActorProfileRegistry` | `0019B51C` populates the `0x280`-entry table, read by `0019B04C`. Each profile has its factory at `+4` and name at `+0x10`. [Registry evidence](runtime/debug_spawn.c:4) |
| `data_007111A8` | `PlayerActionInfoTable` | `178` records of `16` bytes. `002917AC` indexes byte zero by the current action ID to compare the class. Initializer `005C88D4` supplies the `State_*` names. [Action table access](gameplay/func_002917AC.c:1) |
| `data_00698944` | `EnemyReactionDelegateTable` | Emulation of `002B2590` recovers the source for 33 `cRT_*` enter, exec, and exit delegate triples. [Constructor audit](gameplay/AUDIT.md:386) |
| `data_006E6D78` | `PlayerWallMergeAction_Vtable` | Constructor `0038EFE8` and destructor `0038F074` reference it. Slots `+0x10`, `+0x14`, and `+0x18` match enter, calc, and exit. [ARM-verified enter header](gameplay/func_0038E13C.c:1) |
| `data_006A3288` | `PlayerEquipmentModelNameTable` | `00345F20` selects a string pointer at `item * 16 + (level - 1) * 4` while building `PlayerItem/<name>.bch`. [Table access](compilefix/func_00345F20.c:86) |
| `data_00715240` | `CurveEvaluatorTable` | `00691D68` indexes the function-pointer array by the curve kind byte at object `+8`. [Dispatch body](compilefix/func_00691D68.c:10) |
| `data_00715430` | `sead_ThreadMgr_InstancePtr` | Framework initialization creates then initializes `ThreadMgr` at this global. The TLS heap lookup reads the same singleton. [Framework identification](refs/identify.md:72), [TLS heap lookup](sdk/memory.c:218) |
| `data_006F5988` | `sead_SafeString_Vtable` | Written as word zero of a two-word `SafeString`, with the C string pointer in word one. [Event request string construction](runtime/debug_spawn.c:232) |
| `data_006C3AB8` | `Math_AngleIdxSinCosLut` | `00115154` selects one of 256 `{sin, Δsin, cos, Δcos}` records with `idx >> 24`. [Indexed lookup](gameplay/func_00115154.c:15) |
| `data_006A6D54` | `Math_FloatIdxSinCosLut` | `003E183C` selects one of 256 `{sin, cos, Δsin, Δcos}` records with the low eight bits of the integral index. [Indexed lookup](gameplay/func_003E183C.c:19) |
| `data_006C53D8` | `Math_AtanAngleIdxLut` | `004905E0` reads an eight-byte `{u32 base, float slope}` record indexed by the scaled input. [Table format and lookup](gameplay/func_004905E0.c:1) |
| `data_006C4AC8` | `Math_ExpInterpolationLut` | `00490628` reads `{base, slope}` floats at `i * 2`, interpolates, then applies the exponent adjustment. [Interpolation body](gameplay/func_00490628.c:19) |
| `data_00708998` | `CameraMgr_InstancePtr` | `004ED46C` (`CameraMgr_StartQuake`) forwards `*(*data_00708998 + 0x18)` to `00351BF0` (`CameraController_StartQuakePreset`). [Quake caller](compilefix/func_002D5D40.c:83), [wall camera access](gameplay/func_0038E13C.c:219), [rumble probe](platform/rumble_hooks.c:15) |
| `data_00711010` | `PlayerMgr_InstancePtr` | Singleton pointer holding the player manager/controller instance (parallel to `PlayerData_InstancePtr` `data_0070FB60`): `001DCDA4` reads `data_00711010->m10`, and `004C3A70` passes it to `001DBC94` (`Player_LoadStatus`). [manager access](../decomp/src/src/work4/agent2/func_001DCDA4.cpp:57,63), [Player_LoadStatus caller](../decomp/src/src/work8/opus1/004C3A70.c:38) |
| `data_00711F50` | `SoundMgr_InstancePtr` | Passed as `this` to `004EA104` (`SoundMgr_PlayPlayerSE`), `004EBA20`, `00587FCC`, `005881C8`, and `00297674`. [ActorBase_PlaySE](framework/func_00150A84.c:27), [player SE caller](compilefix/func_002D5D40.c:32) |
| `data_00715210` | `sead_HeapMgr_InstancePtr` | `sead::HeapMgr::sInstancePtr`, passed as `this` to `HeapMgr::setCurrentHeap_` (`0010983C`) and `HeapMgr::findContainHeap` (`0010E2A4`). [Memory wrapper](sdk/memory.c:62), [TaskMgr heap switch](framework/func_0049D3D8.c:37) |
| `data_0079E048` | `sead_HeapMgr_RootHeaps` | `sead::HeapMgr::sRootHeaps` `PtrArray {num, max, ptrs}` walked by `findContainHeap`; word 0 (`num`) is also read as the root-heap count by the `CreateArg` ctor `0049F920`, which walks that many of the four `0x14`-byte `HeapPolicy` slots at `CreateArg +0x08` (the ctor's header comment calls the same word "number of method trees"; the slot layout is `HeapPolicies`). [Heap tree](core/sead_heap.c:13), [CreateArg loop](framework/func_0049F920.c:25), [HeapPolicies layout](framework/README.md:165-167) |
| `data_0079E064` | `sead_HeapMgr_TreeLockCS` | `sead::HeapMgr::sHeapTreeLockCS` (`nn::os::CriticalSection`) acquired around root/independent heap walks in `HeapMgr::findContainHeap`. [Heap lock](core/sead_heap.c:14) |
| `data_0079E080` | `sead_HeapMgr_IndependentHeaps` | `sead::HeapMgr::sIndependentHeaps` `PtrArray` checked after `sRootHeaps` in `HeapMgr::findContainHeap`. [Heap tree](core/sead_heap.c:14) |
| `data_007166D8` | `LMS_MemFuncs` | Two-word `{alloc, free}` function-pointer pair set by `LMS_SetMemFuncs` (`0011F054`) and tail-called by `LMSi_Malloc` (`0011F1D8`) / `LMSi_Free` (`0011F188`). [SetMemFuncs](refs/lms/func_0011F054.c:1), [LMSi_Malloc](refs/lms/func_0011F1D8.c:1), [LMSi_Free](refs/lms/func_0011F188.c:1) |
| `data_00716650` | `sead_TaskClassID_CreateHooks` | Two-word `{intHook, stringHook}` dispatch table invoked by `TaskClassID::create` (`0057D87C`) for class ID types 1 and 3. [TaskClassID contract](framework/README.md:162) |
| `data_00712468` | `SeqMgr_InstancePtr` | Sequence/task manager singleton whose `0014AA1C` (`changeTask(classId, fade)`) performs scene/task transitions and holds target `{course, scene, spawn}` at `+0x1138/+0x113C/+0x1140` (stored by `0029CC88` state 1). [Route trace](route/ROUTE.md:42-43) |
| `data_0079D790` | `sead_HashCRC32_Table` | 256-entry `.bss` CRC-32 lookup table populated by `004A13D4` (`sead_HashCRC32_InitTable`) and read by `004A143C` (`sead_HashCRC32_CalcHash`). [CRC-32 table](core/sead_hash.c:6) |
| `data_00714E80` | `sead_HashCRC32_TableInitialized` | One-byte initialization flag set to `1` by `004A13D4` and tested by `004A143C` before using `data_0079D790`. [CRC-32 flag](core/sead_hash.c:5) |
| `data_007A9140` | `crt_ErrnoWord` | Global C-library `errno` storage written by `__set_errno` (`00100986`) and returned by `__aeabi_errno_addr` (`003010C4`). [Thumb CRT errno](core/crt_thumb.c:52) |
| `data_006EDB00` | `EnemyBase_Vtable` | Primary `EnemyBase` vtable stored at `+0x00` by `004FD464` (`EnemyBase_Construct`), with secondary vtable `data_006EDB00 + 0x84` at `+0x320`. [EnemyBase ctor](framework/func_004FD464.c:3) |
| `data_006ED880` | `Model_BaseVtable` | Base `Model` vtable stored by `004EDC9C` (`Model_ConstructBase`) after constructing its `sead::IDisposer` base. [Model ctor](framework/func_004EDC9C.c:3) |
| `data_006CE0B4` | `ActorFactory_Vtable` | `Factory` vtable stored at `+0x00` by `0019B51C` (`ActorFactory_Register`) for every registered actor profile factory. [Factory ctor](hot/func_0019B51C.c:7) |
| `data_006C4BD0` | `Math_LnInterpolationLut` | `{base, slope}` float lookup table per `1/256` of `[1, 2)` read by `004906A8` (`Math_LnApprox`). [Ln LUT](core/math_vec.c:8) |
| `data_00734498` | `Collision_GridQueryBuffer` | Function-local static list buffer used by `004AAD4C` (`Collision_QueryGridBox`) and guarded by `data_00709D28 + 0x24`. [Grid box query](gameplay/func_004AAD4C.c:16) |
| `data_007270F4` | `Math_IdentityMtx34_Guard` | 4-byte ARM C++ static-local guard protecting one-time initialization of `data_007AF2A4` in `003E2134`. [Identity guard](core/math_vec.c:9) |
| `data_007AF2A4` | `Math_IdentityMtx34_Static` | Static 12-float identity `Matrix34` returned by `003E2134` (`Math_Mtx34GetIdentity`). [Static identity](core/math_vec.c:10) |
| `data_00714820` | `nngx_AllocatorPair` | Two-word `{alloc, free}` callback pair queried by `006003B4` (`nngx_GetAllocator`). [nngx allocator](sdk/gfx.c:1011) |
| `data_00715480` | `nngx_CmdWritePtr` | Active nngx command-list write pointer: the original `0041F7CC` / `0041F7DC` load / store this global directly. The native replacements keep the pointer in the host field `G.cur` instead, so the game word itself is not the live storage in this port. [get / set](sdk/gfx.c:1219-1232), [host field](sdk/gfx.c:254) |

## Verified Struct Offsets

| Struct / chain | Offset | Type / role | Exact evidence |
|---|---|---|---|
| `PlayerData` (`*data_0070FB60`) | `+0x10` | `Player*` (player actor) | [rumble probe](platform/rumble_hooks.c:36), `001DD484` (`PlayerData_AddLife`), `003613F0` (`PlayerData_BindPlayer`) |
| `PlayerData` (`*data_0070FB60`) | `+0x14` | `ActionComponent*` | [rumble probe](platform/rumble_hooks.c:37), `005568C8` |
| `PlayerData` (`*data_0070FB60`) | `+0x1C` | `Vec3*` (player position) | [Position code](runtime/debug_spawn.c:10,50), `00520FC0` |
| Action component (`*(PlayerData+0x14)`) | `+0x42` | `s16` current action ID (`0..177`, `data_007111A8` row) | [rumble probe](platform/rumble_hooks.c:38), `005568C8` |
| Action component (`*(PlayerData+0x14)`) | `+0x48` | `ActionMachine*` (pending state ID at `+0x04`) | [ApplyPendingChange](gameplay/func_002908B8.c:3) |
| Player actor (`*(PlayerData+0x10)`) | `+0x3D0` | `Vec3` (`+0x3D0..+0x3D8`) world position | [PlayerData_BindPlayer](../decomp/src/src/work7/ds4/f_3613F0.cpp:6,9), [rumble probe](platform/rumble_hooks.c:36), [ActorBase_PlaySE](framework/func_00150A84.c:63) |
| Player actor (`*(PlayerData+0x10)`) | `+0x598` | `u8` current life in quarter-hearts | [low-HP check](compilefix/func_001DE420.c:168), [rumble probe](platform/rumble_hooks.c:39) |
| Player actor (`*(PlayerData+0x10)`) | `+0x599` | `u8` max life in quarter-hearts (`0x0C..0x50`) | [low-HP threshold table](compilefix/func_001DE420.c:147), [rumble probe](platform/rumble_hooks.c:40) |
| Player actor (`*(PlayerData+0x10)`) | `+0x59A` | `u8` heart pieces (`0..3`) | [heart-piece get-demo](compilefix/func_0028E480.c:228) |
| Player actor (`*(PlayerData+0x10)`) | `+0x6C1` | `u8` dead flag (non-zero when dead) | `0052E8A0` (`Player_IsDead`), `001DD484` |
| `CameraMgr` -> `+0x18` -> `+0x184` | `+0x10` | `u8` active quake slot bitmask (bits `0..1`) | [CameraMgr_IsQuaking](../decomp/src/ghidra_fallback/ghidra_analyzed5_v4/005/func_0051D50C.c:9), [quake probe](platform/rumble_hooks.c:43) |
| `CameraMgr` -> `+0x18` -> `+0x184` | `+0x14` / `+0x2C` | `QuakeSlot[2]` (stride `0x18`: `+0x00 u16 total`, `+0x04 f32 amp`, `+0x10 u16 rem`, `+0x12 u16 delay`) | [CameraMgr_IsQuaking](../decomp/src/ghidra_fallback/ghidra_analyzed5_v4/005/func_0051D50C.c:9), [quake probe](platform/rumble_hooks.c:44) |
| `EnemyBase` | `+0x43C` | `DamageInfo*` (`+0x00` attacker, `+0x21 s8` type, `+0x30 u16` amount) | [EnemyBase_CalcDamage](hot/func_004F70A8.c:3) |
| `EnemyBase` | `+0x508` | `s16` current HP | [EnemyBase_Construct](framework/func_004FD464.c:14), [KnockBackEnter](gameplay/func_002AD8A0.c:3) |
| `sead::ThreadMgr` (`*data_00715430`) | `+0x24` | `nn::os::ThreadLocalStorage` slot holding current `sead::Thread*` | [TLS offset](sdk/memory.c:54-60) |
| `sead::Thread` | `+0x68` | `sead::Heap*` current thread heap | [Current heap offset](sdk/memory.c:54-60) |
| `sead::Heap` | `+0x24` | `sead::Heap*` `mParent` | [Heap layout](core/sead_heap.c:7) |
| `sead::Heap` | `+0x28` | `sead::OffsetList` `mChildren` (`{prev @0x28, next @0x2C, count @0x30, offset @0x34}`) | [Heap layout](core/sead_heap.c:8) |
| `sead::Heap` | `+0x40` | `sead::OffsetList` `mDisposerList` (`{prev @0x40, next @0x44, count @0x48, offset @0x4C}`) | [Heap layout](core/sead_heap.c:9) |
| `sead::Heap` | `+0x54` | `nn::os::CriticalSection` `mCS` (locked when `mFlag & 1`) | [Heap lock](core/sead_heap.c:10,40) |
| `sead::Heap` | `+0x70` | `u32` `mFlag` (bit `0` = thread-safe, bit `1` = disposing) | [Heap flags](core/sead_heap.c:11,39) |
| `sead::PtrArrayImpl` | `+0x00` / `+0x04` / `+0x08` | `{s32 mPtrNum, s32 mPtrNumMax, u32 mPtrs}` (`mPtrs`: 32-bit game pointer to an array of 32-bit pointer words) | [PtrArray layout](core/sead_container.c:5-6) |
| `sead::ListImpl` | `+0x00` / `+0x08` | `{ListNode mStartEnd {prev, next}, s32 mCount}` | [ListImpl layout](core/sead_list.c:4) |
| `sead::BufferedSafeString` | `+0x00` / `+0x04` / `+0x08` | `{vtbl, char *mStringTop, s32 mBufferSize}` | [BufferedSafeString ctor](core/sead_string.c:83-86) |
| `sead::TaskBase` | `+0x60` / `+0x61` / `+0x64` | `{u8 state, u8 tag, TaskClassID (8 bytes)}` | [changeTaskState](framework/func_0049DA04.c:47), [createTask_](framework/func_0049D3D8.c:43-45) |
| `sead::TaskBase::CreateArg` | `+0x5C` / `+0x60` / `+0x6C` / `+0x78` | `{parent TaskBase*, parameter*, created_task out*, u8 tag}` | [createTask_](framework/func_0049D3D8.c:33,38,46), [createTaskSync](framework/func_0049D4A8.c:23) |
| `StateMgr` | `+0x00` / `+0x04` / `+0x05` | `{u32 frame counter, s8 state, s8 previous}` | [StateMgr::exec](route/route.h:42,50,55), [changeState](game/func_0010CF7C.c:41-44) |
| `StateMgr` | `+0x10` / `+0x14` / `+0x18..+0x20` | `{anim*, owner*, enter/exec/exit ARM PMF tables}` | [StateMgr::exec](route/route.h:43,51-57), [changeState](game/func_0010CF7C.c:33,37,46,60) |
| `ActorFactory` (`data_006CE0B4`) | `+0x04` / `+0x08` / `+0x10` | `{createFn, u32 id, const char *name}` | [Factory ctor](hot/func_0019B51C.c:8,40) |
| `ActorMgr` (`*data_00706E20`) | `+0x3DB8C` | actor list that `ActorMgr::calc` (`004C5100`) links created actors into | [ActorMgr::calc](gameplay/AUDIT.md:223), [ActorMgr route](route/ROUTE.md:48) |
| `ActorMgr` (`*data_00706E20`) | `+0x3DBBC` | actor-pointer array descriptor (`+0x04` begin, `+0x0C` end, so end = `ActorMgr +0x3DBC8`) used both for handle lookup (`0052FBA0`) and for iteration (`0052FCA4` via `Game::findNext` `005841A8`, walker `0052FD7C`) | [handle lookup](gameplay/AUDIT.md:224), [find_if](game/func_0052FCA4.c:10-13), [findNext](hot/func_005841A8.c:13-16), [Actor walker](runtime/debug_spawn.c:175-176) |

The 97-entry item catalog in `ITEMS.md` identifies a RomFS `GetItem.byaml` array. The checkout establishes an address for the equipment **model-name** table above and gives no `data_` address for the BYAML array itself. [Item catalog](ITEMS.md:1)
