use std::cell::UnsafeCell;
use std::ptr::{addr_of, addr_of_mut};
use std::sync::mpsc::{channel, Receiver, Sender};
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};

use gilrs::{Button, EventType, Gilrs};
use tracing::{error, info};
use winapi::shared::minwindef::{HIWORD, LPARAM, LRESULT, WPARAM};
use winapi::shared::windef::HHOOK;
use winapi::um::winuser::{CallNextHookEx, MOUSEHOOKSTRUCTEX, SetWindowsHookExA, UnhookWindowsHookEx, WH_MOUSE, WHEEL_DELTA, WM_MOUSEWHEEL};

use f4se_sys::ffi::player_controls::{BSInputEventUser, PlayerInputHandler, PlayerInputHandlerVTable};
use f4se_sys::plugin_api::VirtualMachine;
use fz_2_common::user_settings::UserSettings;

use crate::addresses::LoadedAddresses;
use crate::run::{ScopeState, SpawnContext};

pub struct InputManager {
    internal_message_receiver: Receiver<InternalMessages>,
    mouse_hook: HHOOK,
    gamepad_lib: Option<Gilrs>,
    zoom_delta: f32,
    reset_requested: bool,
    last_update: Instant,
    last_frame_interval: f32,
    zoom_in_down: bool,
    zoom_out_down: bool,
    pitch_zoom_down: bool,
    pan_zoom_down: bool,
    controller_pitch_zoom_down: bool,
    controller_pan_zoom_down: bool,
    capture_this_frame: bool,
    should_capture: bool,
    next_response: Option<PerFrameResponse>
}

#[derive(Copy, Clone, Ord, PartialOrd, Eq, PartialEq, Debug)]
enum InternalMessages {
    /// > 0 for scroll up, < 0 for scroll down
    MouseWheelDelta(i16),
    /// > 0 for zoom in, < 0 for zoom out
    ZoomDelta(i16),
    ResetZoomLevel,
    ZoomInStart,
    ZoomInEnd,
    ZoomOutStart,
    ZoomOutEnd,
    PitchZoomStart,
    PitchZoomEnd,
    PanZoomStart,
    PanZoomEnd,
}

impl InputManager {
    pub fn new(spawn_context: &SpawnContext) -> Self {
        let (internal_message_sender, internal_message_receiver) = channel();
        let _ = INTERNAL_MESSAGE_SENDER.set(internal_message_sender)
            .map_err(|_| ()).expect("Only allowed to every create one instance of InputManager");

        let mouse_hook = unsafe {
            SetWindowsHookExA(WH_MOUSE, Some(mouse_callback), std::ptr::null_mut(), spawn_context.spawn_thread_id)
        };
        info!("Mouse Hook Setup");

        let gamepad_lib = match Gilrs::new() {
            Ok(v) => Some(v),
            Err(e) => {
                error!("Failed to initialise gamepad library: {}", e);
                None
            }
        };

        Self {
            internal_message_receiver,
            mouse_hook,
            gamepad_lib,
            zoom_delta: 0.0,
            reset_requested: false,
            last_update: Instant::now(),
            last_frame_interval: 0.0,
            zoom_in_down: false,
            zoom_out_down: false,
            pitch_zoom_down: false,
            pan_zoom_down: false,
            controller_pitch_zoom_down: false,
            controller_pan_zoom_down: false,
            capture_this_frame: false,
            should_capture: false,
            next_response: None,
        }
    }

    pub fn register_papyrus_functions(vm: &mut VirtualMachine) {
        let mut success = vm.register_global_function_0(c"FineZoom2", c"ResetZoomLevel", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ResetZoomLevel);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"ZoomIn", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ZoomDelta(1));
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"ZoomOut", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ZoomDelta(-1));
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"ZoomInStart", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ZoomInStart);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"ZoomInEnd", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ZoomInEnd);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"ZoomOutStart", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ZoomOutStart);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"ZoomOutEnd", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::ZoomOutEnd);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"PitchZoomStart", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::PitchZoomStart);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"PitchZoomEnd", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::PitchZoomEnd);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"PanZoomStart", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::PanZoomStart);
            }
        }, true);
        success &= vm.register_global_function_0(c"FineZoom2", c"PanZoomEnd", || {
            if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
                let _ = internal_message_sender.send(InternalMessages::PanZoomEnd);
            }
        }, true);

        if !success {
            error!("Failed to register `FineZoom2` native functions")
        }
    }

    pub fn update(&mut self, user_settings: &UserSettings, scope_state: ScopeState, per_frame_data: PerFrameData) {
        let now = Instant::now();
        self.last_frame_interval = now.saturating_duration_since(self.last_update).as_secs_f32();
        self.last_update = now;
        self.capture_this_frame = false;
        self.should_capture = false;

        // "A", "B", "X", "Y", "Left Button", "Right Button", "Start", "Select", "Mode", "Left Stick", "Right Stick", "DPad Up", "DPad Right", "DPad Down", "DPad Left"
        const GAMEPAD_BUTTON_MAP: [Button; 15] = [
            Button::South, Button::East, Button::West, Button::North,
            Button::LeftTrigger, Button::RightTrigger,
            Button::Start, Button::Select, Button::Mode,
            Button::LeftThumb, Button::RightThumb,
            Button::DPadUp, Button::DPadRight, Button::DPadDown, Button::DPadLeft
        ];
        let gamepad_reset_button_valid =
            1 <= user_settings.controller_zoom_reset_button
                && user_settings.controller_zoom_reset_button <= GAMEPAD_BUTTON_MAP.len() as i32;
        let gamepad_reset_button = gamepad_reset_button_valid.then(|| {
            GAMEPAD_BUTTON_MAP[user_settings.controller_zoom_reset_button as usize - 1]
        });


        let gamepad_pitch_zoom_button_valid =
            1 <= user_settings.controller_pitch_zoom_button
                && user_settings.controller_pitch_zoom_button <= GAMEPAD_BUTTON_MAP.len() as i32;
        let gamepad_pitch_zoom_button = gamepad_pitch_zoom_button_valid.then(|| {
            GAMEPAD_BUTTON_MAP[user_settings.controller_pitch_zoom_button as usize - 1]
        });

        let gamepad_pan_zoom_button_valid =
            1 <= user_settings.controller_pan_zoom_button
                && user_settings.controller_pan_zoom_button <= GAMEPAD_BUTTON_MAP.len() as i32;
        let gamepad_pan_zoom_button = gamepad_pan_zoom_button_valid.then(|| {
            GAMEPAD_BUTTON_MAP[user_settings.controller_pan_zoom_button as usize - 1]
        });

        let mut wheel_delta_sum = 0i32;
        let mut zoom_delta_sum = 0i32;
        let mut d_pad_vertical_delta_sum = 0i32;
        let mut d_pad_horizontal_delta_sum = 0i32;
        let mut d_pad_vertical_held_sign = 0i32;
        let mut d_pad_horizontal_held_sign = 0i32;
        self.reset_requested = false;

        if let Some(g) = &mut self.gamepad_lib {
            while let Some(e) = g.next_event() {
                match e.event {
                    EventType::ButtonPressed(button, _) => {
                        match button {
                            Button::DPadUp => {
                                d_pad_vertical_delta_sum = d_pad_vertical_delta_sum.saturating_add(1);
                            }
                            Button::DPadDown => {
                                d_pad_vertical_delta_sum = d_pad_vertical_delta_sum.saturating_add(-1);
                            }
                            Button::DPadLeft => {
                                d_pad_horizontal_delta_sum = d_pad_horizontal_delta_sum.saturating_add(-1);
                            }
                            Button::DPadRight => {
                                d_pad_horizontal_delta_sum = d_pad_horizontal_delta_sum.saturating_add(1);
                            }
                            _ => {}
                        }
                        if let Some(gamepad_reset_button) = gamepad_reset_button {
                            if gamepad_reset_button == button {
                                self.reset_requested = true;
                            }
                        }
                    }
                    EventType::ButtonRepeated(_, _) => {}
                    EventType::ButtonReleased(_, _) => {}
                    EventType::ButtonChanged(_, _, _) => {}
                    EventType::AxisChanged(_, _, _) => {}
                    EventType::Connected => {}
                    EventType::Disconnected => {}
                    EventType::Dropped => {}
                }
            }

            self.controller_pitch_zoom_down = false;
            self.controller_pan_zoom_down = false;
            for (_, gamepad) in g.gamepads() {
                if gamepad.is_pressed(Button::DPadUp) {
                    d_pad_vertical_held_sign += 1;
                }
                if gamepad.is_pressed(Button::DPadDown) {
                    d_pad_vertical_held_sign -= 1;
                }
                if gamepad.is_pressed(Button::DPadRight) {
                    d_pad_horizontal_held_sign += 1;
                }
                if gamepad.is_pressed(Button::DPadLeft) {
                    d_pad_horizontal_held_sign -= 1;
                }
                if let Some(gamepad_pitch_zoom_button) = gamepad_pitch_zoom_button {
                    if gamepad.is_pressed(gamepad_pitch_zoom_button) {
                        self.controller_pitch_zoom_down = true;
                    }
                }
                if let Some(gamepad_pan_zoom_button) = gamepad_pan_zoom_button {
                    if gamepad.is_pressed(gamepad_pan_zoom_button) {
                        self.controller_pan_zoom_down = true;
                    }
                }
            }
        }

        while let Ok(msg) = self.internal_message_receiver.try_recv() {
            match msg {
                InternalMessages::MouseWheelDelta(delta) => {
                    wheel_delta_sum = wheel_delta_sum.saturating_add(delta as i32);
                }
                InternalMessages::ZoomDelta(delta) => {
                    zoom_delta_sum = zoom_delta_sum.saturating_add(delta as i32);
                }
                InternalMessages::ResetZoomLevel => {
                    self.reset_requested = true;
                }
                InternalMessages::ZoomInStart => {
                    self.zoom_in_down = true;
                }
                InternalMessages::ZoomInEnd => {
                    self.zoom_in_down = false;
                }
                InternalMessages::ZoomOutStart => {
                    self.zoom_out_down = true;
                }
                InternalMessages::ZoomOutEnd => {
                    self.zoom_out_down = false;
                }
                InternalMessages::PitchZoomStart => {
                    self.pitch_zoom_down = true;
                }
                InternalMessages::PitchZoomEnd => {
                    self.pitch_zoom_down = false;
                }
                InternalMessages::PanZoomStart => {
                    self.pan_zoom_down = true;
                }
                InternalMessages::PanZoomEnd => {
                    self.pan_zoom_down = false;
                }
            }
        }

        if let ScopeState::NotScoped = scope_state {
            self.zoom_out_down = false;
            self.zoom_in_down = false;
            self.pitch_zoom_down = false;
            self.pan_zoom_down = false;
        }

        let mut keyboard_hold_sign = 0;
        if self.zoom_in_down {
            keyboard_hold_sign += 1;
        }
        if self.zoom_out_down {
            keyboard_hold_sign -= 1;
        }
        let keyboard_delta = keyboard_hold_sign as f32 * self.last_frame_interval * user_settings.hotkey_hold_zoom_factor * 5.0;

        let mut response = PerFrameResponse::default();

        let mut pitch_pan_zoom_delta = 0.0;
        if self.pitch_zoom_down {
            pitch_pan_zoom_delta += per_frame_data.look_input_y
                * (1.0 / 200.0)
                * user_settings.hotkey_pitch_zoom_factor
                * if user_settings.reverse_hotkey_pitch_zoom { -1.0 } else { 1.0 };
            response.override_look_input_y = Some(per_frame_data.look_input_y * user_settings.hotkey_pitch_movement_factor);
            response.override_look_input_y_normalized = Some(per_frame_data.look_input_y_normalized * user_settings.hotkey_pitch_movement_factor);
            self.should_capture = true;
        }
        if self.pan_zoom_down {
            pitch_pan_zoom_delta += per_frame_data.look_input_x
                * (1.0 / 200.0)
                * user_settings.hotkey_pan_zoom_factor
                * if user_settings.reverse_hotkey_pan_zoom { -1.0 } else { 1.0 };
            response.override_look_input_x = Some(per_frame_data.look_input_x * user_settings.hotkey_pan_movement_factor);
            response.override_look_input_x_normalized = Some(per_frame_data.look_input_x_normalized * user_settings.hotkey_pan_movement_factor);
            self.should_capture = true;
        }

        if self.controller_pitch_zoom_down {
            pitch_pan_zoom_delta += per_frame_data.look_input_y
                * (1.0 / 2.0)
                * user_settings.controller_pitch_zoom_factor
                * if user_settings.reverse_controller_pitch_zoom { -1.0 } else { 1.0 };
            response.override_look_input_y = Some(per_frame_data.look_input_y * user_settings.controller_pitch_movement_factor);
            response.override_look_input_y_normalized = Some(per_frame_data.look_input_y_normalized * user_settings.controller_pitch_movement_factor);
            self.should_capture = true;
        }
        if self.controller_pan_zoom_down {
            pitch_pan_zoom_delta += per_frame_data.look_input_x
                * (1.0 / 2.0)
                * user_settings.controller_pan_zoom_factor
                * if user_settings.reverse_controller_pan_zoom { -1.0 } else { 1.0 };
            response.override_look_input_x = Some(per_frame_data.look_input_x * user_settings.controller_pan_movement_factor);
            response.override_look_input_x_normalized = Some(per_frame_data.look_input_x_normalized * user_settings.controller_pan_movement_factor);
            self.should_capture = true;
        }

        let scroll_sign = if user_settings.reversed_scroll {
            -1
        } else {
            1
        };
        let d_pad_v_sign = if user_settings.reverse_v_d_pad_zoom {
            -1.0
        } else {
            1.0
        };
        let d_pad_h_sign = if user_settings.reverse_h_d_pad_zoom {
            -1.0
        } else {
            1.0
        };

        let d_pad_v_delta = if user_settings.discrete_v_d_pad_zoom {
            d_pad_vertical_delta_sum as f32
        } else {
            d_pad_vertical_held_sign as f32 * self.last_frame_interval * 5.0
        } * user_settings.v_d_pad_zoom_factor * d_pad_v_sign;

        let d_pad_h_delta = if user_settings.discrete_h_d_pad_zoom {
            d_pad_horizontal_delta_sum as f32
        } else {
            d_pad_horizontal_held_sign as f32 * self.last_frame_interval * 5.0
        } * user_settings.h_d_pad_zoom_factor * d_pad_h_sign;

        self.zoom_delta = (
            (scroll_sign * wheel_delta_sum + zoom_delta_sum) as f32 + d_pad_v_delta + d_pad_h_delta + keyboard_delta + pitch_pan_zoom_delta
        ) * user_settings.zoom_rate;

        self.next_response = Some(response);
    }

    pub fn zoom_delta(&self) -> f32 {
        self.zoom_delta
    }

    pub fn reset_requested(&self) -> bool {
        self.reset_requested
    }

    pub fn last_frame_interval(&self) -> f32 {
        self.last_frame_interval
    }

    pub fn capture_frame_input(&mut self) {
        self.capture_this_frame = true;
    }

    pub fn take_response(&mut self) -> PerFrameResponse {
        let c = self.should_capture && self.capture_this_frame;
        self.next_response.take().filter(move |_| c).unwrap_or_default()
    }
}

impl Drop for InputManager {
    fn drop(&mut self) {
        unsafe {
            UnhookWindowsHookEx(self.mouse_hook);
        }
    }
}

static INTERNAL_MESSAGE_SENDER: OnceLock<Sender<InternalMessages>> = OnceLock::new();

unsafe extern "system" fn mouse_callback(n_code: std::ffi::c_int, w_param: WPARAM, l_param: LPARAM) -> LRESULT {
    if n_code < 0 {
        return CallNextHookEx(std::ptr::null_mut(), n_code, w_param, l_param);
    }

    if w_param == WM_MOUSEWHEEL as usize {
        let mouse_hook_struct_ex = l_param as *const MOUSEHOOKSTRUCTEX;
        let wheel_delta = unsafe { HIWORD((*mouse_hook_struct_ex).mouseData) } as i16 / WHEEL_DELTA;

        if let Some(internal_message_sender) = INTERNAL_MESSAGE_SENDER.get() {
            let _ = internal_message_sender.send(InternalMessages::MouseWheelDelta(wheel_delta));
        }
    }

    return CallNextHookEx(std::ptr::null_mut(), n_code, w_param, l_param);
}

#[derive(Copy, Clone, Default)]
pub struct PerFrameData {
    pub look_input_y: f32,
    pub look_input_y_normalized: f32,
    pub look_input_x: f32,
    pub look_input_x_normalized: f32,
}

#[derive(Copy, Clone, Default)]
pub struct PerFrameResponse {
    pub override_look_input_x: Option<f32>,
    pub override_look_input_x_normalized: Option<f32>,
    pub override_look_input_y: Option<f32>,
    pub override_look_input_y_normalized: Option<f32>,
}

#[repr(C)]
pub struct MainPlayerInputHandler {
    inner: UnsafeCell<PlayerInputHandler>,
    per_frame: Mutex<Option<Box<dyn Fn(PerFrameData) -> Result<PerFrameResponse, ()>>>>
}

impl MainPlayerInputHandler {
    pub fn register(loaded_addresses: &LoadedAddresses) -> Box<Self> {
        unsafe {
            while (*loaded_addresses.player_controls.0).is_null() {
                std::thread::sleep(Duration::from_millis(10));
            }
        }

        let inner = UnsafeCell::new(PlayerInputHandler::new(
            BSInputEventUser::new(
                addr_of!(MAIN_PLAYER_INPUT_HANDLER_VTABLE) as *const _,
                true,
            ),
            unsafe { addr_of_mut!((**loaded_addresses.player_controls.0).data) },
            false,
        ));

        let result = Box::new(Self {
            inner,
            per_frame: Mutex::new(None),
        });

        unsafe {
            (loaded_addresses.player_controls_register)(*loaded_addresses.player_controls.0, result.inner.get(), false);
        }

        result
    }

    pub fn set_per_frame(&self, per_frame: impl Fn(PerFrameData) -> Result<PerFrameResponse, ()> + Sync + Send + 'static) {
        if let Ok(mut lock) = self.per_frame.lock() {
            *lock = Some(Box::new(per_frame));
        } else {
            error!("Failed to set per frame callback");
        }
    }
}

static MAIN_PLAYER_INPUT_HANDLER_VTABLE: PlayerInputHandlerVTable = PlayerInputHandlerVTable::new(
    MainPlayerInputHandler::destructor,
    MainPlayerInputHandler::should_handle_event,
    MainPlayerInputHandler::handle_event_kinect,
    MainPlayerInputHandler::handle_event_device_connect,
    MainPlayerInputHandler::handle_event_thumb_stick,
    MainPlayerInputHandler::handle_event_cursor_move,
    MainPlayerInputHandler::handle_event_mouse_move,
    MainPlayerInputHandler::handle_event_character,
    MainPlayerInputHandler::handle_event_button,
    MainPlayerInputHandler::per_frame_update,
);

impl MainPlayerInputHandler {
    pub unsafe extern "C" fn destructor(_this: *mut PlayerInputHandler) {}
    pub unsafe extern "C" fn should_handle_event(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) -> bool {
        // info!("should_handle_event");
        false
    }
    pub unsafe extern "C" fn handle_event_kinect(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_kinect");
    }
    pub unsafe extern "C" fn handle_event_device_connect(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_device_connect")
    }
    pub unsafe extern "C" fn handle_event_thumb_stick(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_thumb_stick");
    }
    pub unsafe extern "C" fn handle_event_cursor_move(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_cursor_move");
    }
    pub unsafe extern "C" fn handle_event_mouse_move(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_mouse_move");
    }
    pub unsafe extern "C" fn handle_event_character(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_character");
    }
    pub unsafe extern "C" fn handle_event_button(_this: *mut PlayerInputHandler, _input_event: *const std::ffi::c_void) {
        // info!("handle_event_button");
    }
    pub unsafe extern "C" fn per_frame_update(this: *mut PlayerInputHandler) {
        /*// info!("per_frame_update");
        let data = (*this).data;
        if !data.is_null() {
            (*data).look_input_vec[1] = 0.0;
            (*data).look_input_vec_normalized[1] = 0.0;
            /*info!("move_input_vec = {:?}", (*data).move_input_vec);
            info!("look_input_vec = {:?}", (*data).look_input_vec);
            info!("look_input_vec_normalized = {:?}", (*data).look_input_vec_normalized);
            info!("prev_move_vec = {:?}", (*data).prev_move_vec);
            info!("prev_look_vec = {:?}", (*data).prev_look_vec);
            info!("auto_move = {:?}", (*data).auto_move);
            info!("running = {:?}", (*data).running);
            info!("toggle_pov = {:?}", (*data).toggle_pov);
            info!("vanity_mode_enabled = {:?}", (*data).vanity_mode_enabled);
            info!("check_held_states = {:?}", (*data).check_held_states);
            info!("setup_held_states_for_release = {:?}", (*data).setup_held_states_for_release);*/
        }*/

        let this = this as *mut MainPlayerInputHandler;
        let per_frame= (*this).per_frame.lock();
        if let Ok(mut per_frame) = per_frame {
            if let Some(f) = &mut *per_frame {
                let data = (*this).inner.get();

                let per_frame_data = PerFrameData {
                    look_input_y: (*(*data).data).look_input_vec[1],
                    look_input_y_normalized: (*(*data).data).look_input_vec_normalized[1],
                    look_input_x: (*(*data).data).look_input_vec[0],
                    look_input_x_normalized: (*(*data).data).look_input_vec_normalized[0],
                };

                match f(per_frame_data) {
                    Ok(response) => {
                        if let Some(look_input_y) = response.override_look_input_y {
                            (*(*data).data).look_input_vec[1] = look_input_y;
                        }
                        if let Some(look_input_y_normalized) = response.override_look_input_y_normalized {
                            (*(*data).data).look_input_vec_normalized[1] = look_input_y_normalized;
                        }

                    }
                    Err(_) => {
                        *per_frame = None;
                    }
                }
            }
        }
    }
}