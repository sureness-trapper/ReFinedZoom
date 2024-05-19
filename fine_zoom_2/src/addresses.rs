use std::num::NonZeroUsize;
use std::ptr::addr_of_mut;
use num_traits::cast::FromPrimitive;
use f4se_sys::address_library::AddressLibrary;
use f4se_sys::ffi::control_map::{ControlMap, InputContextId};
use f4se_sys::ffi::function::load_native_function_base_call;
use f4se_sys::ffi::player_weapon::{ActorState, BGSZoomData, BipedAnim, GetFileFn, load_bs_string_pool_get_entry_fn, load_get_file_fn, PlayerCharacter, RangedData, TESDataHandler, TESFormVTABLE, TESObjectWEAPData};
use f4se_sys::ffi::{SendMutPtr, SendPtr};
use f4se_sys::ffi::player_controls::{PlayerControls, RegisterHandler};
use f4se_sys::ffi::tes_camera::PlayerCamera;
use crate::rule_engine::InputVector;

pub struct LoadedAddresses {
    pub player_camera_ptr: SendMutPtr<*mut PlayerCamera>,
    pub player_character_ptr: SendMutPtr<*mut PlayerCharacter>,
    pub data_handler_ptr: SendMutPtr<*mut TESDataHandler>,
    pub control_map_ptr: SendMutPtr<*mut ControlMap>,
    pub first_person_fov_ptr: SendMutPtr<f32>,
    pub third_person_fov_ptr: SendMutPtr<f32>,
    pub tes_form_get_file_fn: GetFileFn,
    pub tes_form_v_table: SendPtr<TESFormVTABLE>,
    pub player_controls: SendMutPtr<*mut PlayerControls>,
    pub player_controls_register: RegisterHandler,
    _base_address: SendMutPtr<std::ffi::c_void>,
}

pub struct WeaponData {
    pub instance_ptr: NonZeroUsize,
    pub zoom_data_ptr_location: *mut *mut BGSZoomData,
    pub ranged_data_ptr_location: *mut *mut RangedData,
    pub input_vector: InputVector
}

#[derive(Copy, Clone)]
pub struct CameraData {
    pub fov_adjust_current: f32,
    pub fov_adjust_target: f32,
    pub fov_adjust_per_sec: f32,
    pub model_base_fov: f32,
    pub current_base_fov: f32,
    pub zoom_level: f32,
    pub is_aiming: bool,
    model_base_fov_ptr: *mut f32,
}

impl CameraData {
    pub fn set_model_base_fov(&mut self, model_base_fov: f32) {
        if !self.model_base_fov_ptr.is_null() {
            unsafe { *self.model_base_fov_ptr = model_base_fov; }
        }
    }

    pub fn calculate_fov_adjust_for_zoom(&self, zoom_level: f32) -> f32 {
        ((self.current_base_fov / 2.0).to_radians().tan() / zoom_level).atan().to_degrees() * 2.0 - self.current_base_fov
    }
}

pub struct ControlMapData {
    pub context_priority_stack: Vec<Option<InputContextId>>
}

impl LoadedAddresses {
    pub fn load(address_library: &AddressLibrary) -> anyhow::Result<Self> {
        let player_camera_ptr = SendMutPtr(PlayerCamera::get_singleton(address_library)?);
        let player_character_ptr = SendMutPtr(PlayerCharacter::get_singleton(address_library)?);
        let data_handler_ptr = SendMutPtr(TESDataHandler::get_singleton(address_library)?);
        let control_map_ptr = SendMutPtr(ControlMap::get_singleton(address_library)?);
        let tes_form_get_file_fn = load_get_file_fn(address_library)?;
        let tes_form_v_table = SendPtr(TESFormVTABLE::load(address_library)?);
        load_bs_string_pool_get_entry_fn(address_library)?;
        load_native_function_base_call(address_library)?;

        let player_controls = SendMutPtr(PlayerControls::get_singleton(address_library)?);
        let player_controls_register = PlayerControls::load_register_handler(address_library)?;

        // These ID are iffy, I used reverse_scan to find them, but I don't know if that means they will
        // continue to work in new versions.
        // I found these memory addresses by using the `fov {} {}` command and looking for those
        // exact values in memory using CheatEngine.
        let first_person_fov_ptr = SendMutPtr(address_library.get_ptr(1396315)?.cast::<f32>());
        let third_person_fov_ptr = SendMutPtr(address_library.get_ptr(738690)?.cast::<f32>());
        let base_address = SendMutPtr(address_library.base_address());

        Ok(LoadedAddresses {
            player_camera_ptr,
            player_character_ptr,
            data_handler_ptr,
            control_map_ptr,
            first_person_fov_ptr,
            third_person_fov_ptr,
            tes_form_get_file_fn,
            tes_form_v_table,
            player_controls,
            player_controls_register,
            _base_address: base_address,
        })
    }

    pub fn get_weapon_data(&self) -> Option<WeaponData> {
        let mut result = None;

        // Be careful and catch any errors, and if one happens
        // then just return None.
        let _ = microseh::try_seh(|| {
            result = self.get_weapon_data_inner();
        }).ok()?;

        result
    }

    fn get_weapon_data_inner(&self) -> Option<WeaponData> {
        let player_character = unsafe { *self.player_character_ptr.0 };
        if player_character.is_null() {
            return None;
        }

        let biped = unsafe { (*player_character).first_person_biped_anim };
        if biped.is_null() {
            return None;
        }

        let instance_data = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].parent.instance_data };
        let instance_ptr = NonZeroUsize::new(instance_data as usize)?;

        let instance_extra_data = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].mod_extra };
        let weapon_form = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].parent.form };

        if instance_extra_data.is_null() || weapon_form.is_null() {
            return None;
        }

        let mut form_ids = Vec::new();
        // Add the base weapons FormID
        form_ids.push(unsafe { (*weapon_form).form_id });

        let weapon_data = instance_data.cast::<TESObjectWEAPData>();
        let zoom_data_ptr_location = unsafe { addr_of_mut!((*weapon_data).zoom_data) };
        let ranged_data_ptr_location = unsafe { addr_of_mut!((*weapon_data).ranged_data) };
        let zoom_data = unsafe { *zoom_data_ptr_location };

        // If present then add the ZoomData's FormID
        if !zoom_data.is_null() {
            let form_id = unsafe { (*zoom_data).form.form_id };
            if form_id != 0 {
                form_ids.push(form_id);
            }
        }

        // Add FormID's of all the keywords on the weapon
        let keywords_form = unsafe { (*weapon_data).keywords };
        if keywords_form.is_null() || unsafe { (*keywords_form).keywords.is_null() } {
            return None;
        }
        let keyword_count = unsafe { (*keywords_form).num_keywords };
        for i in 0..keyword_count {
            let k = unsafe { *(*keywords_form).keywords.offset(i as isize) };
            form_ids.push(unsafe { (*k).form.form_id });
        }

        // Add FormID's of all the weapon attachments
        let indices = f4se_sys::ffi::player_weapon::BGSObjectInstanceExtra::get_index_data(instance_extra_data);
        if !indices.is_null() {
            let len = unsafe { (*indices).len() };
            for i in 0..len {
                let index = unsafe { (*indices).as_mut_ptr().offset(i as isize) };
                form_ids.push(unsafe { (*index).object_id });
            }
        }

        let end_instance_data = unsafe { (*biped).objects[BipedAnim::WEAPON_GUN].parent.instance_data };
        if end_instance_data != instance_data {
            // If the weapon instance pointer changes since the start of this function then consider the
            // results invalid so just return None.
            return None;
        }

        Some(WeaponData {
            instance_ptr,
            zoom_data_ptr_location,
            ranged_data_ptr_location,
            input_vector: InputVector {
                form_ids,
            },
        })
    }

    pub fn get_camera_data(&self) -> Option<CameraData> {
        let mut result = None;

        // Be careful and catch any errors, and if one happens
        // then just return None.
        let _ = microseh::try_seh(|| {
            result = self.get_camera_data_inner();
        }).ok()?;

        result
    }

    fn get_camera_data_inner(&self) -> Option<CameraData> {
        let player_camera = unsafe { *self.player_camera_ptr.0 };
        if player_camera.is_null() {
            return None;
        }
        let player_character = unsafe { *self.player_character_ptr.0 };
        if player_character.is_null() {
            return None;
        }

        let fov_adjust_current = unsafe { (*player_camera).fov_adjust_current };
        let fov_adjust_target = unsafe { (*player_camera).fov_adjust_target };
        let fov_adjust_per_sec = unsafe { (*player_camera).fov_adjust_per_sec };
        let current_base_fov = unsafe { (*player_camera).current_base_fov };
        let model_base_fov = unsafe { (*player_camera).model_base_fov };
        let model_base_fov_ptr = unsafe { addr_of_mut!((*player_camera).model_base_fov) };

        let adjusted_first_person_fov = current_base_fov + fov_adjust_current;
        let zoom_level = (current_base_fov / 2.0).to_radians().tan() / (adjusted_first_person_fov / 2.0).to_radians().tan();

        let actor_state = unsafe { (*player_character).actor.actor_state.bit_field };
        let is_aiming = (actor_state & ActorState::AIM_MASK) != 0;

        Some(CameraData {
            fov_adjust_current,
            fov_adjust_target,
            fov_adjust_per_sec,
            model_base_fov,
            current_base_fov,
            zoom_level,
            is_aiming,
            model_base_fov_ptr,
        })
    }

    pub fn get_control_map_data(&self) -> Option<ControlMapData> {
        let mut result = None;

        // Be careful and catch any errors, and if one happens
        // then just return None.
        let _ = microseh::try_seh(|| {
            result = self.get_control_map_data_inner();
        }).ok()?;

        result
    }

    fn get_control_map_data_inner(&self) -> Option<ControlMapData> {
        let control_map = unsafe { *self.control_map_ptr.0 };
        if control_map.is_null() {
            return None;
        }

        let context_priority_stack=  unsafe { (*control_map).context_priority_stack.as_slice() };
        if context_priority_stack.is_null() {
            return None;
        }
        let context_priority_stack = unsafe { (*context_priority_stack).to_vec() };

        let context_priority_stack = context_priority_stack.into_iter()
            .map(|i| InputContextId::from_i32(i))
            .collect::<Vec<_>>();

        Some(ControlMapData {
            context_priority_stack,
        })
    }
}