use std::sync::{Mutex, OnceLock};
use std::ffi::CStr;
use std::ops::{Deref, DerefMut};
use anyhow::anyhow;
use tracing::{error, info};
use crate::address_library::AddressLibrary;
use crate::ffi::bool32::Bool32;
use crate::ffi::function::IVirtualMachine;
use crate::ffi::plugin_api as ffi;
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

pub struct CreateContext<'r> {
    pub f4se_interface_info: &'r F4SEInterfaceInfo,
    pub address_library: &'r AddressLibrary,
}

pub trait Plugin: Sized {
    fn info() -> PluginInfo;
    fn validate(f4se_interface_info: &F4SEInterfaceInfo) -> anyhow::Result<()>;
    fn create(plugin_handle: PluginHandle, context: &CreateContext) -> anyhow::Result<Self>;
}

pub struct VirtualMachine {
    _inner: *mut IVirtualMachine
}

impl VirtualMachine {
    pub fn register_global_function_0(&mut self, object: &CStr, function: &CStr, f: impl Fn() + 'static, is_latent: bool) -> bool {
        let function = crate::ffi::function::GlobalNativeFunction0::init(object, function, f, is_latent);
        let function = Box::into_raw(function);

        unsafe { ((*(*self._inner).v_table).bind_native_method)(self._inner, function as *mut _) }
    }
}

pub trait RunningPlugin: Send + 'static {
    // Papyrus interface
    fn request_register_papyrus_functions(&mut self) -> bool {
        false
    }
    fn register_papyrus_functions(&mut self, #[allow(unused_variables)] vm: &mut VirtualMachine) {}

    fn request_data_handler(&mut self) -> bool {
        false
    }
    fn data_handler_ready(&mut self) {}
    fn pre_load_save(&mut self) {}
    fn post_load_save(&mut self) {}
    fn pre_make_save(&mut self) {}
    fn post_make_save(&mut self) {}
}

static LOADED_PLUGIN: OnceLock<Box<Mutex<dyn RunningPlugin>>> = OnceLock::new();

pub unsafe fn plugin_query_interop<P: Plugin + RunningPlugin>(f4se: *const ffi::F4SEInterface, info: *mut ffi::PluginInfo) -> bool {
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

    let Some(get_release_index) = (*f4se).get_release_index else {
        error!("GetReleaseIndex was null");
        return false;
    };

    let release_index = get_release_index();

    let interface_info = F4SEInterfaceInfo {
        f4se_version: (*f4se).f4se_version,
        runtime_version: (*f4se).runtime_version,
        editor_version: (*f4se).editor_version,
        is_editor: (*f4se).is_editor,
        release_index,
    };

    if let Err(e) = P::validate(&interface_info) {
        println!("PluginInit::validate failed with error: {e:?}");
        return false;
    }

    info!("Plugin Query succeeded");

    return true;
}

pub unsafe fn plugin_load_interop<P: Plugin + RunningPlugin>(f4se: *const ffi::F4SEInterface) -> bool {
    unsafe fn inner<P: Plugin + RunningPlugin>(f4se: *const ffi::F4SEInterface) -> anyhow::Result<()> {

        let get_release_index = (*f4se).get_release_index
            .ok_or_else(|| anyhow!("GetReleaseIndex was null"))?;
        let get_plugin_handle = (*f4se).get_plugin_handle
            .ok_or_else(|| anyhow!("GetPluginHandle was null"))?;
        let query_interface = (*f4se).query_interface
            .ok_or_else(|| anyhow!("QueryInterface was null"))?;

        let plugin_handle = get_plugin_handle();
        let release_index = get_release_index();

        let interface_info = F4SEInterfaceInfo {
            f4se_version: (*f4se).f4se_version,
            runtime_version: (*f4se).runtime_version,
            editor_version: (*f4se).editor_version,
            is_editor: (*f4se).is_editor,
            release_index,
        };

        let address_library = AddressLibrary::new((*f4se).runtime_version)?;

        let create_context = CreateContext {
            f4se_interface_info: &interface_info,
            address_library: &address_library,
        };

        let plugin= P::create(plugin_handle, &create_context)?;

        if let Err(_) = LOADED_PLUGIN.set(Box::new(Mutex::new(plugin))) {
            return Err(anyhow!("Plugin was loaded more than once"));
        };
        let mut plugin = get_plugin_mut()?;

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

        if plugin.request_data_handler() {
            let messaging_interface = query_interface(ffi::InterfaceType::Messaging) as *mut ffi::F4SEMessagingInterface;

            if messaging_interface.is_null() {
                return Err(anyhow!("Failed to acquire Messaging Interface"));
            }

            let register= (*messaging_interface).register_listener
                .ok_or_else(|| anyhow!("RegisterMessageListenerFn was null"))?;

            if !register(plugin_handle, c"F4SE".as_ptr(), message_interop) {
                return Err(anyhow!("RegisterMessageListenerFn returned false"));
            }
        }

        Ok(())
    }

    match inner::<P>(f4se) {
        Ok(_) => {
            info!("Plugin Load succeeded");
            true
        },
        Err(e) => {
            error!("Plugin load failed: {e:?}");
            false
        }
    }
}

fn get_plugin_mut() -> anyhow::Result<impl Deref<Target=dyn RunningPlugin> + DerefMut> {
    LOADED_PLUGIN.get()
        .ok_or_else(|| anyhow!("Plugin global not yet loaded"))?
        .lock()
        .map_err(|_| anyhow!("Plugin global Mutex was poisoned"))
}

extern "C" fn register_papyrus_functions_interop(vm: *mut IVirtualMachine) -> bool {
    let mut plugin = match get_plugin_mut() {
        Ok(plugin) => plugin,
        Err(e) => {
            error!("Error trying to register papyrus functions: {e:?}");
            return false;
        }
    };

    let mut vm = VirtualMachine {
        _inner: vm,
    };

    plugin.register_papyrus_functions(&mut vm);

    info!("Register Papyrus Functions succeeded");

    true
}

extern "C" fn message_interop(message: *mut ffi::F4SEMessage) {
    if message.is_null() {
        return;
    }
    let message_sender = unsafe { (*message).sender };
    let message_ty = unsafe { (*message).ty };
    let message_data = unsafe { (*message).data };

    if message_sender.is_null() {
        return;
    }

    let message_sender = unsafe { CStr::from_ptr(message_sender) };

    if message_sender != c"F4SE" {
        return;
    }

    info!("Message type: {message_ty}");
    info!("Message data: {message_data:p}");

    if message_ty == ffi::F4SEMessageType::GameDataReady as u32 && !message_data.is_null() {
        let mut plugin = match get_plugin_mut() {
            Ok(plugin) => plugin,
            Err(e) => {
                error!("Error trying to deliver GameDataReady message: {e:?}");
                return;
            }
        };
        plugin.data_handler_ready();

        info!("GameDataReady succeeded");
    }

    if message_ty == ffi::F4SEMessageType::PreLoadGame as u32 {
        let mut plugin = match get_plugin_mut() {
            Ok(plugin) => plugin,
            Err(e) => {
                error!("Error trying to deliver PreLoadGame message: {e:?}");
                return;
            }
        };
        plugin.pre_load_save();

        info!("PreLoadGame succeeded");
    }

    if message_ty == ffi::F4SEMessageType::PostLoadGame as u32 {
        let mut plugin = match get_plugin_mut() {
            Ok(plugin) => plugin,
            Err(e) => {
                error!("Error trying to deliver PostLoadGame message: {e:?}");
                return;
            }
        };
        plugin.post_load_save();

        info!("PostLoadGame succeeded");
    }

    if message_ty == ffi::F4SEMessageType::PreSaveGame as u32 {
        let mut plugin = match get_plugin_mut() {
            Ok(plugin) => plugin,
            Err(e) => {
                error!("Error trying to deliver PreSaveGame message: {e:?}");
                return;
            }
        };
        plugin.pre_make_save();

        info!("PreSaveGame succeeded");
    }

    if message_ty == ffi::F4SEMessageType::PostSaveGame as u32 {
        let mut plugin = match get_plugin_mut() {
            Ok(plugin) => plugin,
            Err(e) => {
                error!("Error trying to deliver PostSaveGame message: {e:?}");
                return;
            }
        };
        plugin.post_make_save();

        info!("PostSaveGame succeeded");
    }
}