# DAT offsets, ACT script copying and VM call arguments

Source `77bc002a48b261c6b19a230c9e00eea9c1751957` includes the same fixes as modern `a68d0481`.

- Opening a DAT entry uses the full unsigned offset and checks that the seek succeeded. The checked Win32 reader uses `SetFilePointerEx` for forward skips and absolute seeks. The archive regression checks file positions across 2 GiB using a small file.
- ACT text cloning respects the recorded byte length and an earlier NUL. The script writer samples output mode once and writes that value from a local variable. A failed write or compilation leaves the source script usable on retry. The contract checks clone boundaries, retry output, compiled bytecode and the plain wire format.
- Squirrel reserves stack space before moving thread arguments or expanding an argument array for `acall` and `pacall`. The VM contract exercises argument order, values and object identity. It uses native pointers for VM and host objects.

The Win32 Release build with tracing disabled compiled 67 contract executables. The game is `runtime-builds/paired-rebuild-x86-20261130-01/kinoko_retdec_rebuild.exe`. The three original DAT files beside the EXE passed size and SHA256 verification. The corresponding directory in `build-runs/` retains the source revision, configure/build/DAT logs, artifact manifest, Windows CI log and results. Gameplay remains pending user validation.

[Windows CI](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46413267952) passed all 50 selected contracts. The [migration preflight](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46413268068) and [source snapshot](https://github.com/Poker-sang/6kinoko-rebuild/actions/runs/46413267960) also passed.
