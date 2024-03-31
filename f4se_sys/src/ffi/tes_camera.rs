use anyhow::anyhow;
use struct_layout::struct_layout;
use crate::address_library::AddressLibrary;

#[struct_layout(size = 0x1B0)]
pub struct PlayerCamera {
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