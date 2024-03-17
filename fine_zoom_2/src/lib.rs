extern crate f4se_sys;

use std::ffi::CStr;
use tracing::info;
use f4se_sys::ffi::plugin_api::{VirtualMachine};
use f4se_sys::plugin_api::{F4SEInterfaceInfo, LoadedPlugin, PluginInit, PluginHandle, PluginInfo, PACKED_F4SE_VERSION};
use f4se_sys::version::Version;

f4se_sys::register_plugin!(FineZoom2);
pub struct FineZoom2 {
    plugin_handle: PluginHandle
}

pub static PLUGIN_NAME: &'static str = "FineZoom2";
pub static PLUGIN_NAME_CSTR: &'static [u8] = b"FineZoom2\0";

impl PluginInit for FineZoom2 {
    fn info() -> PluginInfo {
        PluginInfo {
            name: PLUGIN_NAME,
            name_cstr: CStr::from_bytes_with_nul(PLUGIN_NAME_CSTR).unwrap(),
            version: Version::new(1, 0, 0, 0),
        }
    }

    fn create(plugin_handle: PluginHandle, f4se_interface_info: &F4SEInterfaceInfo) -> anyhow::Result<Self> {
        if f4se_interface_info.f4se_version < PACKED_F4SE_VERSION {
            return Err(anyhow::anyhow!("Requires at least f4se version: {}", PACKED_F4SE_VERSION));
        }

        Ok(Self {
            plugin_handle,
        })
    }
}

impl LoadedPlugin for FineZoom2 {
    fn request_register_papyrus_functions(&mut self) -> bool {
        true
    }

    fn register_papyrus_functions(&self, _vm: *mut VirtualMachine) {
        info!("register_papyrus_functions called");
    }
}
