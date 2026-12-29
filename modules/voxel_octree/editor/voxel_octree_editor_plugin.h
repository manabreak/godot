/**************************************************************************/
/*  voxel_octree_editor_plugin.h                                          */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

#include "../voxel_octree.h"

#include "editor/docks/editor_dock.h"
#include "editor/plugins/editor_plugin.h"

class ArrayMesh;
class Button;
class ButtonGroup;
class Camera3D;
class ItemList;
class Label;
class MeshInstance3D;
class OptionButton;
class SpinBox;
class StandardMaterial3D;

class VoxelOctreeEditor : public EditorDock {
	GDCLASS(VoxelOctreeEditor, EditorDock);

public:
	enum Tool {
		TOOL_NONE,
		TOOL_DRAW,
		TOOL_ERASE,
		TOOL_PAINT,
	};

private:
	VoxelOctree *node = nullptr;
	Tool tool = TOOL_DRAW;
	int voxel_size = 16;

	Button *draw_button = nullptr;
	Button *erase_button = nullptr;
	Button *paint_button = nullptr;
	Button *none_button = nullptr;
	Ref<ButtonGroup> tool_group;

	OptionButton *voxel_size_option = nullptr;
	Label *voxel_count_label = nullptr;
	Label *selected_tile_label = nullptr;
	Label *status_label = nullptr;

	ItemList *texture_list = nullptr;
	ItemList *tile_list = nullptr;
	SpinBox *tile_size_spin = nullptr;
	Button *use_whole_texture_button = nullptr;

	Ref<Texture2D> selected_texture;
	String selected_texture_path;
	Ref<Texture2D> selected_tile;
	int selected_tile_index = -1;

	// Viewport editing state.
	std::optional<voxel_octree::Cell> hover_cell;
	std::optional<voxel_octree::Face> hover_face;
	std::optional<voxel_octree::Cell> line_start;
	Vector<voxel_octree::Cell> line_cells;

	// Preview instances live as internal children of the edited node and are never saved.
	MeshInstance3D *preview_cells_instance = nullptr;
	MeshInstance3D *preview_face_instance = nullptr;
	Ref<StandardMaterial3D> preview_cells_material;
	Ref<StandardMaterial3D> preview_face_material;
	int preview_mode = 0; // 0 = none, 1 = cells, 2 = face
	Vector<voxel_octree::Cell> preview_cells_cache;
	std::optional<voxel_octree::Cell> preview_face_cell_cache;
	std::optional<voxel_octree::Face> preview_face_cache;
	Color preview_color_cache;

	void _detach_node();
	void _ensure_preview_instances();
	void _destroy_preview_instances();

	void _build_ui();
	void _refresh_texture_list();
	void _populate_atlas_tiles();
	void _update_selected_tile_label();
	void _update_ui();

	void _on_tool_button_pressed(Tool p_tool);
	void _on_draw_pressed();
	void _on_erase_pressed();
	void _on_paint_pressed();
	void _on_none_pressed();
	void _on_voxel_size_selected(int p_index);
	void _on_refresh_textures_pressed();
	void _on_texture_selected(int p_index);
	void _on_tile_selected(int p_index);
	void _on_use_whole_texture_pressed();
	void _on_tile_size_changed(double p_value);
	void _on_node_changed();
	void _on_filesystem_changed();

	void _set_tool(Tool p_tool);
	void _cancel_operation();
	void _clear_preview();
	void _set_preview_cells(const Vector<voxel_octree::Cell> &p_cells, const Color &p_color);
	void _set_preview_face(const voxel_octree::Cell &p_cell, voxel_octree::Face p_face, const Color &p_color);
	Ref<ArrayMesh> _build_cell_preview_mesh(const Vector<voxel_octree::Cell> &p_cells, const Color &p_color) const;
	Ref<ArrayMesh> _build_face_preview_mesh(const voxel_octree::Cell &p_cell, voxel_octree::Face p_face, const Color &p_color) const;

	bool _ray_from_camera(Camera3D *p_camera, const Point2 &p_point, Vector3 &r_origin, Vector3 &r_direction) const;
	std::optional<voxel_octree::Cell> _target_cell_for_tool(const Vector3 &p_origin, const Vector3 &p_direction) const;
	Color _preview_color() const;
	void _update_hover(Camera3D *p_camera, const Point2 &p_point);
	void _update_preview_for_hover();
	void _commit_draw_cell(const voxel_octree::Cell &p_cell);
	void _commit_erase_cell(const voxel_octree::Cell &p_cell);
	void _commit_paint_face(const voxel_octree::Cell &p_cell, voxel_octree::Face p_face);
	void _commit_line();

public:
	VoxelOctreeEditor();
	~VoxelOctreeEditor();

	void edit(VoxelOctree *p_node);
	void make_visible();
	void cancel_operation();
	void clear_preview();
	String get_hover_text() const;

	EditorPlugin::AfterGUIInput forward_spatial_input_event(Camera3D *p_camera, const Ref<InputEvent> &p_event);
};

class VoxelOctreeEditorPlugin : public EditorPlugin {
	GDCLASS(VoxelOctreeEditorPlugin, EditorPlugin);

	VoxelOctreeEditor *editor = nullptr;

protected:
	void _notification(int p_what);
	static void _bind_methods();

public:
	String get_plugin_name() const override { return "VoxelOctree"; }
	VoxelOctreeEditor *get_voxel_octree_editor() const { return editor; }

	EditorPlugin::AfterGUIInput forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) override;
	void forward_3d_draw_over_viewport(Control *p_overlay) override;
	void edit(Object *p_object) override;
	bool handles(Object *p_object) const override;
	void make_visible(bool p_visible) override;
};
