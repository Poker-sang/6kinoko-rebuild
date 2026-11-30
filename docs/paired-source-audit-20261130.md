# DAT offsets, ACT script copying and VM call arguments

Source `77bc002a48b261c6b19a230c9e00eea9c1751957` includes the same fixes as modern `a68d0481`.

- Opening a DAT entry uses the full unsigned offset and checks that the seek succeeded. The checked Win32 reader uses `SetFilePointerEx` for forward skips and absolute seeks. The archive regression checks file positions across 2 GiB using a small file.
- ACT text cloning respects the recorded byte length and an earlier NUL. The script writer samples output mode once and writes that value from a local variable. A failed write or compilation leaves the source script usable on retry. The contract checks clone boundaries, retry output, compiled bytecode and the plain wire format.
- Squirrel reserves stack space before moving thread arguments or expanding an argument array for `acall` and `pacall`. The VM contract exercises argument order, values and object identity. It uses native pointers for VM and host objects.

The Win32 Release build with tracing disabled compiled 67 contract executables. The game is `runtime-builds/paired-rebuild-x86-20261130-01/kinoko_retdec_rebuild.exe`. The three original DAT files beside the EXE passed size and SHA256 verification. The corresponding directory in `build-runs/` retains the source revision, configure/build/DAT logs, artifact manifest, Windows CI log and results. Gameplay remains pending user validation.

[Windows CI](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46413267952) passed all 50 selected contracts. The [migration preflight](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46413268068) and [source snapshot](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46413267960) also passed.

## Batch 2: ACT reads, null callbacks and audio clock rollover

Source `30be2faa781dc1f63bb6efd709ff37f92bf012b7` carries the paired follow-up fixes.

- ACT script loading stages properties, schema and payload before replacing the live object. Both the guarded loader and virtual reader reject short transfers without publishing partial state, including at ordinary-file EOF. The contract checks every truncated prefix, same-object retry, reordered descriptors and shared-schema replacement using retained real-file fixtures.
- A present `null` ACT callback remains disabled without retaining its environment. The VM contract checks ownership and repeated copies so this case cannot keep the environment alive through an unmatched retain.
- BGM playback and fade deadlines compare elapsed unsigned ticks across clock rollover. A separate pending flag preserves a delayed start whose deadline wraps to zero. Running fades retain the full elapsed range, including polling past the end of an `INT32_MAX` duration; delayed playback preserves the fade's intended start. Contracts cover rollover, exact deadlines, immediate rescheduling, retirement and the maximum signed delay/duration.

The independent Win32 Release build with tracing disabled used Visual Studio 18 2026 and compiled 67 contract executables. The game is `runtime-builds/paired-rebuild-x86-20261130-02/kinoko_retdec_rebuild.exe` (901120 bytes; SHA256 `2A883318DBA4E15AFFAD9E2BDB0FC0CC1A65DA75A2DF04A3483ADC8245AAC5C2`). The three original DAT files beside the EXE passed size and SHA256 verification. `build-runs/paired-rebuild-x86-20261130-02/` retains the source revision, configure/build/DAT logs and artifact manifest. No local tests or gameplay were executed; gameplay remains user-owned.

For this exact source, [Windows CI](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46416478037) passed all 50 selected contracts, including `act_script_text_contract`, `squirrel_game_objects_contract` and `audio_runtime_contract`. The [migration preflight](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46416477561) succeeded on Windows and Linux, and the [source snapshot](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46416478064) succeeded. The build directory retains all three CI logs, job results and the final same-commit run summary. CI contract success is separate from local compile-only verification and does not validate gameplay.
