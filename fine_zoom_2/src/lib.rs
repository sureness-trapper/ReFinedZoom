extern crate f4se_sys;

use std::ffi::CStr;
use anyhow::anyhow;
use tracing::info;
use f4se_sys::address_library::AddressLibrary;
use f4se_sys::ffi::plugin_api::{VirtualMachine};
use f4se_sys::ffi::tes_camera::PlayerCamera;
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
            return Err(anyhow!("Requires at least f4se version: {}", PACKED_F4SE_VERSION));
        }

        Ok(Self {
            plugin_handle,
        })
    }
}

struct SendPtr<T>(*mut T);

unsafe impl<T> Send for SendPtr<T> {}
unsafe impl<T> Sync for SendPtr<T> {}

impl LoadedPlugin for FineZoom2 {
    fn with_address_library(&mut self, address_library: &AddressLibrary) -> anyhow::Result<()> {
        // let player_camera = PlayerCamera::get_singleton(address_library)?;
        let player_camera = PlayerCamera::test(address_library)?;
        let player_camera = SendPtr(player_camera);

        std::thread::spawn(|| {
            let player_camera = player_camera;
            let player_camera = player_camera.0;
            loop {
                let player_camera = unsafe { *player_camera };
                if player_camera.is_null() {
                    info!("player_camera is null")
                } else {
                    unsafe {
                        info!("world_fov: {}", (*player_camera).world_fov);
                        info!("first_person_fov: {}", (*player_camera).first_person_fov);
                        info!("fov_adjust_current: {}", (*player_camera).fov_adjust_current);
                        info!("fov_adjust_target: {}", (*player_camera).fov_adjust_target);
                        info!("fov_adjust_per_sec: {}", (*player_camera).fov_adjust_per_sec);
                    }
                }

                std::thread::sleep(std::time::Duration::from_millis(1000));
            }
        });

        Ok(())
    }

    fn request_register_papyrus_functions(&mut self) -> bool {
        true
    }

    fn register_papyrus_functions(&self, _vm: *mut VirtualMachine) {
        info!("register_papyrus_functions called");
    }
}
