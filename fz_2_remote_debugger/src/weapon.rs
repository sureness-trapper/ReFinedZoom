use std::time::Instant;

use egui::{Layout, TextBuffer};

use fz_2_common::messages::{ClientMessage, TimeStamp, WeaponData};

use crate::DebugServerClient;
use crate::history_data::HistoryData;

struct Data {
    zoom_multiplier: f32,
    sighted_transition_seconds: f32,
}

pub struct WeaponDebugger {
    data_history: HistoryData<Data>,
    test: f32,
    swing: bool,
    test_t: Instant,
    test_min: f64,
    test_max: f64,
    test_period: f64,
    last_data: Option<WeaponData>,
}

impl WeaponDebugger {
    pub fn new() -> Self {
        Self {
            data_history: Default::default(),
            test: 0.0,
            swing: false,
            test_t: Instant::now(),
            test_min: 0.0,
            test_max: 0.0,
            test_period: 0.0,
            last_data: None,
        }
    }

    pub fn update(&mut self, time_stamp: TimeStamp, weapon_data: WeaponData) {
        if let Some(zoom_data) = &weapon_data.zoom_data {
            self.data_history.push(time_stamp, Data {
                zoom_multiplier: zoom_data.multiplier,
                sighted_transition_seconds: zoom_data.sighted_transition_seconds,
            });
        }
        self.last_data = Some(weapon_data);
    }

    fn add_row(&mut self, ui: &mut egui::Ui, debug_server: &DebugServerClient, name: &str, f: impl Fn(&Data) -> f64) {
        ui.add(egui::Label::new(name).selectable(false));

        ui.with_layout(Layout {
            main_dir: egui::Direction::LeftToRight,
            main_wrap: false,
            main_align: egui::Align::Center,
            main_justify: true,
            cross_align: egui::Align::Center,
            cross_justify: false,
        }, |ui| {
            egui_plot::Plot::new(("CameraDataGridRow", name))
                .allow_drag(false)
                .allow_boxed_zoom(false)
                .allow_scroll(false)
                .allow_zoom(false)
                .allow_double_click_reset(false)
                .show_axes([false, true])
                .set_margin_fraction((0.0, 0.1).into())
                .include_y(0)
                .show_x(false)
                .height(64.0)
                .view_aspect(5.0)
                .show(ui, |plot_ui| {
                    let data = self.data_history.iter().map(|(x, d)| [x, f(d)]).collect::<Vec<_>>();
                    let line = egui_plot::Line::new(data);

                    plot_ui.line(line);
                });
        });

        let mut last_data = self.data_history.latest().map(f).unwrap_or(0.0);
        ui.add(egui::DragValue::new(&mut last_data).speed(0.0));

        ui.add(egui::DragValue::new(&mut self.test).speed(0.0));
        if ui.button("Set").clicked() {
            debug_server.lossy_send(ClientMessage::SetZoomMultiplier(self.test));
        }

        ui.add(egui::DragValue::new(&mut self.test_min).speed(0.0));
        ui.add(egui::DragValue::new(&mut self.test_max).speed(0.0));
        ui.add(egui::DragValue::new(&mut self.test_period).speed(0.0));
        ui.add(egui::Checkbox::new(&mut self.swing, "Swing"));

        if self.swing {
            let d = self.test_t.elapsed().as_secs_f64() / self.test_period;
            let v = ((d * 2.0 * std::f64::consts::PI).sin() * 0.5 + 0.5) * (self.test_max - self.test_min) + self.test_min;
            debug_server.lossy_send(ClientMessage::SetZoomMultiplier(v as f32));
        }

        ui.end_row();
    }

    pub fn show(&mut self, ui: &mut egui::Ui, debug_server: &DebugServerClient) {
        egui::Grid::new("WeaponDataHistoryGrid")
            .num_columns(9)
            .striped(true)
            .show(ui, |ui| {
                self.add_row(ui, debug_server, "zoom_multiplier", |d| d.zoom_multiplier as f64);
                self.add_row(ui, debug_server, "sighted_transition_seconds", |d| d.sighted_transition_seconds as f64);
                // self.add_row(ui, "first_person_fov_setting", |d| d.first_person_fov_setting as f64);
                // self.add_row(ui, "third_person_fov_setting", |d| d.third_person_fov_setting as f64);
                // self.add_row(ui, "model_base_fov", |d| d.model_base_fov as f64);
                // self.add_row(ui, "current_base_fov", |d| d.current_base_fov as f64);
                // self.add_row(ui, "fov_adjust_current", |d| d.fov_adjust_current as f64);
                // self.add_row(ui, "fov_adjust_target", |d| d.fov_adjust_target as f64);
                // self.add_row(ui, "fov_adjust_per_sec", |d| d.fov_adjust_per_sec as f64);
                // self.add_row(ui, "adjusted_first_person_fov", |d| d.adjusted_first_person_fov() as f64);
                // self.add_row(ui, "adjusted_model_fov", |d| d.adjusted_model_fov() as f64);
                // self.add_row(ui, "fov_factor", |d| d.fov_factor() as f64);
            });

        if let Some(weapon_data) = &self.last_data {
            egui::Grid::new("WeaponDataGrid")
                .num_columns(2)
                .striped(true)
                .show(ui, |ui| {
                    ui.label("Zoom Data:");
                    ui.end_row();

                    if let Some(zoom_data) = &weapon_data.zoom_data {
                        ui.label("Pointer");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.ptr).as_str()));
                        ui.end_row();

                        ui.label("FormID");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.form_id).as_str()));
                        ui.end_row();

                        ui.label("Form Flags");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.form_flags).as_str()));
                        ui.end_row();

                        ui.label("Form IG Flags");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.in_game_form_flags).as_str()));
                        ui.end_row();

                        ui.label("Form Type");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.form_type).as_str()));
                        ui.end_row();

                        ui.label("Form Source Files Ptr");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.source_files_ptr).as_str()));
                        ui.end_row();

                        ui.label("Overlay");
                        ui.add(egui::TextEdit::singleline(&mut format!("{}", zoom_data.overlay).as_str()));
                        ui.end_row();

                        ui.label("Image Space Modifier FormID");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.image_space_modifier_form_id).as_str()));
                        ui.end_row();

                        ui.label("Image Space Modifier Ptr");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", zoom_data.image_space_modifier).as_str()));
                        ui.end_row();

                        ui.label("Camera Offset");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:?}", zoom_data.camera_offset).as_str()));
                        ui.end_row();

                        if let Some(mod_info) = &zoom_data.mod_info {
                            ui.label("Mod Filename");
                            let filename = mod_info.filename.to_string_lossy();
                            ui.add(egui::TextEdit::singleline(&mut filename.as_str()));
                            ui.end_row();

                            ui.label("Compile Index");
                            ui.add(egui::TextEdit::singleline(&mut format!("{:X}", mod_info.compile_index).as_str()));
                            ui.end_row();

                            ui.label("Small File Compile Index");
                            ui.add(egui::TextEdit::singleline(&mut format!("{:X}", mod_info.small_file_compile_index).as_str()));
                            ui.end_row();
                        } else {
                            ui.label("No Mod Data");
                            ui.end_row();
                        }
                    } else {
                        ui.label("No Zoom Data");
                        ui.end_row();
                    }

                    ui.label("Weapon Data:");
                    ui.end_row();

                    ui.label("Name");
                    let filename = weapon_data.name.to_string_lossy();
                    ui.add(egui::TextEdit::singleline(&mut filename.as_str()));
                    ui.end_row();

                    ui.label("FormID");
                    ui.add(egui::TextEdit::singleline(&mut format!("{:X}", weapon_data.form_id).as_str()));
                    ui.end_row();

                    ui.label("Weapon Ptr");
                    ui.add(egui::TextEdit::singleline(&mut format!("{:X}", weapon_data.weapon_ptr).as_str()));
                    ui.end_row();

                    ui.label("Weapon Data Ptr");
                    ui.add(egui::TextEdit::singleline(&mut format!("{:X}", weapon_data.weapon_data_ptr).as_str()));
                    ui.end_row();

                    ui.label("Weapon Extra Data Ptr");
                    ui.add(egui::TextEdit::singleline(&mut format!("{:X}", weapon_data.weapon_extra_data_ptr).as_str()));
                    ui.end_row();

                    ui.label("Attachment FormIDs");
                    let attachments_string = weapon_data.attachments.iter().map(|i| format!("{i:X}")).collect::<Vec<_>>().join(", ");
                    ui.add(egui::TextEdit::singleline(&mut attachments_string.as_str()));
                    ui.end_row();

                    ui.label("Keywords");
                    let keywords_string = weapon_data.keywords.iter().map(|i| format!("({:X}: {})", i.0, i.1)).collect::<Vec<_>>().join(", ");
                    ui.add(egui::TextEdit::singleline(&mut keywords_string.as_str()));
                    ui.end_row();

                    if let Some(mod_info) = &weapon_data.mod_info {
                        ui.label("Mod Filename");
                        let filename = mod_info.filename.to_string_lossy();
                        ui.add(egui::TextEdit::singleline(&mut filename.as_str()));
                        ui.end_row();

                        ui.label("Compile Index");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", mod_info.compile_index).as_str()));
                        ui.end_row();

                        ui.label("Small File Compile Index");
                        ui.add(egui::TextEdit::singleline(&mut format!("{:X}", mod_info.small_file_compile_index).as_str()));
                        ui.end_row();
                    } else {
                        ui.label("No Mod Data");
                        ui.end_row();
                    }
                });
        }
    }
}
