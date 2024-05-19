pub mod bool32;
pub mod plugin_api;
pub mod tes_camera;
pub mod player_weapon;
pub mod control_map;
pub mod function;
pub mod player_controls;


pub struct SendMutPtr<T>(pub *mut T);

unsafe impl<T> Send for SendMutPtr<T> {}
unsafe impl<T> Sync for SendMutPtr<T> {}

pub struct SendPtr<T>(pub *const T);

unsafe impl<T> Send for SendPtr<T> {}
unsafe impl<T> Sync for SendPtr<T> {}

