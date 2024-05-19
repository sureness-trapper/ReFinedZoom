use std::num::NonZeroUsize;
use std::path::Path;
use std::time::SystemTime;

use anyhow::anyhow;
use ini::Ini;

#[derive(Copy, Clone, Debug)]
pub struct UserSettings {
    // General
    pub zoom_factor: f32,
    pub zoom_rate: f32,
    pub reset_zoom_while_not_scope: bool,
    pub hot_reload_config: bool,
    pub weapon_cache_size: NonZeroUsize,
    // Mouse and keyboard
    pub reversed_scroll: bool,
    pub hotkey_hold_zoom_factor: f32,
    pub reverse_hotkey_pitch_zoom: bool,
    pub reverse_hotkey_pan_zoom: bool,
    pub hotkey_pitch_zoom_factor: f32,
    pub hotkey_pan_zoom_factor: f32,
    pub hotkey_pitch_movement_factor: f32,
    pub hotkey_pan_movement_factor: f32,
    // Controller
    pub v_d_pad_zoom_factor: f32,
    pub h_d_pad_zoom_factor: f32,
    pub reverse_v_d_pad_zoom: bool,
    pub reverse_h_d_pad_zoom: bool,
    pub discrete_v_d_pad_zoom: bool,
    pub discrete_h_d_pad_zoom: bool,
    pub controller_zoom_reset_button: i32,
    pub controller_pitch_zoom_button: i32,
    pub controller_pan_zoom_button: i32,
    pub reverse_controller_pitch_zoom: bool,
    pub reverse_controller_pan_zoom: bool,
    pub controller_pitch_zoom_factor: f32,
    pub controller_pan_zoom_factor: f32,
    pub controller_pitch_movement_factor: f32,
    pub controller_pan_movement_factor: f32,
    last_modified: Option<SystemTime>,
}

impl Default for UserSettings {
    fn default() -> Self {
        Self {
            zoom_factor: 1.1,
            zoom_rate: 1.0,
            reset_zoom_while_not_scope: false,
            hot_reload_config: false,
            weapon_cache_size: NonZeroUsize::new(1024).unwrap(),
            reversed_scroll: false,
            hotkey_hold_zoom_factor: 1.0,
            reverse_hotkey_pitch_zoom: false,
            reverse_hotkey_pan_zoom: false,
            hotkey_pitch_zoom_factor: 1.0,
            hotkey_pan_zoom_factor: 1.0,
            hotkey_pitch_movement_factor: 0.0,
            hotkey_pan_movement_factor: 0.0,
            v_d_pad_zoom_factor: 1.0,
            h_d_pad_zoom_factor: 2.0,
            reverse_v_d_pad_zoom: false,
            reverse_h_d_pad_zoom: false,
            discrete_v_d_pad_zoom: false,
            discrete_h_d_pad_zoom: false,
            controller_zoom_reset_button: 0,
            controller_pitch_zoom_button: 0,
            controller_pan_zoom_button: 0,
            reverse_controller_pitch_zoom: false,
            reverse_controller_pan_zoom: false,
            controller_pitch_zoom_factor: 1.0,
            controller_pan_zoom_factor: 1.0,
            controller_pitch_movement_factor: 0.0,
            controller_pan_movement_factor: 0.0,
            last_modified: None,
        }
    }
}

impl UserSettings {
    const SETTINGS_PATH: &'static str = "Data/MCM/Settings/FineZoom2.ini";
    const FALLBACK_SETTINGS_PATH: &'static str = "Data/MCM/Config/FineZoom2/settings.ini";

    pub fn load_relative() -> anyhow::Result<Self> {
        Self::load_inner(Self::SETTINGS_PATH)
            .or_else(|_| Self::load_inner(Self::FALLBACK_SETTINGS_PATH))
    }

    pub fn check_load_relative(previous: &Self) -> anyhow::Result<Option<Self>> {
        let reload = if let Some(last_modified) = &previous.last_modified {
            if let Some(new_modified) = Self::get_modified_data(Self::SETTINGS_PATH) {
                &new_modified > last_modified
            } else {
                true
            }
        } else {
            true
        };

        reload.then(||
            Self::load_inner(Self::SETTINGS_PATH)
                .or_else(|_| Self::load_inner(Self::FALLBACK_SETTINGS_PATH))
        ).transpose()
    }

    fn get_modified_data<P: AsRef<Path>>(path: P) -> Option<SystemTime> {
        let file = std::fs::OpenOptions::new()
            .read(true)
            .write(false)
            .create(false)
            .open(path).ok()?;

        file.metadata().ok().and_then(|m| m.modified().ok())
    }

    fn load_inner<P: AsRef<Path>>(path: P) -> anyhow::Result<Self> {
        let path = path.as_ref();
        let ini = Ini::load_from_file(path)?;

        let mut result = Self::default();

        if let Some(general) = ini.section(Some("General")) {
            if let Some(zoom_factor) = general.get("fZoomFactor") {
                result.zoom_factor = zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fZoomFactor must be a valid float"))?;
            }
            if let Some(zoom_rate) = general.get("fZoomRate") {
                result.zoom_rate = zoom_rate
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fZoomRate must be a valid float"))?;
            }
            if let Some(reset_zoom_while_not_scope) = general.get("bResetZoomWhileNotScope") {
                result.reset_zoom_while_not_scope = reset_zoom_while_not_scope
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bResetZoomWhileNotScope must be a valid bool"))?
                    != 0;
            }
            if let Some(hot_reload_config) = general.get("bHotReloadConfig") {
                result.hot_reload_config = hot_reload_config
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bHotReloadConfig must be a valid bool"))?
                    != 0;
            }
            if let Some(weapon_cache_size) = general.get("iWeaponCacheSize") {
                result.weapon_cache_size = NonZeroUsize::new(weapon_cache_size
                    .parse::<usize>()
                    .map_err(|_| anyhow!("iWeaponCacheSize must be a valid usize"))?
                    .clamp(1, 4096)).unwrap();
            }
        }

        if let Some(controls_mouse) = ini.section(Some("Controls - Mouse")) {
            if let Some(reversed_scroll) = controls_mouse.get("bReversedScroll") {
                result.reversed_scroll = reversed_scroll
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReversedScroll must be a valid bool"))?
                    != 0;
            }
            if let Some(hotkey_hold_zoom_factor) = controls_mouse.get("fHotkeyHoldZoomFactor") {
                result.hotkey_hold_zoom_factor = hotkey_hold_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fHotkeyHoldZoomFactor must be a valid float"))?;
            }
            if let Some(reverse_hotkey_pitch_zoom) = controls_mouse.get("bReversedPitchZoom") {
                result.reverse_hotkey_pitch_zoom = reverse_hotkey_pitch_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReversedPitchZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(reverse_hotkey_pan_zoom) = controls_mouse.get("bReversedPanZoom") {
                result.reverse_hotkey_pan_zoom = reverse_hotkey_pan_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReversedPanZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(hotkey_pitch_zoom_factor) = controls_mouse.get("fPitchZoomFactor") {
                result.hotkey_pitch_zoom_factor = hotkey_pitch_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPitchZoomFactor must be a valid float"))?;
            }
            if let Some(hotkey_pan_zoom_factor) = controls_mouse.get("fPanZoomFactor") {
                result.hotkey_pan_zoom_factor = hotkey_pan_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPanZoomFactor must be a valid float"))?;
            }
            if let Some(hotkey_pitch_movement_factor) = controls_mouse.get("fPitchMovementFactor") {
                result.hotkey_pitch_movement_factor = hotkey_pitch_movement_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPitchMovementFactor must be a valid float"))?;
            }
            if let Some(hotkey_pan_movement_factor) = controls_mouse.get("fPanMovementFactor") {
                result.hotkey_pan_movement_factor = hotkey_pan_movement_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPanMovementFactor must be a valid float"))?;
            }
        }

        if let Some(controls_controller) = ini.section(Some("Controls - Controller")) {
            if let Some(v_d_pad_zoom_factor) = controls_controller.get("fVDPadZoomFactor") {
                result.v_d_pad_zoom_factor = v_d_pad_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fVDPadZoomFactor must be a valid float"))?;
            }
            if let Some(h_d_pad_zoom_factor) = controls_controller.get("fHDPadZoomFactor") {
                result.h_d_pad_zoom_factor = h_d_pad_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fHDPadZoomFactor must be a valid float"))?;
            }
            if let Some(reverse_v_d_pad_zoom) = controls_controller.get("bReverseVDPadZoom") {
                result.reverse_v_d_pad_zoom = reverse_v_d_pad_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReverseVDPadZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(reverse_h_d_pad_zoom) = controls_controller.get("bReverseHDPadZoom") {
                result.reverse_h_d_pad_zoom = reverse_h_d_pad_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReverseHDPadZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(discrete_v_d_pad_zoom) = controls_controller.get("bDiscreteVDPadZoom") {
                result.discrete_v_d_pad_zoom = discrete_v_d_pad_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bDiscreteVDPadZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(discrete_h_d_pad_zoom) = controls_controller.get("bDiscreteHDPadZoom") {
                result.discrete_h_d_pad_zoom = discrete_h_d_pad_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bDiscreteHDPadZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(controller_zoom_reset_button) = controls_controller.get("iControllerZoomResetButton") {
                result.controller_zoom_reset_button = controller_zoom_reset_button
                    .parse::<i32>()
                    .map_err(|_| anyhow!("iControllerZoomResetButton must be a valid int"))?
                    .clamp(0, 15);
            }
            if let Some(controller_pitch_zoom_button) = controls_controller.get("iControllerPitchZoomButton") {
                result.controller_pitch_zoom_button = controller_pitch_zoom_button
                    .parse::<i32>()
                    .map_err(|_| anyhow!("iControllerPitchZoomButton must be a valid int"))?
                    .clamp(0, 15);
            }
            if let Some(controller_pan_zoom_button) = controls_controller.get("iControllerPanZoomButton") {
                result.controller_pan_zoom_button = controller_pan_zoom_button
                    .parse::<i32>()
                    .map_err(|_| anyhow!("iControllerPanZoomButton must be a valid int"))?
                    .clamp(0, 15);
            }
            if let Some(reverse_controller_pitch_zoom) = controls_controller.get("bReversedPitchZoom") {
                result.reverse_controller_pitch_zoom = reverse_controller_pitch_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReversedPitchZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(reverse_controller_pan_zoom) = controls_controller.get("bReversedPanZoom") {
                result.reverse_controller_pan_zoom = reverse_controller_pan_zoom
                    .parse::<i32>()
                    .map_err(|_| anyhow!("bReversedPanZoom must be a valid bool"))?
                    != 0;
            }
            if let Some(controller_pitch_zoom_factor) = controls_controller.get("fPitchZoomFactor") {
                result.controller_pitch_zoom_factor = controller_pitch_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPitchZoomFactor must be a valid float"))?;
            }
            if let Some(controller_pan_zoom_factor) = controls_controller.get("fPanZoomFactor") {
                result.controller_pan_zoom_factor = controller_pan_zoom_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPanZoomFactor must be a valid float"))?;
            }
            if let Some(controller_pitch_movement_factor) = controls_controller.get("fPitchMovementFactor") {
                result.controller_pitch_movement_factor = controller_pitch_movement_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPitchMovementFactor must be a valid float"))?;
            }
            if let Some(controller_pan_movement_factor) = controls_controller.get("fPanMovementFactor") {
                result.controller_pan_movement_factor = controller_pan_movement_factor
                    .parse::<f32>()
                    .map_err(|_| anyhow!("fPanMovementFactor must be a valid float"))?;
            }
        }

        result.last_modified = Self::get_modified_data(path);

        Ok(result)
    }
}