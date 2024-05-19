use crate::ffi::bool32::Bool32;
use crate::ffi::function::IVirtualMachine;
use crate::version::Version;

#[repr(transparent)]
#[derive(Copy, Clone, Ord, PartialOrd, Eq, PartialEq, Hash)]
pub struct PluginHandle(u32);

impl PluginHandle {
    pub const INVALID: Self = Self(u32::MAX);

    pub fn is_valid(&self) -> bool {
        self.0 != u32::MAX
    }
}

#[repr(u32)]
pub enum InterfaceType {
    Invalid = 0,
    Messaging = 1,
    Scaleform = 2,
    Papyrus = 3,
    Serialization = 4,
    Task = 5,
    Object = 6,
    Trampoline = 7,
    Max = 8,
}

pub type QueryInterfaceFn = unsafe extern "C" fn(ty: InterfaceType) -> *mut std::ffi::c_void;
pub type GetPluginHandleFn = unsafe extern "C" fn() -> PluginHandle;
pub type GetReleaseIndexFn = unsafe extern "C" fn() -> u32;
pub type GetPluginInfoFn = unsafe extern "C" fn(name: *const std::ffi::c_char) -> *const PluginInfo;

#[repr(C)]
pub struct F4SEInterface {
    pub f4se_version: Version,
    pub runtime_version: Version,
    pub editor_version: Version,
    pub is_editor: Bool32,
    pub query_interface: Option<QueryInterfaceFn>,
    // call during your Query or Load functions to get a PluginHandle uniquely identifying your plugin
    // invalid if called at any other time, so call it once and save the result
    pub get_plugin_handle: Option<GetPluginHandleFn>,
    // returns the F4SE build's release index
    pub get_release_index: Option<GetReleaseIndexFn>,
    // Minimum F4SE version 0.6.22
    // returns the plugin info structure for a plugin by name, only valid to be called after PostLoad message
    pub get_plugin_info: Option<GetPluginInfoFn>,
}

/**** Messaging API docs ********************************************************************
 *
 *	Messaging API allows inter-plugin communication at run-time. A plugin may register
 *	one callback for each plugin from which it wishes to receive messages, specifying
 *	the sender by name in the call to RegisterListener(). RegisterListener returns false
 *	if the specified plugin is not loaded, true otherwise. Any messages dispatched by
 *	the specified plugin will then be forwarded to the listener as they occur. Passing NULL as
 *	the sender registers the calling plugin as a listener to every loaded plugin.
 *
 *	Messages may be dispatched via Dispatch() to either a specific listener (specified
 *	by name) or to all listeners (with NULL passed as the receiver). The contents and format of
 *	messageData are left up to the sender, and the receiver is responsible for casting the message
 *	to the expected type. If no plugins are registered as listeners for the sender,
 *	Dispatch() returns false, otherwise it returns true.
 *
 *	Calling RegisterListener() or Dispatch() during plugin load is not advised as the requested plugin
 *	may not yet be loaded at that point. Instead, if you wish to register as a listener or dispatch a
 *	message immediately after plugin load, use RegisterListener() during load to register to receive
 *	messages from F4SE (sender name: "F4SE"). You will then receive a message from F4SE once
 *	all plugins have been loaded, at which point it is safe to establish communications between
 *	plugins.
 *
 *	Some plugin authors may wish to use strings instead of integers to denote message type. In
 *	that case the receiver can pass the address of the string as an integer and require the receiver
 *	to cast it back to a char* on receipt.
 *
 *********************************************************************************************/

#[repr(u32)]
pub enum F4SEMessageType {
    PostLoad,		// sent to registered plugins once all plugins have been loaded (no data)
    PostPostLoad,	// sent right after PostLoad to facilitate the correct dispatching/registering of messages/listeners
    PreLoadGame,	// dispatched immediately before savegame is read by Fallout
    // dataLen: length of file path, data: char* file path of .ess savegame file
    PostLoadGame,	//dispatched after an attempt to load a saved game has finished (the game's LoadGame() routine
    //has returned). You will probably want to handle this event if your plugin uses a Preload callback
    //as there is a chance that after that callback is invoked the game will encounter an error
    //while loading the saved game (eg. corrupted save) which may require you to reset some of your
    //plugin state.
    //data: bool, true if game successfully loaded, false otherwise
    // plugins may register as listeners during the first callback while deferring dispatches until the next
    PreSaveGame,	// right before the game is saved
    PostSaveGame,	// right after the game is saved
    DeleteGame,	// sent right before deleting the .f4se cosave and the .ess save.
    // dataLen: length of file path, data: char* file path of .ess savegame file
    InputLoaded,	// sent right after game input is loaded, right before the main menu initializes
    NewGame,		// sent after a new game is created, before the game has loaded (Sends CharGen TESQuest pointer)
    GameLoaded,	// sent after the game has finished loading (only sent once)
    GameDataReady	// sent when the data handler is ready (data is false before loading, true when finished loading)
}

#[repr(C)]
pub struct F4SEMessage {
    pub sender: *const std::ffi::c_char,
    pub ty: u32,
    pub data_len: u32,
    pub data: *mut std::ffi::c_void
}

pub type MessageEventCallbackFn = unsafe extern "C" fn(message: *mut F4SEMessage);
pub type RegisterMessageListenerFn = unsafe extern "C" fn(listener: PluginHandle, sender: *const std::ffi::c_char, handler: MessageEventCallbackFn) -> bool;
pub type DispatchMessageFn = unsafe extern "C" fn(sender: PluginHandle, message_type: F4SEMessageType, data: *mut std::ffi::c_void, data_len: u32, receiver: *const std::ffi::c_char) -> bool;

#[repr(C)]
pub struct F4SEMessagingInterface {
    pub interface_version: u32,
    pub register_listener: Option<RegisterMessageListenerFn>,
    pub dispatch: Option<DispatchMessageFn>,
    _unused: Option<fn()>
}

impl F4SEMessagingInterface {
    pub const INTERFACE_VERSION: u32 = 1;
}

pub enum GFxMovieView {}
pub enum GFxMovieValue {}

pub type RegisterScaleformCallbackFn = unsafe extern "C" fn(view: *mut GFxMovieView, value: *mut GFxMovieValue) -> bool;
pub type RegisterScaleformFn = unsafe extern "C" fn(name: *const std::ffi::c_char, callback: RegisterScaleformCallbackFn) -> bool;

#[repr(C)]
pub struct F4SEScaleformInterface {
    pub interface_version: u32,
    // Register your plugin's scaleform API creation callback here.
    // The "name" parameter will be used to create an object with the path:
    // "f4se.plugins.name" that will be passed to the callback.
    // Make sure that the memory it points to is valid from the point the callback
    // is registered until the game exits.
    //
    // The callback will be called once for every new menu that is created.
    // Create your objects relative to the 'root' GFxValue parameter.
    pub register: Option<RegisterScaleformFn>
}

impl F4SEScaleformInterface {
    pub const INTERFACE_VERSION: u32 = 1;
}

pub type SerializationEventCallbackFn = unsafe extern "C" fn(interface: *const F4SESerializationInterface);
pub type SerializationFormDeleteCallbackFn = unsafe extern "C" fn(handle: u64);
pub type SerializationSetUniqueIDFn = unsafe extern "C" fn(plugin: PluginHandle, uid: u32);
pub type SerializationSetRevertCallbackFn = unsafe extern "C" fn(plugin: PluginHandle, callback: SerializationEventCallbackFn);
pub type SerializationSetSaveCallbackFn = unsafe extern "C" fn(plugin: PluginHandle, callback: SerializationEventCallbackFn);
pub type SerializationSetLoadCallbackFn = unsafe extern "C" fn(plugin: PluginHandle, callback: SerializationEventCallbackFn);
pub type SerializationSetFormDeleteCallbackFn = unsafe extern "C" fn(plugin: PluginHandle, callback: SerializationFormDeleteCallbackFn);
pub type SerializationWriteRecordFn = unsafe extern "C" fn(ty: u32, version: u32, buf: *const std::ffi::c_void, length: u32) -> bool;
pub type SerializationOpenRecordFn = unsafe extern "C" fn(ty: u32, version: u32) -> bool;
pub type SerializationWriteRecordDataFn = unsafe extern "C" fn(buf: *const std::ffi::c_void, length: u32) -> bool;
pub type SerializationGetNextRecordInfoFn = unsafe extern "C" fn(ty: *mut u32, version: *mut u32, length: *mut u32) -> bool;
pub type SerializationReadRecordDataFn = unsafe extern "C" fn(buf: *const std::ffi::c_void, length: u32) -> u32;
pub type SerializationResolveHandleFn = unsafe extern "C" fn(handle: u64, handle_out: *mut u64) -> bool;
pub type SerializationResolveFormIdFn = unsafe extern "C" fn(form_id: u32, form_id_out: *mut u32) -> bool;

#[repr(C)]
pub struct F4SESerializationInterface {
    pub interface_version: u32,
    pub set_unique_id: Option<SerializationSetUniqueIDFn>,
    pub set_revert_callback: Option<SerializationSetRevertCallbackFn>,
    pub set_save_callback: Option<SerializationSetSaveCallbackFn>,
    pub set_load_callback: Option<SerializationSetLoadCallbackFn>,
    pub set_form_delete_callback: Option<SerializationSetFormDeleteCallbackFn>,
    pub write_record: Option<SerializationWriteRecordFn>,
    pub open_record: Option<SerializationOpenRecordFn>,
    pub write_record_data: Option<SerializationWriteRecordDataFn>,
    pub get_next_record_info: Option<SerializationGetNextRecordInfoFn>,
    pub read_record_data: Option<SerializationReadRecordDataFn>,
    pub resolve_handle: Option<SerializationResolveHandleFn>,
    pub resolve_form_id: Option<SerializationResolveFormIdFn>,
}

pub type RegisterPapyrusFunctionsFn = unsafe extern "C" fn(vm: *mut IVirtualMachine) -> bool;
pub type RegisterPapyrusFn = unsafe extern "C" fn(callback: RegisterPapyrusFunctionsFn) -> bool;
pub type RegisterPapyrusFunctorFn = unsafe extern "C" fn(handle: u64, script_name: *const std::ffi::c_char, callback_name: *const std::ffi::c_char, data: *mut std::ffi::c_void);
pub type GetExternalPapyrusEventRegistrations = unsafe extern "C" fn(event_name: *const std::ffi::c_char, data: *mut std::ffi::c_void, function: RegisterPapyrusFunctorFn);

#[repr(C)]
pub struct F4SEPapyrusInterface {
    pub interface_version: u32,
    pub register: Option<RegisterPapyrusFn>,
    pub get_external_event_registrations: Option<GetExternalPapyrusEventRegistrations>,
}

impl F4SEPapyrusInterface {
    pub const INTERFACE_VERSION: u32 = 2;
}

pub enum ITaskDelegate {}

pub type AddTaskFn = unsafe extern "C" fn(task: *mut ITaskDelegate);

#[repr(C)]
pub struct F4SETaskInterface {
    pub interface_version: u32,
    pub add_task: Option<AddTaskFn>,
    pub add_ui_task: Option<AddTaskFn>
}

impl F4SETaskInterface {
    pub const INTERFACE_VERSION: u32 = 2;
}

pub enum F4SEDelayFunctorManager {}
pub enum F4SEObjectRegistry {}
pub enum F4SEPersistentObjectStorage {}

#[repr(C)]
pub struct F4SEObjectInterface {
    pub interface_version: u32,
    pub get_delay_functor_manager: Option<fn() -> *mut F4SEDelayFunctorManager>,
    pub get_object_registry: Option<fn() -> *mut F4SEObjectRegistry>,
    pub get_persistent_object_storage: Option<fn() -> *mut F4SEPersistentObjectStorage>,
}

impl F4SEObjectInterface {
    pub const INTERFACE_VERSION: u32 = 1;
}

pub type TrampolineAllocateFn = unsafe extern "C" fn(plugin: PluginHandle, size: usize) -> *mut std::ffi::c_void;

#[repr(C)]
pub struct F4SETrampolineInterface {
    pub interface_version: u32,
    pub allocate_from_branch_pool: TrampolineAllocateFn,
    pub allocate_from_local_pool: TrampolineAllocateFn
}

impl F4SETrampolineInterface {
    pub const INTERFACE_VERSION: u32 = 1;
}

#[repr(C)]
pub struct PluginInfo {
    _info_version: u32,
    name: *const std::ffi::c_char,
    version: Version
}

impl PluginInfo {
    pub const INFO_VERSION: u32= 1;

    pub fn new(name: *const std::ffi::c_char, version: Version) -> Self {
        Self {
            _info_version: Self::INFO_VERSION,
            name,
            version,
        }
    }
}

pub type F4SEPluginQueryFn = unsafe extern "C" fn(f4se: *const F4SEInterface, info: *mut PluginInfo) -> bool;
pub type F4SEPluginLoadFn = unsafe extern "C" fn(f4se: *const F4SEInterface) -> bool;

/**** plugin API docs **********************************************************
 *
 *	The base API is pretty simple. Create a project based on the
 *	f4se_plugin_example project included with the F4SE source code, then define
 *	and export these functions:
 *
 *	bool F4SEPlugin_Query(const F4SEInterface * f4se, PluginInfo * info)
 *
 *	This primary purposes of this function are to fill out the PluginInfo
 *	structure, and to perform basic version checks based on the info in the
 *	F4SEInterface structure. Return false if your plugin is incompatible with
 *	the version of F4SE or the runtime passed in, otherwise return true. In
 *	either case, fill out the PluginInfo structure.
 *
 *	Do not do anything other than fill out the PluginInfo structure and return
 *	true/false in this callback.
 *
 *	If the plugin is being loaded in the context of the editor, isEditor will be
 *	non-zero, editorVersion will contain the current editor version, and
 *	runtimeVersion will be zero. In this case you can probably just return
 *	true, however if you have multiple DLLs implementing the same behavior, for
 *	example one for each version of ther runtime, only one of them should return
 *	true.
 *
 *	The PluginInfo fields should be filled out as follows:
 *	- infoVersion should be set to PluginInfo::kInfoVersion
 *	- name should be a pointer to a null-terminated string uniquely identifying
 *	  your plugin, it will be used in the plugin querying API
 *	- version is only used by the plugin query API, and will be returned to
 *	  scripts requesting the current version of your plugin
 *
 *	bool F4SEPlugin_Load(const F4SEInterface * f4se)
 *
 *	In this function, use the interfaces above to register your commands, patch
 *	memory, generally do whatever you need to for integration with the runtime.
 *
 *	At this time, or at any point forward you can call the QueryInterface
 *	callback to retrieve an interface structure for the base services provided
 *	by the F4SE core.
 *
 *	You may optionally return false from this function to unload your plugin,
 *	but make sure that you DO NOT register any commands if you do.
 *
 *	Note that all structure versions are backwards-compatible, so you only need
 *	to check against the latest version that you need. New fields will be only
 *	added to the end, and all old fields will remain compatible with their
 *	previous implementations.
 *
 ******************************************************************************/
//
// #[allow(unused_variables)]
// const F4SE_PLUGIN_QUERY_FN_TYPE_TEST: F4SEPluginQueryFn = F4SEPlugin_Query;
// #[allow(unused_variables)]
// const F4SE_PLUGIN_LOAD_FN_TYPE_TEST: F4SEPluginLoadFn = F4SEPlugin_Load;
//
// #[no_mangle]
// unsafe extern "C" fn F4SEPlugin_Query(f4se: *const F4SEInterface, info: *mut PluginInfo) -> bool {
//     crate::plugin_api::plugin_query_interop(f4se, info)
// }
//
// #[no_mangle]
// unsafe extern "C" fn F4SEPlugin_Load(f4se: *const F4SEInterface) -> bool {
//     crate::load()
// }