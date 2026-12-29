# Voxel Octree module

Adds a first-class `VoxelOctree` `Node3D` type and an integrated editor dock to Godot.

## Features

- Sparse octree of cubic voxels with sizes 1, 2, 4, 8, 16, 32 and 64.
- Per-face texture tiles using Godot's native `Texture2D` resources. Assign a plain
  `Texture2D` for a whole face or an `AtlasTexture` to use a tile from a texture atlas.
- Automatic `ArrayMesh` generation grouped into surfaces by atlas texture, with
  `StandardMaterial3D` materials and size-based fallback colors.
- Optional pixel-art top face mapping (`top_face_mode`): standard, or the original
  project's two stretched outer-quarter strip variants selected explicitly or automatically
  from the active camera direction for tilted orthographic pixel-art cameras.
- Raycasting, grid/ground snapping, line placement helpers and full scene/resource
  serialization (including embedded `AtlasTexture` tiles).
- Script API for creating, editing and querying voxels and faces.
- **Voxel Octree** editor dock:
  - Draw (`D`), Erase (`E`), Paint face (`P`) and None tools.
  - Shift + left-drag line drawing and erasing.
  - Voxel size selector stored on the node.
  - Project texture browser and atlas tile picker (tile size configurable) using
    Godot texture thumbnails and icon regions.
  - Hover cell and face previews in the 3D viewport, plus a coordinate overlay.
  - Undo/redo integration through `EditorUndoRedoManager`.

## Usage

1. Add a `VoxelOctree` node to a 3D scene.
2. Select it to open the **Voxel Octree** dock.
3. Choose a tool and voxel size.
4. Optionally select a project texture and an atlas tile in the dock.
5. Left-click in the 3D viewport to place, erase or paint voxels.

From scripts:

```gdscript
var octree := VoxelOctree.new()
octree.set_voxel(Vector3i(0, 0, 0), 16, preload("res://textures/grass_tile.png"))
var tile := AtlasTexture.new()
tile.atlas = preload("res://textures/tiles.png")
tile.region = Rect2(16, 0, 16, 16)
octree.set_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree.FACE_POS_Y, tile)
add_child(octree)
```
