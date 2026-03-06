# MaterialMCPReader

C++ Unreal Engine editor plugin that provides native-speed material graph operations for AI tooling via Python scripting.

Gives AI assistants fast access to material expression iteration, property reflection, connection graphs, declarative graph building, import/export, validation, preview rendering, and HLSL node creation — through `UFUNCTION`s callable from the editor's Python environment.

## Why?

UE material graphs have no Python iteration API — the only way to discover expressions from Python is brute-force `find_object` scanning across ~100 known class names. This plugin provides native C++ expression iteration, full property reflection, and declarative graph construction, making material operations fast and reliable.

**Companion MCP server:** [unreal-material-mcp](https://github.com/tumourlove/unreal-material-mcp) wraps these functions as MCP tools for AI assistants (46 tools total). The server auto-detects the plugin via `hasattr(unreal, 'MaterialMCPReaderLibrary')` and uses the fast path automatically.

**Complements** (does not replace):
- [unreal-source-mcp](https://github.com/tumourlove/unreal-source-mcp) — Engine-level source intelligence (full UE C++ and HLSL)
- [unreal-project-mcp](https://github.com/tumourlove/unreal-project-mcp) — Project-level source intelligence (your C++ code)
- [unreal-editor-mcp](https://github.com/tumourlove/unreal-editor-mcp) — Build diagnostics and editor log tools (Live Coding, error parsing, log search)
- [unreal-blueprint-mcp](https://github.com/tumourlove/unreal-blueprint-mcp) — Blueprint graph reading (nodes, pins, connections, execution flow)
- [unreal-blueprint-reader](https://github.com/tumourlove/unreal-blueprint-reader) — C++ editor plugin that serializes Blueprint graphs to JSON for AI tooling
- [unreal-config-mcp](https://github.com/tumourlove/unreal-config-mcp) — Config/INI intelligence (resolve inheritance chains, search settings, diff from defaults, explain CVars)
- [unreal-animation-mcp](https://github.com/tumourlove/unreal-animation-mcp) — Animation data inspector and editor (sequences, montages, blend spaces, ABPs, skeletons, 62 tools)
- [unreal-niagara-mcp](https://github.com/tumourlove/unreal-niagara-mcp) — Niagara VFX intelligence and editing (emitters, modules, HLSL generation, procedural creation, 70 tools)
- [unreal-api-mcp](https://github.com/nicobailon/unreal-api-mcp) by [Nico Bailon](https://github.com/nicobailon) — API surface lookup (signatures, #include paths, deprecation warnings)

Together these servers give AI agents full-stack UE understanding: engine internals, API surface, your project code, build/runtime feedback, Blueprint graph data, config/INI intelligence, material graph inspection + editing, animation data inspection + editing, and Niagara VFX inspection + creation.

## Installation

Copy or symlink this plugin to your project's `Plugins/` folder:

```
MyProject/
  Plugins/
    MaterialMCPReader/
      MaterialMCPReader.uplugin
      Source/
        MaterialMCPReader/
          ...
```

Recompile the project or restart the editor.

## Prerequisites

- **Unreal Engine 5.x** (tested on 5.7)
- **Python Remote Execution** enabled in Project Settings (for AI tooling access)

## Python-Callable Functions (14)

All functions are static methods on `UMaterialMCPReaderLibrary`. All return JSON strings unless noted.

### Expression Inspection (3)

| Function | Description |
|----------|-------------|
| `GetAllExpressions(asset_path)` | All expression nodes in a material with types, names, positions, properties |
| `GetExpressionDetails(asset_path, expression_name)` | Full property reflection, inputs, and outputs for a single expression |
| `GetFullConnectionGraph(asset_path)` | Complete connection graph (all wires) of a material |

### Graph Building & Editing (4)

| Function | Description |
|----------|-------------|
| `BuildMaterialGraph(asset_path, graph_spec_json, clear_existing)` | Build entire graph from declarative JSON spec in a single undo transaction |
| `DisconnectExpression(asset_path, expression_name, input_name, disconnect_outputs)` | Disconnect inputs or outputs on a named expression |
| `BeginMaterialTransaction(transaction_name)` | Begin a named undo transaction for batching edits (returns void) |
| `EndMaterialTransaction()` | End the current undo transaction (returns void) |

### Import/Export (2)

| Function | Description |
|----------|-------------|
| `ExportMaterialGraph(asset_path)` | Export complete material graph to JSON (round-trippable with BuildMaterialGraph) |
| `ImportMaterialGraph(asset_path, graph_json, mode)` | Import material graph from JSON ("overwrite" or "merge" mode) |

### Validation & Preview (3)

| Function | Description |
|----------|-------------|
| `ValidateMaterial(asset_path, fix_issues)` | Validate graph health — find islands, broken textures, duplicates. Optional auto-fix |
| `RenderMaterialPreview(asset_path, resolution)` | Render material preview to PNG file on disk |
| `GetMaterialThumbnail(asset_path, resolution)` | Get material thumbnail as base64-encoded PNG |

### HLSL & Layers (2)

| Function | Description |
|----------|-------------|
| `CreateCustomHLSLNode(asset_path, code, description, output_type, inputs_json, additional_outputs_json, pos_x, pos_y)` | Create a Custom HLSL expression with inputs, outputs, and code in one call |
| `GetMaterialLayerInfo(asset_path)` | Get Material Layer or Material Layer Blend structure and parameters |

### Example (editor Python console)

```python
import unreal
result = unreal.MaterialMCPReaderLibrary.get_all_expressions('/Game/Materials/M_Master')
print(result)
```

## License

MIT
