extern crate f4se_sys;

use std::cell::UnsafeCell;
use std::cmp::Ordering;
use std::ffi::{CStr, CString, OsString};
use std::mem::offset_of;
use std::ptr::{addr_of, addr_of_mut};
use std::sync::mpsc::{channel, Receiver, Sender};
use std::thread::JoinHandle;
use std::time::Instant;
use ahash::AHashMap;

use anyhow::anyhow;
use tracing::{debug, error, info};

use f4se_sys::ffi::player_weapon::{BGSObjectInstanceExtra, BGSZoomData, BGSZoomDataInner, BipedAnim, BSStringPoolEntry, BSTArray, EquippedItem, GetFileFn, load_get_file_fn, PlayerCharacter, TESDataHandler, TESFormVTABLE, TESObjectWEAP, TESObjectWEAPData};
use f4se_sys::ffi::plugin_api::VirtualMachine;
use f4se_sys::ffi::tes_camera::PlayerCamera;
use f4se_sys::plugin_api::{CreateContext, F4SEInterfaceInfo, PACKED_F4SE_VERSION, Plugin, PluginHandle, PluginInfo, RunningPlugin};
use f4se_sys::version::Version;
use fz_2_common::message_handler::MessageHandler;
use fz_2_common::messages::{CameraData, ClientMessage, ModInfo, ServerMessage, TimeStamp, WeaponData, ZoomData};
use fz_2_common::settings::Settings;

type DebugServer = MessageHandler<ServerMessage, ClientMessage>;

f4se_sys::register_plugin!(FineZoom2);
pub struct FineZoom2 {
    _plugin_handle: PluginHandle,
    run: RunContextHandle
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
            run: run,
        })
    }
}

impl RunningPlugin for FineZoom2 {
    fn request_register_papyrus_functions(&mut self) -> bool {
        true
    }

    fn register_papyrus_functions(&mut self, _vm: *mut VirtualMachine) {
        info!("Inside register_papyrus_functions")
    }

    fn request_data_handler(&mut self) -> bool {
        true
    }

    fn data_handler_ready(&mut self) {
        let _ = self.run.data_handler_ready_sender.send(());
    }
}

#[derive(Copy, Clone, Eq, PartialEq, Debug)]
enum ModPrefix {
    Normal {
        prefix: u8
    },
    Small {
        prefix: u16
    }
}

impl PartialOrd for ModPrefix {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl Ord for ModPrefix {
    fn cmp(&self, other: &Self) -> Ordering {
        match (self, other) {
            (ModPrefix::Small { .. }, ModPrefix::Normal { .. }) => Ordering::Less,
            (ModPrefix::Normal { .. }, ModPrefix::Small { .. }) => Ordering::Greater,
            (ModPrefix::Small { prefix: lhs }, ModPrefix::Small { prefix: rhs }) => lhs.cmp(rhs),
            (ModPrefix::Normal { prefix: lhs }, ModPrefix::Normal { prefix: rhs }) => lhs.cmp(rhs),
        }
    }
}

impl ModPrefix {
    pub fn map(&self, base_form_id: u32) -> u32 {
        match self {
            ModPrefix::Normal { prefix } => {
                ((*prefix as u32) << 24) | (base_form_id & 0xFFFFFF)
            }
            ModPrefix::Small { prefix } => {
                0xFE000000 | ((*prefix as u32 & 0xFFF) << 12) | (base_form_id & 0xFFF)
            }
        }
    }
}

struct RunContext {
    _settings: Settings,
    debug_server: Option<DebugServer>,
    loaded_addresses: LoadedAddresses,
    zoom_data_override: Option<Box<UnsafeCell<BGSZoomData>>>,
    mod_lookup: AHashMap<OsString, ModPrefix>,
    epoch: Instant,
}

struct RunContextHandle {
    _thread: JoinHandle<()>,
    data_handler_ready_sender: Sender<()>
}

struct LoadedAddresses {
    player_camera_ptr: SendMutPtr<*mut PlayerCamera>,
    player_character_ptr: SendMutPtr<*mut PlayerCharacter>,
    data_handler_ptr: SendMutPtr<*mut TESDataHandler>,
    first_person_fov_ptr: SendMutPtr<f32>,
    third_person_fov_ptr: SendMutPtr<f32>,
    tes_form_get_file_fn: GetFileFn,
    tes_form_v_table: SendPtr<TESFormVTABLE>,
    _base_address: SendMutPtr<std::ffi::c_void>,
}

impl RunContext {
    pub fn spawn(context: &CreateContext) -> anyhow::Result<RunContextHandle> {
        let settings = Settings::load_relative()?;
        let debug_server = settings.debug_server_port
            .map(|port| MessageHandler::spawn_server(port, false,|| {}))
            .transpose()?;

        let player_camera_ptr = SendMutPtr(PlayerCamera::get_singleton(context.address_library)?);
        let player_character_ptr = SendMutPtr(PlayerCharacter::get_singleton(context.address_library)?);
        let data_handler_ptr = SendMutPtr(TESDataHandler::get_singleton(context.address_library)?);
        let tes_form_get_file_fn = load_get_file_fn(context.address_library)?;
        let tes_form_v_table = SendPtr(TESFormVTABLE::load(context.address_library)?);

        // These ID are iffy, I used reverse_scan to find them, but I don't know if that means they will
        // continue to work in new versions
        let first_person_fov_ptr = SendMutPtr(context.address_library.get_ptr(1396315)?.cast::<f32>());
        let third_person_fov_ptr = SendMutPtr(context.address_library.get_ptr(738690)?.cast::<f32>());
        let base_address = SendMutPtr(context.address_library.base_address());

        let (data_handler_ready_sender, data_handler_ready_receiver) = channel();

        // info!("reverse scan: {:?}", context.address_library.reverse_scan(0x38C9384, 1024));

        let loaded_addresses = LoadedAddresses {
            player_camera_ptr,
            player_character_ptr,
            data_handler_ptr,
            first_person_fov_ptr,
            third_person_fov_ptr,
            tes_form_get_file_fn,
            tes_form_v_table,
            _base_address: base_address
        };

        let thread = std::thread::spawn(move || {

            if let Err(e) = data_handler_ready_receiver.recv() {
                error!("Error while waiting for data_handler_ready_receiver signal: {e:?}");
                return;
            }

            let mut run_context = RunContext::new(settings, loaded_addresses, debug_server);

            loop {
                if let Err(e) = run_context.run() {
                    error!("Error while running main loop: {e:?}");
                    break;
                }
            }
        });

        Ok(RunContextHandle {
            _thread: thread,
            data_handler_ready_sender,
        })
    }

    fn new(settings: Settings, loaded_addresses: LoadedAddresses, debug_server: Option<DebugServer>) -> Self {
        let data_handler_ptr = unsafe { *loaded_addresses.data_handler_ptr.0 };
        assert!(!data_handler_ptr.is_null());

        let mut mod_lookup = AHashMap::new();

        let files = unsafe { (*data_handler_ptr).compiled_file_collection.files }.as_slice();
        let small_files = unsafe { (*data_handler_ptr).compiled_file_collection.small_files }.as_slice();

        for file in iter_ptr_slice(files) {
            let prefix = unsafe { (*file).compile_index };
            let filename = unsafe { (*file).filename.as_ptr() };
            let filename = unsafe { CStr::from_ptr(filename as *const _) };
            if let Ok(filename) = filename.to_str() {
                let filename = OsString::from(filename);
                mod_lookup.insert(filename, ModPrefix::Normal { prefix });
            }
        }

        for small_file in iter_ptr_slice(small_files) {
            let prefix = unsafe { (*small_file).small_file_compile_index };
            let filename = unsafe { (*small_file).filename.as_ptr() };
            let filename = unsafe { CStr::from_ptr(filename as *const _) };
            if let Ok(filename) = filename.to_str() {
                let filename = OsString::from(filename);
                mod_lookup.insert(filename, ModPrefix::Small { prefix });
            }
        }

        info!("Mod Lookup: {mod_lookup:#?}");

        Self {
            _settings: settings,
            debug_server,
            loaded_addresses,
            zoom_data_override: None,
            mod_lookup,
            epoch: Instant::now(),
        }
    }

    pub fn run(&mut self) -> anyhow::Result<()> {
        let timestamp = TimeStamp::now(&self.epoch);

        let mut set_zoom_multi = None;

        if let Some(debug_server) = &self.debug_server {
            while let Some(m) = debug_server.try_recv() {
                match m {
                    ClientMessage::SetCameraData(_) => {}
                    ClientMessage::SetZoomMultiplier(f) => {
                        set_zoom_multi = Some(f);
                    }
                }
            }
        }

        let player_camera = unsafe { *self.loaded_addresses.player_camera_ptr.0 };
        if player_camera.is_null() {
            // info!("player_camera is null")
        } else {
            // let offset = unsafe {
            //     player_camera.byte_offset_from(self.base_address.0)
            // };
            // info!("cam: {:p}, offset: {:x}", player_camera, offset);

            if let Some(debug_server) = &self.debug_server {
                let camera_data = unsafe {
                    CameraData {
                        model_base_fov: (*player_camera).model_base_fov,
                        first_person_fov_setting: *self.loaded_addresses.first_person_fov_ptr.0,
                        third_person_fov_setting: *self.loaded_addresses.third_person_fov_ptr.0,
                        current_base_fov: (*player_camera).current_base_fov,
                        fov_adjust_current: (*player_camera).fov_adjust_current,
                        fov_adjust_target: (*player_camera).fov_adjust_target,
                        fov_adjust_per_sec: (*player_camera).fov_adjust_per_sec,
                    }
                };

                debug_server.lossy_send(ServerMessage::CameraDataUpdate((timestamp, camera_data)));
            }
        }

        let player_character = unsafe { *self.loaded_addresses.player_character_ptr.0 };
        if player_character.is_null() {
            // info!("player_character is null");
        } else {
            // let mut weapon_data = None;

            // Has it
            let biped = unsafe { (*player_character).actor.biped };
            if biped.is_null() {
                // info!("player_character->biped is null");
            } else {
                let instance_data = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].parent.instance_data };
                let mod_extra = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].mod_extra };
                let weapon_form = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].parent.form };
                if instance_data.is_null() || weapon_form.is_null() {
                    // info!("player_character->biped->objects[..].instance_data is null");
                } else {
                    let weapon_data = instance_data.cast::<TESObjectWEAPData>();
                    // let weapon = unsafe { weapon_data.byte_offset(-(offset_of!(TESObjectWEAP, weapon_data) as isize)).cast::<TESObjectWEAP>() };
                    let weapon = weapon_form.cast::<TESObjectWEAP>();
                    let zoom_data = unsafe { (*weapon_data).zoom_data };

                    let zoom_data = if zoom_data.is_null() {
                        None
                    } else {
                        if let Some(set_zoom_multi) = set_zoom_multi.take() {
                            let zoom_data_override = Box::new(UnsafeCell::new(BGSZoomData::new(
                                unsafe { (*zoom_data).form },
                                BGSZoomDataInner::new(
                                    set_zoom_multi,
                                    unsafe { (*zoom_data).zoom_data.overlay },
                                    unsafe { (*zoom_data).zoom_data.overlay },
                                    unsafe { (*zoom_data).zoom_data.camera_offset },
                                ),
                                unsafe { (*zoom_data).image_space_modifier },
                            )));
                            let ptr = zoom_data_override.get();

                            let old_override = self.zoom_data_override.replace(zoom_data_override);

                            unsafe { (*weapon_data).zoom_data = ptr; }

                            drop(old_override);
                        }

                        let form = unsafe { addr_of_mut!((*zoom_data).form) };
                        let form_file = unsafe { (self.loaded_addresses.tes_form_get_file_fn)(form, -1) };

                        Some(ZoomData {
                            ptr: zoom_data as usize,
                            form_id: unsafe { (*zoom_data).form.form_id },
                            form_flags: unsafe { (*zoom_data).form.form_flags },
                            in_game_form_flags: unsafe { (*zoom_data).form.in_game_form_flags },
                            form_type: unsafe { (*zoom_data).form.form_type },
                            source_files_ptr: unsafe { (*zoom_data).form.source_files as usize },
                            multiplier: unsafe { (*zoom_data).zoom_data.zoom_multiplier },
                            overlay: unsafe { (*zoom_data).zoom_data.overlay },
                            image_space_modifier_form_id: unsafe { (*zoom_data).zoom_data.image_space_modifier_form_id },
                            camera_offset: unsafe { (*zoom_data).zoom_data.camera_offset },
                            image_space_modifier: unsafe { (*zoom_data).image_space_modifier as usize },
                            mod_info: (!form_file.is_null()).then(|| {
                                let byte_copy = unsafe { (*form_file).filename };
                                let filename = CStr::from_bytes_until_nul(&byte_copy[..])
                                    .unwrap_or_else(|_| c"Invalid File Name");

                                ModInfo {
                                    filename: CString::from(filename),
                                    compile_index: unsafe { (*form_file).compile_index },
                                    small_file_compile_index: unsafe { (*form_file).small_file_compile_index },
                                }
                            }),
                        })
                    };

                    let mut attachments = Vec::new();
                    if !mod_extra.is_null() {
                        let indices= BGSObjectInstanceExtra::get_index_data(mod_extra);
                        if !indices.is_null() {
                            let len = unsafe { (*indices).len() };
                            for i in 0..len {
                                let index = unsafe { (*indices).as_mut_ptr().offset(i as isize) };

                                attachments.push(unsafe { (*index).object_id });
                                // debug!("i: {i}");
                                // debug!("form_id: {:X}", unsafe { (*index).object_id });
                                // debug!("index: {}", unsafe { (*index).index });
                                // debug!("rank: {}", unsafe { (*index).rank });
                                // debug!("disabled: {}", unsafe { (*index).disabled });
                            }
                        }
                    }

                    let name= unsafe { (*weapon).full_name.full_name.data.data };
                    let name = BSStringPoolEntry::get_data(name);
                    let name = if name.is_null() {
                        c"No Name"
                    } else {
                        unsafe { CStr::from_ptr(name) }
                    };
                    let name = CString::from(name);

                    let form = unsafe { addr_of_mut!((*weapon).form) };
                    let form_file = unsafe { (self.loaded_addresses.tes_form_get_file_fn)(form, -1) };

                    let mut keywords = Vec::new();
                    {
                        let keywords_form = unsafe { (*weapon_data).keywords };
                        if !keywords_form.is_null() {
                            let keyword_count = unsafe { (*keywords_form).num_keywords };
                            for i in 0..keyword_count {
                                let k = unsafe { *(*keywords_form).keywords.offset(i as isize) };
                                if !k.is_null() {
                                    let editor_id = unsafe { (*k).editor_id.data };
                                    let editor_id =BSStringPoolEntry::get_data(editor_id);
                                    let editor_id = if editor_id.is_null() {
                                        c"No EditorID"
                                    } else {
                                        unsafe { CStr::from_ptr(editor_id) }
                                    };
                                    let editor_id = editor_id.to_string_lossy().into_owned();

                                    keywords.push((
                                        unsafe { (*k).form.form_id },
                                        editor_id
                                    ))
                                }
                            }
                        }
                    }

                    let weapon_data = WeaponData {
                        zoom_data,
                        name,
                        form_id: unsafe { (*weapon).form.form_id },
                        weapon_ptr: weapon as usize,
                        weapon_data_ptr: weapon_data as usize,
                        weapon_extra_data_ptr: mod_extra as usize,
                        attachments,
                        keywords,
                        mod_info: (!form_file.is_null()).then(|| {
                            let byte_copy = unsafe { (*form_file).filename };
                            let filename = CStr::from_bytes_until_nul(&byte_copy[..])
                                .unwrap_or_else(|_| c"Invalid File Name");

                            ModInfo {
                                filename: CString::from(filename),
                                compile_index: unsafe { (*form_file).compile_index },
                                small_file_compile_index: unsafe { (*form_file).small_file_compile_index },
                            }
                        }),
                    };

                    if let Some(debug_server) = &self.debug_server {
                        debug_server.lossy_send(ServerMessage::WeaponDataUpdate((timestamp, weapon_data)));
                    }
                }
            }

            /*let mut print_equipped = |items: *const BSTArray<EquippedItem>| {
                let size = unsafe { (*items).size };

                // info!("items size: {size}");
                if size > 0 {
                    for i in 0..size {
                        // info!("Checking item [{i}]");
                        let equipped_item = unsafe { (*items).allocator.data.offset(i as isize) };
                        let instance_data = unsafe { (*equipped_item).instance_data };
                        if instance_data.is_null() {
                            // info!("null instance data")
                        } else {
                            let weapon_data = instance_data.cast::<TESObjectWEAPData>();
                            let zoom_data = unsafe { (*weapon_data).zoom_data };
                            info!("a: {:p}", zoom_data);
                            if zoom_data.is_null() {
                                // info!("zoom_data is null");
                            } else {
                                // if let Some(set_zoom_multi) = set_zoom_multi.take() {
                                //     // info!("writing fov_multiplier");
                                //     unsafe { (*zoom_data).fov_multiplier = set_zoom_multi; }
                                // }
                                //
                                // zoom_multiplier = Some(unsafe { (*zoom_data).fov_multiplier });

                                // info!("fov_multiplier: {}", unsafe { (*zoom_data).fov_multiplier });
                                // info!("is_mod_form_id: {}", unsafe { (*zoom_data).is_mod_form_id });
                                // info!("is_mod: {:p}", unsafe { (*zoom_data).is_mod });
                            }
                        }
                    }
                }
            };

            // Doesn't have it
            let last_one_hand_items = unsafe { addr_of!((*player_character).last_one_hand_items) };
            // info!("Checking last_one_hand_items");
            // print_equipped(last_one_hand_items);

            // Has it, exists on the weapon mod itself, so two guns using the same scope will use the same value,
            // but it is not persisted between saves
            let current_process = unsafe { (*player_character).current_process };
            // info!("current_process: {:p}", current_process);
            if !current_process.is_null() {
                let middle_high= unsafe { (*current_process).middle_high };
                // info!("middle_high: {:p}", middle_high);
                if !middle_high.is_null() {
                    let equipped_items = unsafe { addr_of!((*middle_high).equipped_items) };
                    print_equipped(equipped_items);
                }
            }

            if let Some((debug_server, zoom_multiplier)) = self.debug_server.as_ref().zip(weapon_data) {
                debug_server.lossy_send(ServerMessage::ZoomMultiplierUpdate((timestamp, zoom_multiplier)));
            }*/
        }

        std::thread::sleep(std::time::Duration::from_millis(1));
        // std::thread::sleep(std::time::Duration::from_millis(1000)); // TODO

        Ok(())
    }
}

fn iter_ptr_slice<T>(slice: *mut [*mut T]) -> impl Iterator<Item=*mut T> {
    let len = unsafe { (*slice).len() };
    (0..len).map(move |i| {
        unsafe { *((*slice).as_mut_ptr().offset(i as isize)) }
    })
}

struct SendMutPtr<T>(*mut T);

unsafe impl<T> Send for SendMutPtr<T> {}
unsafe impl<T> Sync for SendMutPtr<T> {}

struct SendPtr<T>(*const T);

unsafe impl<T> Send for SendPtr<T> {}
unsafe impl<T> Sync for SendPtr<T> {}
