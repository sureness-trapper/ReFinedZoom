use egui::Layout;
use fz_2_common::messages::{CameraData, TimeStamp};
use crate::history_data::HistoryData;

#[derive(Default)]
pub struct CameraDebugger {
    data_history: HistoryData<CameraData>,
}

impl CameraDebugger {
    pub fn update(&mut self, time_stamp: TimeStamp, camera_data: CameraData) {
        self.data_history.push(time_stamp, camera_data);
    }

    fn add_row(&mut self, ui: &mut egui::Ui, name: &str, f: impl Fn(&CameraData) -> f64) {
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
        ui.end_row();
    }

    pub fn show(&mut self, ui: &mut egui::Ui) {
        egui::Grid::new("CameraDataGrid")
            .num_columns(3)
            .striped(true)
            .show(ui, |ui| {
                self.add_row(ui, "first_person_fov_setting", |d| d.first_person_fov_setting as f64);
                self.add_row(ui, "third_person_fov_setting", |d| d.third_person_fov_setting as f64);
                self.add_row(ui, "model_base_fov", |d| d.model_base_fov as f64);
                self.add_row(ui, "current_base_fov", |d| d.current_base_fov as f64);
                self.add_row(ui, "fov_adjust_current", |d| d.fov_adjust_current as f64);
                self.add_row(ui, "fov_adjust_target", |d| d.fov_adjust_target as f64);
                self.add_row(ui, "fov_adjust_per_sec", |d| d.fov_adjust_per_sec as f64);
                self.add_row(ui, "adjusted_first_person_fov", |d| d.adjusted_first_person_fov() as f64);
                self.add_row(ui, "adjusted_model_fov", |d| d.adjusted_model_fov() as f64);
                self.add_row(ui, "fov_factor", |d| d.fov_factor() as f64);
            });
    }
}
