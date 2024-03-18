use std::sync::OnceLock;
use std::ffi::CStr;
use std::sync::RwLock;
use anyhow::anyhow;
use tracing::{error, info};
use crate::address_library::AddressLibrary;
use crate::ffi::bool32::Bool32;
use crate::ffi::plugin_api as ffi;
use crate::ffi::plugin_api::VirtualMachine;
use crate::version::Version;

pub type PluginHandle = crate::ffi::plugin_api::PluginHandle;

pub const PACKED_F4SE_VERSION: Version = Version::new(0, 6, 23, 0);

pub struct PluginInfo {
    pub name: &'static str,
    pub name_cstr: &'static CStr,
    pub version: Version
}

#[repr(C)]
pub struct F4SEInterfaceInfo {
    pub f4se_version: Version,
    pub runtime_version: Version,
    pub editor_version: Version,
    pub is_editor: Bool32,
    pub release_index: u32
}

pub trait PluginInit: Sized {
    fn info() -> PluginInfo;
    fn create(plugin_handle: PluginHandle, f4se_interface_info: &F4SEInterfaceInfo) -> anyhow::Result<Self>;
}

pub trait LoadedPlugin: Send + Sync + 'static {
    fn with_address_library(&mut self, address_library: &AddressLibrary) -> anyhow::Result<()>;
    // Papyrus interface
    fn request_register_papyrus_functions(&mut self) -> bool {
        false
    }
    fn register_papyrus_functions(&self, #[allow(unused_variables)] vm: *mut ffi::VirtualMachine) {}
}

static LOADED_PLUGIN: OnceLock<Box<RwLock<dyn LoadedPlugin>>> = OnceLock::new();

pub unsafe fn plugin_query_interop<P: PluginInit + LoadedPlugin>(f4se: *const ffi::F4SEInterface, info: *mut ffi::PluginInfo) -> bool {
    let plugin_info = P::info();
    if !crate::logging::setup_logging(&plugin_info) {
        return false;
    }

    if f4se.is_null() || info.is_null() {
        error!("Plugin Query was called with null pointers to required parameters");
        return false;
    }

    if LOADED_PLUGIN.get().is_some() {
        error!("Plugin was loaded more than once");
        return false;
    }

    let plugin_info = ffi::PluginInfo::new(
        plugin_info.name_cstr.as_ptr(),
        plugin_info.version
    );
    std::ptr::write(info, plugin_info);

    let Some(get_plugin_handle) = (*f4se).get_plugin_handle else {
        error!("GetPluginHandle was null");
        return false;
    };

    let Some(get_release_index) = (*f4se).get_release_index else {
        error!("GetReleaseIndex was null");
        return false;
    };

    let plugin_handle = get_plugin_handle();
    let release_index = get_release_index();

    let interface_info = F4SEInterfaceInfo {
        f4se_version: (*f4se).f4se_version,
        runtime_version: (*f4se).runtime_version,
        editor_version: (*f4se).editor_version,
        is_editor: (*f4se).is_editor,
        release_index,
    };

    let plugin= match P::create(plugin_handle, &interface_info) {
        Ok(plugin) => plugin,
        Err(e) => {
            println!("PluginInit::create returned an error: {e}");
            return false;
        }
    };

    if let Err(_) = LOADED_PLUGIN.set(Box::new(RwLock::new(plugin))) {
        error!("Plugin was loaded more than once");
        return false;
    };

    info!("Plugin Query succeeded");

    return true;
}

pub unsafe fn plugin_load_interop(f4se: *const ffi::F4SEInterface) -> bool {
    unsafe fn inner(f4se: *const ffi::F4SEInterface) -> anyhow::Result<()> {
        let plugin = LOADED_PLUGIN.get()
            .ok_or_else(|| anyhow!("PluginLoad was called before PluginQuery finished"))?;

        let mut plugin = plugin.write()
            .map_err(|_| anyhow!("Plugin global RwLock was poisoned"))?;

        let query_interface = (*f4se).query_interface
            .ok_or_else(|| anyhow!("QueryInterface was null"))?;

        let address_library = AddressLibrary::new((*f4se).runtime_version)?;
        plugin.with_address_library(&address_library)?;

        if plugin.request_register_papyrus_functions() {
            let papyrus_interface = query_interface(ffi::InterfaceType::Papyrus) as *mut ffi::F4SEPapyrusInterface;

            if papyrus_interface.is_null() {
                return Err(anyhow!("Failed to acquire Papyrus Interface"));
            }

            let register= (*papyrus_interface).register
                .ok_or_else(|| anyhow!("RegisterPapyrus was null"))?;

            if !register(register_papyrus_functions_interop) {
                return Err(anyhow!("RegisterPapyrus returned false"));
            }
        }

        Ok(())
    }

    match inner(f4se) {
        Ok(_) => {
            info!("Plugin Load succeeded");
            true
        },
        Err(e) => {
            error!("Plugin load failed: {e}");
            false
        }
    }
}

extern "C" fn register_papyrus_functions_interop(vm: *mut VirtualMachine) -> bool {
    let Some(plugin) = LOADED_PLUGIN.get() else {
        error!("Unreachable");
        return false;
    };
    let Ok(plugin) = plugin.read() else {
        error!("Plugin global RwLock was poisoned");
        return false;
    };

    plugin.register_papyrus_functions(vm);

    info!("Register Papyrus Functions succeeded");

    true
}