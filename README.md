# Editor ID Finder

A standalone editor mod by RideeeGo for Geometry Dash 2.2091 on Windows with Geode 6.1.0.

## In the editor

1. Click **ID** near Undo and enter a positive ID.
2. Click **Find Group** to find group members and objects that reference that group. Click **Find Item** to find Item ID fields on triggers and item counter labels.
3. The camera centers on the first match and selects it. Use **<** and **>** below the ID button to cycle through matches from left to right. The count shows your position in the results. Reopen the ID panel to dismiss the navigation controls.
4. Check **Show group connections** in the Find ID panel to draw arrows between the current selection and its linked objects. The arrows point from the trigger to the group member. Each path goes across first and then vertically. Aligned objects get a single segment. The checkbox setting is remembered.

Panning and zooming preserve the links for the current selection. Select multiple objects to show their links together, or deselect everything to clear the arrows. The overlay shows direct links in the editor.

## Build on Windows

Use Geode SDK 6.1.0, the Geode CLI, CMake 3.25 or newer, and a Visual Studio C++ toolchain. Set `GEODE_SDK` to the SDK folder. Run these commands from the extracted project directory.

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
Get-ChildItem build -Recurse -Filter rideeego.editor-id-finder.geode
```

Install the resulting `rideeego.editor-id-finder.geode` in Geode, then restart Geometry Dash.
