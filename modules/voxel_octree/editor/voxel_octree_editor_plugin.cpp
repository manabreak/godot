/**************************************************************************/
/*  voxel_octree_editor_plugin.cpp                                        */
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

#include "voxel_octree_editor_plugin.h"

#include "core/input/input.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/os/keyboard.h"
#include "editor/docks/editor_dock_manager.h"
#include "editor/editor_node.h"
#include "editor/editor_string_names.h"
#include "editor/editor_undo_redo_manager.h"
#include "editor/file_system/editor_file_system.h"
#include "editor/themes/editor_scale.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/visual_instance_3d.h"
#include "scene/gui/box_container.h"
#include "scene/gui/button.h"
#include "scene/gui/item_list.h"
#include "scene/gui/label.h"
#include "scene/gui/option_button.h"
#include "scene/gui/separator.h"
#include "scene/gui/spin_box.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/material.h"
#include "scene/resources/mesh.h"
#include "servers/text/text_server.h"

#include <algorithm>

using namespace voxel_octree;

namespace {

struct EditorFaceDef {
	Vector3 normal;
	Vector3 corners[4];
};

const EditorFaceDef EDITOR_FACE_DEFS[FACE_COUNT] = {
	{ Vector3(1, 0, 0), { Vector3(1, 0, 1), Vector3(1, 0, 0), Vector3(1, 1, 0), Vector3(1, 1, 1) } },
	{ Vector3(-1, 0, 0), { Vector3(0, 0, 0), Vector3(0, 0, 1), Vector3(0, 1, 1), Vector3(0, 1, 0) } },
	{ Vector3(0, 1, 0), { Vector3(0, 1, 1), Vector3(1, 1, 1), Vector3(1, 1, 0), Vector3(0, 1, 0) } },
	{ Vector3(0, -1, 0), { Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(1, 0, 1), Vector3(0, 0, 1) } },
	{ Vector3(0, 0, 1), { Vector3(0, 0, 1), Vector3(1, 0, 1), Vector3(1, 1, 1), Vector3(0, 1, 1) } },
	{ Vector3(0, 0, -1), { Vector3(1, 0, 0), Vector3(0, 0, 0), Vector3(0, 1, 0), Vector3(1, 1, 0) } },
};

real_t editor_face_shade(const Vector3 &p_normal) {
	if (p_normal.y > 0.5) {
		return 1.0;
	}
	if (p_normal.y < -0.5) {
		return 0.45;
	}
	if (Math::abs(p_normal.x) > 0.5) {
		return 0.80;
	}
	return 0.66;
}

String face_name(Face p_face) {
	switch (p_face) {
		case Face::POS_X:
			return "+X";
		case Face::NEG_X:
			return "-X";
		case Face::POS_Y:
			return "+Y";
		case Face::NEG_Y:
			return "-Y";
		case Face::POS_Z:
			return "+Z";
		case Face::NEG_Z:
			return "-Z";
		case Face::COUNT:
			break;
	}
	return "?";
}

bool is_texture_extension(const String &p_extension) {
	const String extension = p_extension.to_lower();
	return extension == "png" || extension == "jpg" || extension == "jpeg" ||
			extension == "webp" || extension == "svg" || extension == "bmp" ||
			extension == "tga" || extension == "exr" || extension == "hdr" ||
			extension == "dds" || extension == "ktx" || extension == "gif";
}

void set_tool_button_pressed(Button *p_button, bool p_pressed) {
	if (p_button != nullptr) {
		p_button->set_pressed_no_signal(p_pressed);
	}
}

} // namespace

VoxelOctreeEditor::VoxelOctreeEditor() {
	set_name("Voxel Octree");
	set_title("Voxel Octree");
	set_icon_name("VoxelOctreeDock");
	set_default_slot(EditorDock::DOCK_SLOT_RIGHT_UL);
	set_available_layouts(EditorDock::DOCK_LAYOUT_VERTICAL | EditorDock::DOCK_LAYOUT_FLOATING);
	set_global(false);
	set_transient(true);
	set_custom_minimum_size(Size2(280 * EDSCALE, 0));

	_build_ui();

	if (EditorFileSystem::get_singleton() != nullptr) {
		EditorFileSystem::get_singleton()->connect(SNAME("filesystem_changed"), callable_mp(this, &VoxelOctreeEditor::_on_filesystem_changed));
	}
}

VoxelOctreeEditor::~VoxelOctreeEditor() {
	if (EditorFileSystem::get_singleton() != nullptr) {
		const Callable callback = callable_mp(this, &VoxelOctreeEditor::_on_filesystem_changed);
		if (EditorFileSystem::get_singleton()->is_connected(SNAME("filesystem_changed"), callback)) {
			EditorFileSystem::get_singleton()->disconnect(SNAME("filesystem_changed"), callback);
		}
	}
	_detach_node();
}

void VoxelOctreeEditor::_build_ui() {
	VBoxContainer *root = memnew(VBoxContainer);
	root->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	root->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	add_child(root);

	// Tool row.
	HBoxContainer *tool_row = memnew(HBoxContainer);
	root->add_child(tool_row);

	tool_group.instantiate();
	tool_group->set_allow_unpress(false);

	draw_button = memnew(Button);
	draw_button->set_text("Draw (D)");
	draw_button->set_toggle_mode(true);
	draw_button->set_button_group(tool_group);
	draw_button->set_tooltip_text("Draw voxels. Hold Shift while dragging to place a line.");
	draw_button->set_pressed_no_signal(tool == TOOL_DRAW);
	draw_button->connect(SNAME("pressed"), callable_mp(this, &VoxelOctreeEditor::_on_draw_pressed));
	tool_row->add_child(draw_button);

	erase_button = memnew(Button);
	erase_button->set_text("Erase (E)");
	erase_button->set_toggle_mode(true);
	erase_button->set_button_group(tool_group);
	erase_button->set_tooltip_text("Erase voxels. Hold Shift while dragging to erase a line.");
	erase_button->connect(SNAME("pressed"), callable_mp(this, &VoxelOctreeEditor::_on_erase_pressed));
	tool_row->add_child(erase_button);

	paint_button = memnew(Button);
	paint_button->set_text("Paint (P)");
	paint_button->set_toggle_mode(true);
	paint_button->set_button_group(tool_group);
	paint_button->set_tooltip_text("Paint the selected texture onto one voxel face.");
	paint_button->connect(SNAME("pressed"), callable_mp(this, &VoxelOctreeEditor::_on_paint_pressed));
	tool_row->add_child(paint_button);

	none_button = memnew(Button);
	none_button->set_text("None");
	none_button->set_toggle_mode(true);
	none_button->set_button_group(tool_group);
	none_button->set_tooltip_text("Disable the voxel editing tool.");
	none_button->connect(SNAME("pressed"), callable_mp(this, &VoxelOctreeEditor::_on_none_pressed));
	tool_row->add_child(none_button);

	root->add_child(memnew(HSeparator));

	// Voxel size and stats.
	HBoxContainer *size_row = memnew(HBoxContainer);
	root->add_child(size_row);
	Label *size_label = memnew(Label);
	size_label->set_text("Voxel size:");
	size_row->add_child(size_label);
	voxel_size_option = memnew(OptionButton);
	voxel_size_option->set_tooltip_text("Voxel size used when drawing. Cells keep their own size when resized.");
	for (int size : VALID_VOXEL_SIZES) {
		voxel_size_option->add_item(String::num(size), size);
	}
	voxel_size_option->connect(SNAME("item_selected"), callable_mp(this, &VoxelOctreeEditor::_on_voxel_size_selected));
	size_row->add_child(voxel_size_option);

	voxel_count_label = memnew(Label);
	voxel_count_label->set_text("Voxels: 0");
	root->add_child(voxel_count_label);

	selected_tile_label = memnew(Label);
	selected_tile_label->set_text("No tile selected (untextured)");
	selected_tile_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(selected_tile_label);

	status_label = memnew(Label);
	status_label->set_text("D draw, E erase, P paint. Shift + left-drag draws a line. Undo/Redo uses the editor history.");
	status_label->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
	root->add_child(status_label);

	root->add_child(memnew(HSeparator));

	// Project textures.
	HBoxContainer *texture_header = memnew(HBoxContainer);
	root->add_child(texture_header);
	Label *texture_title = memnew(Label);
	texture_title->set_text("Textures");
	texture_title->set_h_size_flags(Control::SIZE_EXPAND_FILL);
	texture_header->add_child(texture_title);
	Button *refresh_button = memnew(Button);
	refresh_button->set_text("Refresh");
	refresh_button->set_tooltip_text("Rescan project textures.");
	refresh_button->connect(SNAME("pressed"), callable_mp(this, &VoxelOctreeEditor::_on_refresh_textures_pressed));
	texture_header->add_child(refresh_button);

	texture_list = memnew(ItemList);
	texture_list->set_icon_mode(ItemList::ICON_MODE_TOP);
	texture_list->set_max_columns(2);
	texture_list->set_same_column_width(true);
	texture_list->set_fixed_icon_size(Size2i(int(64 * EDSCALE), int(64 * EDSCALE)));
	texture_list->set_custom_minimum_size(Size2(0, 150 * EDSCALE));
	texture_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	texture_list->connect(SNAME("item_selected"), callable_mp(this, &VoxelOctreeEditor::_on_texture_selected));
	root->add_child(texture_list);

	// Atlas tile picker for the selected texture.
	HBoxContainer *tile_row = memnew(HBoxContainer);
	root->add_child(tile_row);
	Label *tile_size_label = memnew(Label);
	tile_size_label->set_text("Tile size:");
	tile_row->add_child(tile_size_label);
	tile_size_spin = memnew(SpinBox);
	tile_size_spin->set_min(1);
	tile_size_spin->set_max(4096);
	tile_size_spin->set_step(1);
	tile_size_spin->set_value(16);
	tile_size_spin->set_tooltip_text("Cell size in pixels when splitting the selected texture into atlas tiles.");
	tile_size_spin->connect(SNAME("value_changed"), callable_mp(this, &VoxelOctreeEditor::_on_tile_size_changed));
	tile_row->add_child(tile_size_spin);
	use_whole_texture_button = memnew(Button);
	use_whole_texture_button->set_text("Whole Texture");
	use_whole_texture_button->set_tooltip_text("Use the whole selected texture as the voxel face texture.");
	use_whole_texture_button->connect(SNAME("pressed"), callable_mp(this, &VoxelOctreeEditor::_on_use_whole_texture_pressed));
	tile_row->add_child(use_whole_texture_button);

	tile_list = memnew(ItemList);
	tile_list->set_icon_mode(ItemList::ICON_MODE_TOP);
	tile_list->set_max_columns(4);
	tile_list->set_same_column_width(true);
	tile_list->set_fixed_icon_size(Size2i(int(48 * EDSCALE), int(48 * EDSCALE)));
	tile_list->set_custom_minimum_size(Size2(0, 130 * EDSCALE));
	tile_list->set_v_size_flags(Control::SIZE_EXPAND_FILL);
	tile_list->connect(SNAME("item_selected"), callable_mp(this, &VoxelOctreeEditor::_on_tile_selected));
	root->add_child(tile_list);

	_refresh_texture_list();
	_update_ui();
}

void VoxelOctreeEditor::_refresh_texture_list() {
	if (texture_list == nullptr) {
		return;
	}
	texture_list->clear();

	Vector<String> paths;
	EditorFileSystem *editor_file_system = EditorFileSystem::get_singleton();
	if (editor_file_system != nullptr && editor_file_system->get_filesystem() != nullptr) {
		const auto collect = [&](auto &self, EditorFileSystemDirectory *p_dir) -> void {
			if (p_dir == nullptr) {
				return;
			}
			for (int i = 0; i < p_dir->get_file_count(); ++i) {
				const String path = p_dir->get_file_path(i);
				if (is_texture_extension(path.get_extension())) {
					paths.push_back(path);
				}
			}
			for (int i = 0; i < p_dir->get_subdir_count(); ++i) {
				self(self, p_dir->get_subdir(i));
			}
		};
		collect(collect, editor_file_system->get_filesystem());
	}
	paths.sort();

	for (const String &path : paths) {
		const Ref<Texture2D> texture = ResourceLoader::load(path);
		if (texture.is_null()) {
			continue;
		}
		const int item = texture_list->add_item(path.get_file(), texture);
		texture_list->set_item_metadata(item, path);
		texture_list->set_item_tooltip(item, path);
	}
}

void VoxelOctreeEditor::_populate_atlas_tiles() {
	if (tile_list == nullptr) {
		return;
	}
	tile_list->clear();
	if (selected_texture.is_null() || tile_size_spin == nullptr) {
		return;
	}
	const int cell_size = int(tile_size_spin->get_value());
	if (cell_size <= 0) {
		return;
	}
	const int width = selected_texture->get_width();
	const int height = selected_texture->get_height();
	const int columns = width / cell_size;
	const int rows = height / cell_size;
	int index = 0;
	for (int row = 0; row < rows; ++row) {
		for (int column = 0; column < columns; ++column) {
			const Rect2 region(column * cell_size, row * cell_size, cell_size, cell_size);
			const int item = tile_list->add_item(String::num(index), selected_texture);
			tile_list->set_item_icon_region(item, region);
			tile_list->set_item_metadata(item, region);
			tile_list->set_item_tooltip(item, vformat("#%d  x=%d y=%d  %dx%d", index, int(region.position.x), int(region.position.y), cell_size, cell_size));
			++index;
		}
	}
}

void VoxelOctreeEditor::_update_selected_tile_label() {
	if (selected_tile_label == nullptr) {
		return;
	}
	if (selected_tile.is_valid()) {
		if (selected_tile_index >= 0 && selected_texture.is_valid()) {
			selected_tile_label->set_text(vformat("Atlas tile #%d from %s (%dx%d)", selected_tile_index, selected_texture_path.get_file(), selected_texture->get_width(), selected_texture->get_height()));
		} else if (selected_texture.is_valid()) {
			selected_tile_label->set_text(vformat("Whole texture %s (%dx%d)", selected_texture_path.get_file(), selected_texture->get_width(), selected_texture->get_height()));
		} else {
			selected_tile_label->set_text("Selected tile");
		}
	} else {
		selected_tile_label->set_text("No tile selected (untextured)");
	}
}

void VoxelOctreeEditor::_update_ui() {
	const bool has_node = node != nullptr;
	if (voxel_size_option != nullptr) {
		voxel_size_option->set_disabled(!has_node);
	}
	if (!has_node) {
		if (voxel_count_label != nullptr) {
			voxel_count_label->set_text("Voxels: 0");
		}
		_update_selected_tile_label();
		return;
	}
	voxel_size = node->get_voxel_size();
	if (voxel_size_option != nullptr) {
		const int index = voxel_size_option->get_item_index(voxel_size);
		if (index >= 0) {
			voxel_size_option->select(index);
		}
	}
	if (voxel_count_label != nullptr) {
		voxel_count_label->set_text(vformat("Voxels: %d", node->get_voxel_count()));
	}
	_update_selected_tile_label();
}

void VoxelOctreeEditor::_on_tool_button_pressed(Tool p_tool) {
	_set_tool(p_tool);
}

void VoxelOctreeEditor::_on_draw_pressed() {
	_on_tool_button_pressed(TOOL_DRAW);
}

void VoxelOctreeEditor::_on_erase_pressed() {
	_on_tool_button_pressed(TOOL_ERASE);
}

void VoxelOctreeEditor::_on_paint_pressed() {
	_on_tool_button_pressed(TOOL_PAINT);
}

void VoxelOctreeEditor::_on_none_pressed() {
	_on_tool_button_pressed(TOOL_NONE);
}

void VoxelOctreeEditor::_set_tool(Tool p_tool) {
	if (tool == p_tool) {
		return;
	}
	tool = p_tool;
	_cancel_operation();
	set_tool_button_pressed(draw_button, tool == TOOL_DRAW);
	set_tool_button_pressed(erase_button, tool == TOOL_ERASE);
	set_tool_button_pressed(paint_button, tool == TOOL_PAINT);
	set_tool_button_pressed(none_button, tool == TOOL_NONE);
	if (tool == TOOL_NONE) {
		_clear_preview();
	}
	if (status_label != nullptr) {
		switch (tool) {
			case TOOL_DRAW:
				status_label->set_text("Draw: left-click to place a voxel, Shift + drag for a line.");
				break;
			case TOOL_ERASE:
				status_label->set_text("Erase: left-click a voxel, Shift + drag to erase a line.");
				break;
			case TOOL_PAINT:
				status_label->set_text("Paint: left-click a voxel face to assign the selected tile.");
				break;
			case TOOL_NONE:
				status_label->set_text("No voxel tool active. Select Draw, Erase or Paint to edit.");
				break;
		}
	}
}

void VoxelOctreeEditor::_on_voxel_size_selected(int p_index) {
	if (node == nullptr || voxel_size_option == nullptr) {
		return;
	}
	const int new_size = voxel_size_option->get_item_id(p_index);
	if (!OctreeData::is_valid_size(new_size)) {
		return;
	}
	const int old_size = node->get_voxel_size();
	if (new_size == old_size) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action("Set Voxel Size");
	undo_redo->add_do_method(node, "set_voxel_size", new_size);
	undo_redo->add_undo_method(node, "set_voxel_size", old_size);
	undo_redo->commit_action();
	if (tile_size_spin != nullptr) {
		tile_size_spin->set_value(new_size);
	}
	_update_ui();
}

void VoxelOctreeEditor::_on_refresh_textures_pressed() {
	_refresh_texture_list();
}

void VoxelOctreeEditor::_on_texture_selected(int p_index) {
	if (texture_list == nullptr) {
		return;
	}
	const String path = texture_list->get_item_metadata(p_index);
	if (path.is_empty()) {
		return;
	}
	const Ref<Texture2D> texture = ResourceLoader::load(path);
	if (texture.is_null()) {
		return;
	}
	selected_texture_path = path;
	selected_texture = texture;
	selected_tile = selected_texture;
	selected_tile_index = -1;
	if (tile_size_spin != nullptr && node != nullptr) {
		tile_size_spin->set_value(node->get_voxel_size());
	}
	_populate_atlas_tiles();
	_update_selected_tile_label();
}

void VoxelOctreeEditor::_on_tile_selected(int p_index) {
	if (tile_list == nullptr || selected_texture.is_null()) {
		return;
	}
	const Variant region_variant = tile_list->get_item_metadata(p_index);
	if (region_variant.get_type() != Variant::RECT2) {
		return;
	}
	const Rect2 region = region_variant;
	if (region.size.x <= 0 || region.size.y <= 0) {
		return;
	}
	Ref<AtlasTexture> atlas_texture;
	atlas_texture.instantiate();
	atlas_texture->set_atlas(selected_texture);
	atlas_texture->set_region(region);
	atlas_texture->set_filter_clip(true);
	selected_tile = atlas_texture;
	selected_tile_index = p_index;
	_update_selected_tile_label();
}

void VoxelOctreeEditor::_on_use_whole_texture_pressed() {
	if (selected_texture.is_null()) {
		return;
	}
	selected_tile = selected_texture;
	selected_tile_index = -1;
	if (tile_list != nullptr) {
		tile_list->deselect_all();
	}
	_update_selected_tile_label();
}

void VoxelOctreeEditor::_on_tile_size_changed(double /*p_value*/) {
	_populate_atlas_tiles();
}

void VoxelOctreeEditor::_on_node_changed() {
	_update_ui();
}

void VoxelOctreeEditor::_on_filesystem_changed() {
	if (is_dock_open()) {
		_refresh_texture_list();
	}
}

void VoxelOctreeEditor::_detach_node() {
	if (node != nullptr) {
		const Callable callback = callable_mp(this, &VoxelOctreeEditor::_on_node_changed);
		if (node->is_connected(SNAME("changed"), callback)) {
			node->disconnect(SNAME("changed"), callback);
		}
	}
	_cancel_operation();
	_clear_preview();
	_destroy_preview_instances();
	node = nullptr;
	hover_cell.reset();
	hover_face.reset();
}

void VoxelOctreeEditor::edit(VoxelOctree *p_node) {
	if (node == p_node) {
		_update_ui();
		return;
	}
	_detach_node();
	node = p_node;
	if (node != nullptr) {
		node->connect(SNAME("changed"), callable_mp(this, &VoxelOctreeEditor::_on_node_changed));
		voxel_size = node->get_voxel_size();
		if (tile_size_spin != nullptr) {
			tile_size_spin->set_value(voxel_size);
		}
		_ensure_preview_instances();
	}
	_update_ui();
}

void VoxelOctreeEditor::make_visible() {
	EditorDock::make_visible();
	_update_ui();
}

void VoxelOctreeEditor::cancel_operation() {
	_cancel_operation();
}

void VoxelOctreeEditor::clear_preview() {
	_clear_preview();
}

void VoxelOctreeEditor::_cancel_operation() {
	line_start.reset();
	line_cells.clear();
}

void VoxelOctreeEditor::_ensure_preview_instances() {
	if (node == nullptr || preview_cells_instance != nullptr) {
		return;
	}

	if (preview_cells_material.is_null()) {
		preview_cells_material.instantiate();
		preview_cells_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
		preview_cells_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		preview_cells_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
		preview_cells_material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		preview_cells_material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
	}
	if (preview_face_material.is_null()) {
		preview_face_material.instantiate();
		preview_face_material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
		preview_face_material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
		preview_face_material->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
		preview_face_material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
		preview_face_material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
	}

	preview_cells_instance = memnew(MeshInstance3D);
	preview_cells_instance->set_name("VoxelPreviewCells");
	preview_cells_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	node->add_child(preview_cells_instance, false, Node::INTERNAL_MODE_FRONT);

	preview_face_instance = memnew(MeshInstance3D);
	preview_face_instance->set_name("VoxelPreviewFace");
	preview_face_instance->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	node->add_child(preview_face_instance, false, Node::INTERNAL_MODE_FRONT);
}

void VoxelOctreeEditor::_destroy_preview_instances() {
	if (preview_cells_instance != nullptr) {
		if (preview_cells_instance->get_parent() != nullptr) {
			preview_cells_instance->get_parent()->remove_child(preview_cells_instance);
		}
		memdelete(preview_cells_instance);
		preview_cells_instance = nullptr;
	}
	if (preview_face_instance != nullptr) {
		if (preview_face_instance->get_parent() != nullptr) {
			preview_face_instance->get_parent()->remove_child(preview_face_instance);
		}
		memdelete(preview_face_instance);
		preview_face_instance = nullptr;
	}
}

void VoxelOctreeEditor::_clear_preview() {
	preview_mode = 0;
	preview_cells_cache.clear();
	preview_face_cell_cache.reset();
	preview_face_cache.reset();
	if (preview_cells_instance != nullptr) {
		preview_cells_instance->set_mesh(Ref<Mesh>());
	}
	if (preview_face_instance != nullptr) {
		preview_face_instance->set_mesh(Ref<Mesh>());
	}
}

Color VoxelOctreeEditor::_preview_color() const {
	switch (tool) {
		case TOOL_DRAW:
			return Color(0.35, 0.85, 1.0);
		case TOOL_ERASE:
			return Color(1.0, 0.32, 0.28);
		case TOOL_PAINT:
			return Color(1.0, 0.82, 0.28);
		case TOOL_NONE:
			break;
	}
	return Color(1, 1, 1);
}

Ref<ArrayMesh> VoxelOctreeEditor::_build_cell_preview_mesh(const Vector<Cell> &p_cells, const Color &p_color) const {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	if (p_cells.is_empty()) {
		return mesh;
	}
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedColorArray colors;
	PackedInt32Array indices;
	vertices.reserve(p_cells.size() * 24);
	normals.reserve(p_cells.size() * 24);
	colors.reserve(p_cells.size() * 24);
	indices.reserve(p_cells.size() * 36);
	for (const Cell &cell : p_cells) {
		const Vector3 min_corner = cell.min_corner_world();
		const Vector3 side = cell.max_corner_world() - min_corner;
		for (int face_index = 0; face_index < FACE_COUNT; ++face_index) {
			const EditorFaceDef &face = EDITOR_FACE_DEFS[face_index];
			const int base_vertex = vertices.size();
			const real_t shade = 0.65 + 0.35 * editor_face_shade(face.normal);
			const Color vertex_color(p_color.r * shade, p_color.g * shade, p_color.b * shade, p_color.a);
			for (int corner = 0; corner < 4; ++corner) {
				vertices.push_back(min_corner + face.corners[corner] * side);
				normals.push_back(face.normal);
				colors.push_back(vertex_color);
			}
			indices.push_back(base_vertex + 0);
			indices.push_back(base_vertex + 2);
			indices.push_back(base_vertex + 1);
			indices.push_back(base_vertex + 0);
			indices.push_back(base_vertex + 3);
			indices.push_back(base_vertex + 2);
		}
	}
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_INDEX] = indices;
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh->surface_set_material(0, preview_cells_material);
	return mesh;
}

Ref<ArrayMesh> VoxelOctreeEditor::_build_face_preview_mesh(const Cell &p_cell, Face p_face, const Color &p_color) const {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	const int face_index = voxel_octree::face_index(p_face);
	if (face_index < 0 || face_index >= FACE_COUNT) {
		return mesh;
	}
	const EditorFaceDef &face = EDITOR_FACE_DEFS[face_index];
	const Vector3 min_corner = p_cell.min_corner_world();
	const Vector3 side = p_cell.max_corner_world() - min_corner;
	const Vector3 center = min_corner + side * 0.5;
	const Vector3 normal = face.normal;
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedColorArray colors;
	for (int corner = 0; corner < 4; ++corner) {
		Vector3 position = min_corner + face.corners[corner] * side;
		position = center + (position - center) * 1.01 + normal * 0.01;
		vertices.push_back(position);
		normals.push_back(normal);
		uvs.push_back(Vector2((corner == 1 || corner == 2) ? 1.0 : 0.0, corner >= 2 ? 0.0 : 1.0));
		colors.push_back(p_color);
	}
	PackedInt32Array indices = { 0, 1, 2, 0, 2, 3 };
	Array arrays;
	arrays.resize(Mesh::ARRAY_MAX);
	arrays[Mesh::ARRAY_VERTEX] = vertices;
	arrays[Mesh::ARRAY_NORMAL] = normals;
	arrays[Mesh::ARRAY_TEX_UV] = uvs;
	arrays[Mesh::ARRAY_COLOR] = colors;
	arrays[Mesh::ARRAY_INDEX] = indices;
	mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
	mesh->surface_set_material(0, preview_face_material);
	return mesh;
}

void VoxelOctreeEditor::_set_preview_cells(const Vector<Cell> &p_cells, const Color &p_color) {
	if (p_cells.is_empty()) {
		_clear_preview();
		return;
	}
	const Color color(p_color.r, p_color.g, p_color.b, 0.55);
	bool same = preview_mode == 1 && preview_color_cache == color && preview_cells_cache.size() == p_cells.size();
	if (same) {
		for (int i = 0; i < p_cells.size(); ++i) {
			if (!(preview_cells_cache[i] == p_cells[i])) {
				same = false;
				break;
			}
		}
	}
	if (same) {
		return;
	}
	_ensure_preview_instances();
	if (preview_cells_instance == nullptr) {
		return;
	}
	preview_mode = 1;
	preview_color_cache = color;
	preview_cells_cache = p_cells;
	preview_face_cell_cache.reset();
	preview_face_cache.reset();
	preview_cells_instance->set_mesh(_build_cell_preview_mesh(p_cells, color));
	if (preview_face_instance != nullptr) {
		preview_face_instance->set_mesh(Ref<Mesh>());
	}
}

void VoxelOctreeEditor::_set_preview_face(const Cell &p_cell, Face p_face, const Color &p_color) {
	if (!p_cell.size) {
		_clear_preview();
		return;
	}
	const Color color(p_color.r, p_color.g, p_color.b, 0.72);
	const bool same = preview_mode == 2 && preview_color_cache == color &&
			preview_face_cell_cache.has_value() && preview_face_cache.has_value() &&
			*preview_face_cell_cache == p_cell && *preview_face_cache == p_face;
	if (same) {
		return;
	}
	_ensure_preview_instances();
	if (preview_face_instance == nullptr) {
		return;
	}
	preview_mode = 2;
	preview_color_cache = color;
	preview_face_cell_cache = p_cell;
	preview_face_cache = p_face;
	preview_cells_cache.clear();
	preview_face_instance->set_mesh(_build_face_preview_mesh(p_cell, p_face, color));
	if (preview_cells_instance != nullptr) {
		preview_cells_instance->set_mesh(Ref<Mesh>());
	}
}

void VoxelOctreeEditor::_update_preview_for_hover() {
	if (node == nullptr || tool == TOOL_NONE) {
		_clear_preview();
		return;
	}
	const Color color = _preview_color();
	if (tool == TOOL_PAINT) {
		if (hover_cell.has_value() && hover_face.has_value() && node->has_voxel(hover_cell->coord, hover_cell->size)) {
			_set_preview_face(*hover_cell, *hover_face, color);
		} else {
			_clear_preview();
		}
		return;
	}
	Vector<Cell> cells;
	if (line_start.has_value() && !line_cells.is_empty()) {
		cells = line_cells;
	} else if (hover_cell.has_value()) {
		cells.push_back(*hover_cell);
	}
	if (cells.is_empty()) {
		_clear_preview();
	} else {
		_set_preview_cells(cells, color);
	}
}

bool VoxelOctreeEditor::_ray_from_camera(Camera3D *p_camera, const Point2 &p_point, Vector3 &r_origin, Vector3 &r_direction) const {
	if (node == nullptr || p_camera == nullptr) {
		return false;
	}
	const Transform3D inverse = node->get_global_transform().affine_inverse();
	r_origin = inverse.xform(p_camera->project_ray_origin(p_point));
	r_direction = inverse.basis.xform(p_camera->project_ray_normal(p_point)).normalized();
	return r_direction.length_squared() > 0.0000001;
}

std::optional<Cell> VoxelOctreeEditor::_target_cell_for_tool(const Vector3 &p_origin, const Vector3 &p_direction) const {
	if (node == nullptr) {
		return std::nullopt;
	}
	const std::optional<RayHit> hit = node->raycast_local_hit(p_origin, p_direction);
	if (tool == TOOL_ERASE) {
		if (!hit) {
			return std::nullopt;
		}
		return hit->cell;
	}
	if (tool == TOOL_DRAW) {
		const int size = node->get_voxel_size();
		if (hit) {
			return adjacent_voxel_cell(*hit, size);
		}
		if (p_direction.y >= -1.0e-6) {
			return std::nullopt;
		}
		const real_t distance = -p_origin.y / p_direction.y;
		if (distance < 0.0) {
			return std::nullopt;
		}
		return ground_voxel_cell(p_origin + p_direction * distance, size);
	}
	if (tool == TOOL_PAINT && hit) {
		return hit->cell;
	}
	return std::nullopt;
}

void VoxelOctreeEditor::_update_hover(Camera3D *p_camera, const Point2 &p_point) {
	hover_cell.reset();
	hover_face.reset();
	if (node == nullptr) {
		_clear_preview();
		return;
	}
	if (tool == TOOL_NONE) {
		_clear_preview();
		return;
	}
	Vector3 origin;
	Vector3 direction;
	if (!_ray_from_camera(p_camera, p_point, origin, direction)) {
		line_start.reset();
		line_cells.clear();
		_update_preview_for_hover();
		return;
	}
	if (tool == TOOL_PAINT) {
		const std::optional<RayHit> hit = node->raycast_local_hit(origin, direction);
		if (hit) {
			const std::optional<Face> face = face_from_normal(hit->normal);
			if (face) {
				hover_cell = hit->cell;
				hover_face = *face;
			}
		}
		_update_preview_for_hover();
		return;
	}
	const std::optional<Cell> target = _target_cell_for_tool(origin, direction);
	if (target) {
		hover_cell = *target;
	}
	if (line_start.has_value()) {
		if (target) {
			line_cells = voxel_line_cells(*line_start, *target);
		}
	}
	_update_preview_for_hover();
}

void VoxelOctreeEditor::_commit_draw_cell(const Cell &p_cell) {
	if (node == nullptr || !node->can_set_voxel(p_cell.coord, p_cell.size)) {
		return;
	}
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action("Draw Voxel");
	undo_redo->add_do_method(node, "set_voxel", p_cell.coord, p_cell.size, selected_tile);
	undo_redo->add_undo_method(node, "erase_voxel", p_cell.coord, p_cell.size);
	undo_redo->commit_action();
}

void VoxelOctreeEditor::_commit_erase_cell(const Cell &p_cell) {
	if (node == nullptr || !node->has_voxel(p_cell.coord, p_cell.size)) {
		return;
	}
	const std::array<Ref<Texture2D>, FACE_COUNT> faces = node->get_face_textures(p_cell.coord, p_cell.size);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action("Erase Voxel");
	undo_redo->add_do_method(node, "erase_voxel", p_cell.coord, p_cell.size);
	undo_redo->add_undo_method(node, "set_voxel", p_cell.coord, p_cell.size, Ref<Texture2D>());
	for (int face = 0; face < FACE_COUNT; ++face) {
		if (faces[face].is_valid()) {
			undo_redo->add_undo_method(node, "set_face_texture", p_cell.coord, p_cell.size, face, faces[face]);
		}
	}
	undo_redo->commit_action();
}

void VoxelOctreeEditor::_commit_paint_face(const Cell &p_cell, Face p_face) {
	if (node == nullptr || selected_tile.is_null()) {
		return;
	}
	const int face_index = voxel_octree::face_index(p_face);
	if (face_index < 0 || face_index >= FACE_COUNT) {
		return;
	}
	const Ref<Texture2D> previous = node->get_face_texture(p_cell.coord, p_cell.size, face_index);
	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	undo_redo->create_action("Paint Voxel Face");
	undo_redo->add_do_method(node, "set_face_texture", p_cell.coord, p_cell.size, face_index, selected_tile);
	undo_redo->add_undo_method(node, "set_face_texture", p_cell.coord, p_cell.size, face_index, previous);
	undo_redo->commit_action();
}

void VoxelOctreeEditor::_commit_line() {
	if (node == nullptr || line_cells.is_empty()) {
		return;
	}
	Vector<Cell> cells;
	for (const Cell &cell : line_cells) {
		bool duplicate = false;
		for (const Cell &existing : cells) {
			if (existing == cell) {
				duplicate = true;
				break;
			}
		}
		if (duplicate) {
			continue;
		}
		if (tool == TOOL_DRAW && node->can_set_voxel(cell.coord, cell.size)) {
			cells.push_back(cell);
		} else if (tool == TOOL_ERASE && node->has_voxel(cell.coord, cell.size)) {
			cells.push_back(cell);
		}
	}
	if (cells.is_empty()) {
		return;
	}

	EditorUndoRedoManager *undo_redo = EditorUndoRedoManager::get_singleton();
	if (tool == TOOL_DRAW) {
		undo_redo->create_action("Draw Voxel Line");
		for (const Cell &cell : cells) {
			undo_redo->add_do_method(node, "set_voxel", cell.coord, cell.size, selected_tile);
			undo_redo->add_undo_method(node, "erase_voxel", cell.coord, cell.size);
		}
		undo_redo->commit_action();
	} else if (tool == TOOL_ERASE) {
		Vector<std::array<Ref<Texture2D>, FACE_COUNT>> saved_faces;
		saved_faces.resize(cells.size());
		for (int i = 0; i < cells.size(); ++i) {
			saved_faces.ptrw()[i] = node->get_face_textures(cells[i].coord, cells[i].size);
		}
		undo_redo->create_action("Erase Voxel Line");
		for (const Cell &cell : cells) {
			undo_redo->add_do_method(node, "erase_voxel", cell.coord, cell.size);
		}
		for (int i = 0; i < cells.size(); ++i) {
			const Cell &cell = cells[i];
			undo_redo->add_undo_method(node, "set_voxel", cell.coord, cell.size, Ref<Texture2D>());
			for (int face = 0; face < FACE_COUNT; ++face) {
				if (saved_faces[i][face].is_valid()) {
					undo_redo->add_undo_method(node, "set_face_texture", cell.coord, cell.size, face, saved_faces[i][face]);
				}
			}
		}
		undo_redo->commit_action();
	}
}

String VoxelOctreeEditor::get_hover_text() const {
	if (node == nullptr || !hover_cell.has_value() || tool == TOOL_NONE) {
		return String();
	}
	if (tool == TOOL_PAINT) {
		if (!hover_face.has_value()) {
			return String();
		}
		return vformat("X: %d  Y: %d  Z: %d  (size %d)  Face: %s", hover_cell->coord.x, hover_cell->coord.y, hover_cell->coord.z, hover_cell->size, face_name(*hover_face));
	}
	return vformat("X: %d  Y: %d  Z: %d  (size %d)", hover_cell->coord.x, hover_cell->coord.y, hover_cell->coord.z, hover_cell->size);
}

EditorPlugin::AfterGUIInput VoxelOctreeEditor::forward_spatial_input_event(Camera3D *p_camera, const Ref<InputEvent> &p_event) {
	if (node == nullptr || p_camera == nullptr) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}
	if (Input::get_singleton() != nullptr && Input::get_singleton()->get_mouse_mode() == Input::MouseMode::MOUSE_MODE_CAPTURED) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}

	Ref<InputEventKey> key = p_event;
	if (key.is_valid() && key->is_pressed() && !key->is_echo() &&
			!key->is_ctrl_pressed() && !key->is_alt_pressed() && !key->is_meta_pressed()) {
		switch (key->get_keycode()) {
			case Key::D:
				_set_tool(TOOL_DRAW);
				accept_event();
				return EditorPlugin::AFTER_GUI_INPUT_STOP;
			case Key::E:
				_set_tool(TOOL_ERASE);
				accept_event();
				return EditorPlugin::AFTER_GUI_INPUT_STOP;
			case Key::P:
				_set_tool(TOOL_PAINT);
				accept_event();
				return EditorPlugin::AFTER_GUI_INPUT_STOP;
			case Key::ESCAPE:
				if (line_start.has_value()) {
					_cancel_operation();
					_clear_preview();
					accept_event();
					return EditorPlugin::AFTER_GUI_INPUT_STOP;
				}
				break;
			default:
				break;
		}
	}

	Ref<InputEventMouseButton> mb = p_event;
	if (mb.is_valid()) {
		if (mb->get_button_index() == MouseButton::LEFT) {
			if (mb->is_pressed()) {
				_update_hover(p_camera, mb->get_position());
				if (tool == TOOL_NONE) {
					return EditorPlugin::AFTER_GUI_INPUT_PASS;
				}
				if (tool == TOOL_PAINT) {
					if (hover_cell.has_value() && hover_face.has_value()) {
						_commit_paint_face(*hover_cell, *hover_face);
					}
					_update_preview_for_hover();
					return EditorPlugin::AFTER_GUI_INPUT_STOP;
				}
				if (!hover_cell.has_value()) {
					_update_preview_for_hover();
					return EditorPlugin::AFTER_GUI_INPUT_STOP;
				}
				if (mb->is_shift_pressed()) {
					line_start = *hover_cell;
					line_cells.clear();
					line_cells.push_back(*hover_cell);
					_update_preview_for_hover();
					return EditorPlugin::AFTER_GUI_INPUT_STOP;
				}
				if (tool == TOOL_DRAW) {
					_commit_draw_cell(*hover_cell);
				} else if (tool == TOOL_ERASE) {
					_commit_erase_cell(*hover_cell);
				}
				_update_preview_for_hover();
				return EditorPlugin::AFTER_GUI_INPUT_STOP;
			}
			if (line_start.has_value()) {
				_commit_line();
				_cancel_operation();
				_update_hover(p_camera, mb->get_position());
				_update_preview_for_hover();
				return EditorPlugin::AFTER_GUI_INPUT_STOP;
			}
		}
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}

	Ref<InputEventMouseMotion> motion = p_event;
	if (motion.is_valid()) {
		_update_hover(p_camera, motion->get_position());
		if (line_start.has_value()) {
			return EditorPlugin::AFTER_GUI_INPUT_STOP;
		}
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}

	return EditorPlugin::AFTER_GUI_INPUT_PASS;
}

void VoxelOctreeEditorPlugin::_bind_methods() {
}

void VoxelOctreeEditorPlugin::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_ENTER_TREE: {
			editor = memnew(VoxelOctreeEditor);
			EditorDockManager::get_singleton()->add_dock(editor);
			editor->close();
		} break;
		case NOTIFICATION_EXIT_TREE: {
			if (editor != nullptr) {
				EditorDockManager::get_singleton()->remove_dock(editor);
				memdelete(editor);
				editor = nullptr;
			}
		} break;
		default:
			break;
	}
}

EditorPlugin::AfterGUIInput VoxelOctreeEditorPlugin::forward_3d_gui_input(Camera3D *p_camera, const Ref<InputEvent> &p_event) {
	if (editor == nullptr) {
		return EditorPlugin::AFTER_GUI_INPUT_PASS;
	}
	return editor->forward_spatial_input_event(p_camera, p_event);
}

void VoxelOctreeEditorPlugin::forward_3d_draw_over_viewport(Control *p_overlay) {
	if (editor == nullptr || p_overlay == nullptr) {
		return;
	}
	const String text = editor->get_hover_text();
	if (text.is_empty()) {
		return;
	}
	Ref<Font> font = p_overlay->get_theme_font(SceneStringName(font), SNAME("Label"));
	const int font_size = p_overlay->get_theme_font_size(SceneStringName(font_size), SNAME("Label"));
	const Point2 position(20 * EDSCALE, p_overlay->get_size().y - 20 * EDSCALE);
	p_overlay->draw_string(font, position + Point2(1, 1), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(0, 0, 0, 0.8));
	p_overlay->draw_string(font, position + Point2(-1, -1), text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(0, 0, 0, 0.8));
	p_overlay->draw_string(font, position, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, Color(1, 1, 1, 1));
}

void VoxelOctreeEditorPlugin::edit(Object *p_object) {
	if (editor == nullptr) {
		return;
	}
	editor->edit(Object::cast_to<VoxelOctree>(p_object));
}

bool VoxelOctreeEditorPlugin::handles(Object *p_object) const {
	return p_object != nullptr && Object::cast_to<VoxelOctree>(p_object) != nullptr;
}

void VoxelOctreeEditorPlugin::make_visible(bool p_visible) {
	if (editor == nullptr) {
		return;
	}
	if (p_visible) {
		editor->make_visible();
	} else {
		editor->cancel_operation();
		editor->clear_preview();
		editor->close();
	}
}
