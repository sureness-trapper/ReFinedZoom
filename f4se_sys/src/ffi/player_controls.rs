use anyhow::anyhow;
use struct_layout::struct_layout;
use crate::address_library::AddressLibrary;


#[struct_layout(size = 0x10)]
pub struct BSInputEventUser {
    #[layout(offset = 0x00)]
    pub v_table: *const std::ffi::c_void,
    #[layout(offset = 0x08)]
    pub enabled: bool,
}

#[struct_layout(size = 0x4C)]
pub struct PlayerControlsData
{
    #[layout(offset = 0x00)]
    pub move_input_vec: [f32; 2],
    #[layout(offset = 0x08)]
    pub look_input_vec: [f32; 2],
    #[layout(offset = 0x10)]
    pub look_input_vec_normalized: [f32; 2],
    #[layout(offset = 0x18)]
    pub prev_move_vec: [f32; 2],
    #[layout(offset = 0x20)]
    pub prev_look_vec: [f32; 2],

    #[layout(offset = 0x44)]
    pub auto_move: bool,
    #[layout(offset = 0x45)]
    pub running: bool,
    #[layout(offset = 0x46)]
    pub toggle_pov: bool,
    #[layout(offset = 0x47)]
    pub vanity_mode_enabled: bool,
    #[layout(offset = 0x48)]
    pub check_held_states: bool,
    #[layout(offset = 0x49)]
    pub setup_held_states_for_release: bool,
}

#[struct_layout(size = 0x50)] // 0x50 = 0x8 * 0xA
pub struct PlayerInputHandlerVTable {
    #[layout(offset = 0x00)]
    pub destructor: unsafe extern "C" fn(this: *mut PlayerInputHandler),
    #[layout(offset = 0x08)]
    pub should_handle_event: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void) -> bool,
    #[layout(offset = 0x10)]
    pub handle_event_kinect: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x18)]
    pub handle_event_device_connect: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x20)]
    pub handle_event_thumb_stick: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x28)]
    pub handle_event_cursor_move: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x30)]
    pub handle_event_mouse_move: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x38)]
    pub handle_event_character: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x40)]
    pub handle_event_button: unsafe extern "C" fn(this: *mut PlayerInputHandler, input_event: *const std::ffi::c_void),
    #[layout(offset = 0x48)]
    pub per_frame_update: unsafe extern "C" fn(this: *mut PlayerInputHandler),
}

#[struct_layout(size = 0x20)]
pub struct PlayerInputHandler {
    #[layout(offset = 0x00)]
    pub base: BSInputEventUser,
    #[layout(offset = 0x10)]
    pub data: *mut PlayerControlsData,
    #[layout(offset = 0x18)]
    pub is_quick_container: bool,
}

#[struct_layout(size = 0x260)]
pub struct PlayerControls {
    #[layout(offset = 0x44)]
    pub data: PlayerControlsData,
}

impl PlayerControls {
    pub fn get_singleton(address_library: &AddressLibrary) -> anyhow::Result<*mut *mut PlayerControls> {
        let camera = address_library
            .get_ptr(544871)?
            .cast::<*mut PlayerControls>();
        if camera.is_null() {
            return Err(anyhow!("**PlayerControls found to be null"));
        }

        Ok(camera)
    }

    pub fn load_register_handler(address_library: &AddressLibrary) -> anyhow::Result<RegisterHandler> {
        let fn_ptr = address_library
            .get_ptr(177801)?;
        let f = unsafe { std::mem::transmute::<_, RegisterHandler>(fn_ptr) };
        Ok(f)
    }
}

pub type RegisterHandler = unsafe extern "C" fn(player_controls: *mut PlayerControls, handler: *mut PlayerInputHandler, is_held_state_handler: bool);