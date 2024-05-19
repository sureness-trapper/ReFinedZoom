extern crate f4se_sys;

use std::ffi::CStr;

use anyhow::anyhow;

use f4se_sys::plugin_api::{CreateContext, F4SEInterfaceInfo, PACKED_F4SE_VERSION, Plugin, PluginHandle, PluginInfo, RunningPlugin, VirtualMachine};
use f4se_sys::version::Version;
use crate::input::{InputManager, PerFrameData};

use crate::run::{RunContext, RunContextHandle};

mod run;
mod mod_files;
mod addresses;
mod debug;
mod rule_engine;
mod weapon;
mod input;

f4se_sys::register_plugin!(FineZoom2);
pub struct FineZoom2 {
    _plugin_handle: PluginHandle,
    run: RunContextHandle,
}

pub static PLUGIN_NAME: &'static str = "FineZoom2";
pub static PLUGIN_NAME_CSTR: &'static CStr = c"FineZoom2";

impl Plugin for FineZoom2 {
    fn info() -> PluginInfo {
        PluginInfo {
            name: PLUGIN_NAME,
            name_cstr: PLUGIN_NAME_CSTR,
            version: Version::new(1, 0, 0, 0),
        }
    }

    fn validate(f4se_interface_info: &F4SEInterfaceInfo) -> anyhow::Result<()> {
        if f4se_interface_info.f4se_version < PACKED_F4SE_VERSION {
            return Err(anyhow!("Requires at least f4se version: {}", PACKED_F4SE_VERSION));
        }

        Ok(())
    }

    fn create(plugin_handle: PluginHandle, context: &CreateContext) -> anyhow::Result<Self> {
        let run = RunContext::spawn(context)?;

        Ok(Self {
            _plugin_handle: plugin_handle,
            run,
        })
    }
}

impl RunningPlugin for FineZoom2 {
    fn request_register_papyrus_functions(&mut self) -> bool {
        true
    }

    fn register_papyrus_functions(&mut self, vm: &mut VirtualMachine) {
        InputManager::register_papyrus_functions(vm);

        let settings_changed_sender = self.run.settings_changed_sender.clone();
        vm.register_global_function_0(c"FineZoom2", c"SettingChanged", move || {
            let _ = settings_changed_sender.send(());
        }, true);
    }

    fn request_data_handler(&mut self) -> bool {
        true
    }

    fn data_handler_ready(&mut self) {
        let _ = self.run.data_handler_ready_sender.send(());
    }

    fn pre_load_save(&mut self) {
        // Lock receiver so that we know that per frame is not running
        if let Ok(per_frame_ack_receiver) = self.run.per_frame_ack_receiver.lock() {
            // First send the pre save notification
            let _ = self.run.pre_load_game_save_sender.send(());
            // Then start a per frame
            let _ = self.run.per_frame_sender.send(PerFrameData::default());
            // Wait for pre save to finish
            let _ = self.run.pre_load_game_save_ack_receiver.recv();
            // Wait for the per frame to finish
            let _ = per_frame_ack_receiver.recv();
        }
    }

    fn pre_make_save(&mut self) {
        // Lock receiver so that we know that per frame is not running
        if let Ok(per_frame_ack_receiver) = self.run.per_frame_ack_receiver.lock() {
            // First send the pre make save notification
            let _ = self.run.pre_make_game_save_sender.send(());
            // Then start a per frame
            let _ = self.run.per_frame_sender.send(PerFrameData::default());
            // Wait for pre save to finish
            let _ = self.run.pre_make_game_save_ack_receiver.recv();
            // Wait for the per frame to finish
            let _ = per_frame_ack_receiver.recv();
        }
    }

    fn post_make_save(&mut self) {
        let _ = self.run.post_make_game_save_sender.send(());
    }
}