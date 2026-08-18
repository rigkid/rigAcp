# acpDemo

Example for **rigAcp** — registers the pack and exercises `CodeBridge` (`CCode` + disk round-trip).

```bash
cmake -S examples/acpDemo -B examples/acpDemo/build
cmake --build examples/acpDemo/build --target acpDemo
./examples/acpDemo/build/bin/acpDemo/acpDemo --smoke
```
