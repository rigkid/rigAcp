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

[API/docs](https://rigkid.github.io/rigAcp/)
