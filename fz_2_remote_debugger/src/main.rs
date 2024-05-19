use std::ops::Add;
use std::time::{Duration, Instant};

use eframe::Frame;
use egui::{Context, Layout};
use tracing::{error, info, Level};
use tracing_subscriber::FmtSubscriber;

use camera::CameraDebugger;
use fz_2_common::config::{ConfigFileData, ConfigRule, ConfigSet};
use fz_2_common::message_handler::MessageHandler;
use fz_2_common::messages::{ClientMessage, ControlMapData, ServerMessage};
use fz_2_common::settings::Settings;

use crate::weapon::WeaponDebugger;

mod history_data;
mod camera;
mod weapon;

type DebugServerClient = MessageHandler<ClientMessage, ServerMessage>;

fn main() -> eframe::Result<()> {
    let native_options = eframe::NativeOptions::default();
    eframe::run_native("Remote Debugger", native_options, Box::new(|cc| Box::new(RemoteDebugger::new(cc))))
}

const RECONNECT_INTERVAL: Duration = Duration::from_secs(5);

struct RemoteDebugger {
    connection_port: u16,
    client: DebugServerClient,
    try_reconnect_at: Option<Instant>,
    was_terminated: bool,
    camera: CameraDebugger,
    weapon: WeaponDebugger,
    context_priority_stack: Vec<i32>,
}

impl RemoteDebugger {
    pub fn new(cc: &eframe::CreationContext) -> Self {
        setup_logging();

        let settings = match Settings::load_external() {
            Ok(settings) => settings,
            Err(e) => {
                panic!("Failed to load plugin settings: {e:?}");
            }
        };

        let _ = dbg!(ConfigSet::load_external());

        let connection_port = match settings.debug_server_port {
            Some(connection_port) => connection_port,
            None => {
                panic!("Loaded plugin settings does not specify `debug_server_port`, won't be able to connect")
            }
        };

        let context = cc.egui_ctx.clone();
        let client = DebugServerClient::spawn_client(connection_port, true, move || {
            context.request_repaint();
        });

        while !client.connection_active() && !client.terminated() {
            std::thread::sleep(Duration::from_millis(1));
        }

        Self {
            connection_port,
            client,
            try_reconnect_at: None,
            was_terminated: false,
            camera: CameraDebugger::default(),
            weapon: WeaponDebugger::new(),
            context_priority_stack: vec![],
        }
    }
}

impl eframe::App for RemoteDebugger {
    fn update(&mut self, ctx: &Context, _frame: &mut Frame) {
        while let Some(m) = self.client.try_recv() {
            match m {
                ServerMessage::CameraDataUpdate((time_stamp, camera_data)) => {
                    self.camera.update(time_stamp, camera_data);
                }
                ServerMessage::WeaponDataUpdate((time_stamp, data)) => {
                    self.weapon.update(time_stamp, data);
                }
                ServerMessage::ControlMap((_, data)) => {
                    match data {
                        ControlMapData { context_priority_stack } => {
                            self.context_priority_stack = context_priority_stack;
                        }
                    }
                }
            }
        }

        let reconnect_in = if self.client.terminated() {
            self.was_terminated = true;
            let now = Instant::now();
            if let Some(try_reconnect_at) = &mut self.try_reconnect_at {
                if now >= *try_reconnect_at {
                    info!("Retrying connection");
                    let context = ctx.clone();
                    self.client = DebugServerClient::spawn_client(self.connection_port, true, move || {
                        context.request_repaint();
                    });

                    self.try_reconnect_at = None;
                    None
                } else {
                    Some(try_reconnect_at.saturating_duration_since(now))
                }
            } else {
                self.try_reconnect_at = Some(now.add(RECONNECT_INTERVAL));
                Some(RECONNECT_INTERVAL)
            }
        } else {
            None
        };

        let connected = self.client.connection_active();

        egui::CentralPanel::default()
            .show(ctx, |ui| {
                ui.with_layout(Layout {
                    main_dir: egui::Direction::TopDown,
                    main_wrap: false,
                    main_align: egui::Align::Min,
                    main_justify: false,
                    cross_align: egui::Align::Min,
                    cross_justify: true,
                }, |ui| {
                    egui::ScrollArea::new([true, true])
                        .show(ui, |ui| {
                            ui.add_enabled_ui(connected, |ui| {
                                egui::CollapsingHeader::new("Camera Data")
                                    .default_open(true)
                                    .show(ui, |ui| self.camera.show(ui));
                                egui::CollapsingHeader::new("Control Map Data")
                                    .default_open(true)
                                    .show(ui, |ui| {
                                        ui.label("ContextPriorityStack:");
                                        ui.label(format!("{:?}", self.context_priority_stack));
                                    });
                                egui::CollapsingHeader::new("Weapon Data")
                                    .default_open(true)
                                    .show(ui, |ui| self.weapon.show(ui, &self.client));
                            });
                        });
                });
            });

        if !connected {
            let overlay_frame = egui::containers::Frame {
                fill: egui::Color32::from_rgba_premultiplied(0, 0, 0, 0),
                ..Default::default()
            };

            egui::CentralPanel::default()
                .frame(overlay_frame)
                .show(ctx, |ui| {
                    ui.centered_and_justified(|ui| {
                        let text = if let Some(reconnect_in) = &reconnect_in {
                            format!("No Connection (port: {}), retrying in: {} seconds",
                                    self.connection_port,
                                    reconnect_in.as_secs_f64().round())
                        } else {
                            format!("No Connection (port: {}), retrying...",
                                    self.connection_port)
                        };

                        ui.add(egui::Label::new(text).selectable(false));
                    })
                });

            ctx.request_repaint_after(Duration::from_secs(1));
        }

        ctx.request_repaint_after(Duration::from_millis(1));
    }
}

pub fn setup_logging() -> bool {
    // a builder for `FmtSubscriber`.
    let subscriber = FmtSubscriber::builder()
        // all spans/events with a level higher than TRACE (e.g, debug, info, warn, etc.)
        // will be written to stdout.
        .with_max_level(Level::DEBUG)
        .with_file(true)
        .with_line_number(true)
        .with_thread_ids(true)
        .with_level(true)
        // completes the builder.
        .finish();

    std::panic::set_hook(Box::new(|p| {
        error!("PANIC: {p}");
    }));

    if tracing::subscriber::set_global_default(subscriber).is_err() {
        return false;
    }

    info!("Began logging in Remote Debugger");

    true
}
