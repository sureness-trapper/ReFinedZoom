use anyhow::anyhow;
use struct_layout::struct_layout;
use crate::address_library::AddressLibrary;

#[struct_layout(size = 0x28)]
pub struct TESCameraState {
    #[layout(offset = 0x18)]
    pub camera: *mut TESCamera,
    #[layout(offset = 0x20)]
    pub id: u32
}

#[struct_layout(size = 0x40)]
pub struct NiTransform {
    #[layout(offset=0x00)]
    pub rotate: [f32; 12],
    #[layout(offset=0x30)]
    pub translate: [f32; 3],
    #[layout(offset=0x3C)]
    pub scale: f32
}

#[struct_layout(size = 0x120)]
pub struct NiAVObject {
    #[layout(offset=0x030)]
    pub local: NiTransform,
    #[layout(offset=0x070)]
    pub world: NiTransform,
}

#[struct_layout(size = 0x140)]
pub struct NiNode {
    #[layout(offset = 0x000)]
    pub base: NiAVObject
}

#[struct_layout(size = 0x38)]
pub struct TESCamera {
    #[layout(offset = 0x08)]
    pub rotation_input: [f32; 2],
    #[layout(offset = 0x1C)]
    pub zoom_input: f32,
    #[layout(offset = 0x20)]
    pub camera_root: *mut NiNode,
    #[layout(offset = 0x28)]
    pub current_state: *mut TESCameraState,
    #[layout(offset = 0x30)]
    pub enabled: bool,
}

#[struct_layout(size = 0x1B0)]
pub struct PlayerCamera {
    #[layout(offset = 0x000)]
    pub tes_camera: TESCamera,

    #[layout(offset = 0x0E0)]
    pub camera_states: [*mut TESCameraState; 13],

    /// Used for the 3d world itself, switches between first person FOV and
    /// third person as you switch mode.
    #[layout(offset = 0x168)]
    pub current_base_fov: f32,
    /// Used for gun, hands, pipboy, etc... in first person.
    /// IMPORTANT: This value will be serialized into the game save,
    /// but this should be synchronised with the third person FOV.
    #[layout(offset = 0x16C)]
    pub model_base_fov: f32,
    #[layout(offset = 0x170)]
    pub fov_adjust_current: f32,
    #[layout(offset = 0x174)]
    pub fov_adjust_target: f32,
    #[layout(offset = 0x178)]
    pub fov_adjust_per_sec: f32,
    #[layout(offset = 0x17C)]
    pub fov_animator_adjust: f32,
    #[layout(offset = 0x1A5)]
    pub bow_zoomed_in: bool,
    #[layout(offset = 0x1A9)]
    pub adjust_fov: bool,
}

impl PlayerCamera {
    pub fn get_singleton(address_library: &AddressLibrary) -> anyhow::Result<*mut *mut PlayerCamera> {
        let camera = address_library
            .get_ptr(1171980)
            .map(|ptr| ptr.cast::<*mut PlayerCamera>())?;
        if camera.is_null() {
            return Err(anyhow!("**PlayerCamera found to be null"));
        }

        Ok(camera)
    }
}