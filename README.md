# rigAcp

[Agent Client Protocol](https://agentclientprotocol.com) client for RigKit - stdio JSON-RPC (`AcpClient`), process host (`ProcessStdio`), and ACP filesystem tools mapped onto `CCode` (`CodeBridge`).

No ImGui here. Hosts spawn an ACP agent via `AcpClient`.

## Usage

Depend on this pack, then launch any ACP agent:

```cpp
rigkit::AcpClient client;
client.setEcs(ecs);
client.setLaunch({
	.exe = "/path/to/agent",
	.args = {"acp"},
	.cwd = workspaceRoot,
	.clientName = "myApp",
	.clientVersion = "0.1.0",
});
client.start();
// each Update:
client.poll();
client.prompt("...");
```

`fs/read_text_file` / `fs/write_text_file` prefer matching `CCode::sourcePath` buffers and bump `epoch` so editors reload. Paths outside the launch `cwd` are rejected.

Protocol version advertised: ACP `1`.

## Style

Format first-party `src/` and `examples/` with clang-format before commit (never `third_party/`).

```bash
./tools/format.sh
./tools/install-hooks.sh    # once per clone - pre-commit formats staged C/C++
```

Hooks only look for `clang-format` on PATH and warn, without formatting, when it is missing. Put it on PATH:

- **Windows:** install [LLVM](https://github.com/llvm/llvm-project/releases) (enable "Add LLVM to the system PATH"), or `winget install LLVM.LLVM`, then open a new shell. Confirm: `clang-format --version`.
- **macOS:** `brew install clang-format`
- **Linux:** `sudo apt install clang-format`

From a RigKit host checkout, `./tools/install-hooks.sh` wires every pack repo. Full policy: [RigKit packs Style](https://github.com/rigkid/RigKit/blob/main/packs/README.md#style).

[API/docs](https://rigkid.github.io/rigAcp/)
