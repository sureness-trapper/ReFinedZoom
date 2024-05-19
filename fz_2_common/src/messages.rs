use std::ffi::CString;
use std::time::{Duration, Instant};
use bitcode::{Decode, Encode};

#[derive(Copy, Clone, Debug, Decode, Encode)]
pub struct TimeStamp {
    /// Time since started recording
    time: Duration
}

impl TimeStamp {
    pub fn now(epoch: &Instant) -> Self {
        Self {
            time: epoch.elapsed(),
        }
    }

    pub fn duration_since(&self, past: &TimeStamp) -> Duration {
        self.time.checked_sub(past.time).unwrap_or_default()
    }

    pub fn is_after(&self, other: &TimeStamp) -> bool {
        self.time > other.time
    }
}

#[derive(Copy, Clone, PartialEq, Debug, Decode, Encode)]
pub struct CameraData {
    pub first_person_fov_setting: f32,
    pub third_person_fov_setting: f32,
    pub model_base_fov: f32,
    pub current_base_fov: f32,
    pub fov_adjust_current: f32,
    pub fov_adjust_target: f32,
    pub fov_adjust_per_sec: f32,
    pub fov_animator_adjust: f32,
    pub actor_state: u64,
    pub bow_zoomed_in: bool,
    pub adjust_fov: bool,
    pub rotation_input: [f32; 2],
    pub pitch: f32,
    pub rotation: [f32; 3],
    pub world_rotate: [f32; 12],
    pub local_rotate: [f32; 12],
    pub zoom_input: f32,
    pub iron_sigh_enabled: bool,
    pub iron_sigh_zoom_input: f32,
    pub state: u32,
}

impl CameraData {
    pub fn adjusted_first_person_fov(&self) -> f32 {
        self.current_base_fov + self.fov_adjust_current
    }

    pub fn adjusted_model_fov(&self) -> f32 {
        self.model_base_fov + self.fov_adjust_current
    }

    pub fn fov_factor(&self) -> f32 {
        (self.current_base_fov / 2.0).to_radians().tan() / (self.adjusted_first_person_fov() / 2.0).to_radians().tan()
    }
}

#[derive(Clone, PartialEq, Debug, Decode, Encode)]
pub struct ModInfo {
    pub filename: CString,
    pub compile_index: u8,
    pub small_file_compile_index: u16
}

#[derive(Clone, PartialEq, Debug, Decode, Encode)]
pub struct ZoomData {
    pub ptr: usize,
    pub form_id: u32,
    pub form_flags: u32,
    pub in_game_form_flags: u16,
    pub form_type: u8,
    pub source_files_ptr: usize,
    pub multiplier: f32,
    pub sighted_transition_seconds: f32,
    pub overlay: u32,
    pub image_space_modifier_form_id: u32,
    pub camera_offset: [f32; 3],
    pub image_space_modifier: usize, // Print as pointer
    pub mod_info: Option<ModInfo>
}

#[derive(Clone, PartialEq, Debug, Decode, Encode)]
pub struct WeaponData {
    pub zoom_data: Option<ZoomData>,
    pub name: CString,
    pub form_id: u32,
    pub weapon_ptr: usize,
    pub weapon_data_ptr: usize,
    pub weapon_extra_data_ptr: usize,
    pub attachments: Vec<u32>,
    pub keywords: Vec<(u32, String)>,
    pub mod_info: Option<ModInfo>
}

#[derive(Clone, PartialEq, Debug, Decode, Encode)]
pub struct ControlMapData {
    pub context_priority_stack: Vec<i32>
}

#[derive(Clone, Debug, Decode, Encode)]
pub enum ServerMessage {
    CameraDataUpdate((TimeStamp, CameraData)),
    WeaponDataUpdate((TimeStamp, WeaponData)),
    ControlMap((TimeStamp, ControlMapData))
}

#[derive(Copy, Clone, Debug, Decode, Encode)]
pub enum ClientMessage {
    SetCameraData(CameraData),
    SetZoomMultiplier(f32)
}