use anyhow::anyhow;
use crate::address_library::AddressLibrary;

#[repr(C)]
pub struct PlayerCamera {
    _unknown_0: [u8; 0x168],
    pub world_fov: f32,
    pub first_person_fov: f32,
    pub fov_adjust_current: f32,
    pub fov_adjust_target: f32,
    pub fov_adjust_per_sec: f32,
    _unknown_1: [u8; 0x1B0 - 0x168 - 5 * 0x4]
}

impl PlayerCamera {
    pub fn get_singleton(address_library: &AddressLibrary) -> anyhow::Result<*mut PlayerCamera> {
        let camera = address_library
            .get_ptr(1171980)
            .map(|ptr| ptr.cast::<*mut PlayerCamera>())?;
        if camera.is_null() {
            return Err(anyhow!("**PlayerCamera found to be null"));
        }
        let camera = unsafe {
            *camera
        };
        if camera.is_null() {
            return Err(anyhow!("*PlayerCamera found to be null"));
        }

        Ok(camera)
    }

    pub fn test(address_library: &AddressLibrary) -> anyhow::Result<*mut *mut PlayerCamera> {
        let camera = address_library
            .get_ptr(1171980)
            .map(|ptr| ptr.cast::<*mut PlayerCamera>())?;
        if camera.is_null() {
            return Err(anyhow!("**PlayerCamera found to be null"));
        }

        Ok(camera)
    }
}