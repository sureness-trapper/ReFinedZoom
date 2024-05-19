use f4se_sys::ffi::player_weapon::{BGSZoomData, BGSZoomDataInner, RangedData, TESForm};
use tracing::{error, info};
use std::cell::UnsafeCell;
use crate::addresses::{CameraData, WeaponData};
use crate::rule_engine::MergedRule;
use crate::run::ScopeState;

/// A type to control overriding a pointer the game owns.
/// We want to replace the pointer with one pointing to
/// out own data. Then at some point later we want to clean up
/// this allocation, but it is possible the object holding the
/// pointer has been cleaned up and so trying to swap back the
/// old pointer might fail. This uses SEH to ensure we don't
/// crash in that case.
struct PointerOverride<T> {
    new_data: Box<UnsafeCell<T>>,
    old_ptr: *mut T,
    location: *mut *mut T,
}

impl<T> PointerOverride<T> {
    /// Must make sure that `location` is valid.
    pub fn new(location: *mut *mut T, new_data: T) -> Self {
        let new_data = Box::new(UnsafeCell::new(new_data));
        let new_ptr = new_data.get();
        let old_ptr = unsafe { std::ptr::replace(location, new_ptr) };

        Self {
            new_data,
            old_ptr,
            location,
        }
    }

    pub fn get_ptr(&mut self) -> *mut T {
        self.new_data.get()
    }
}

impl<T> Drop for PointerOverride<T> {
    fn drop(&mut self) {
        let new_ptr = self.new_data.get();
        let old_ptr = self.old_ptr;
        let location = self.location;

        let _ = microseh::try_seh(|| unsafe {
            let current_ptr = *location;
            if current_ptr == new_ptr {
                *location = old_ptr;
            }
        });
    }
}

#[derive(Debug)]
struct ZoomConfig {
    base_zoom_multiplier: f32,
    min_zoom_multiplier: f32,
    max_zoom_multiplier: f32,
    static_model: bool,
}

pub struct WeaponCache {
    zoom_data_override: PointerOverride<BGSZoomData>,
    // ranged_data_override: PointerOverride<RangedData>,
    ranged_data_ptr: *mut RangedData,
    base_sighted_transition_seconds: f32,
    config: ZoomConfig,
}

impl WeaponCache {
    pub fn new(merged_rule: MergedRule, weapon_data: &WeaponData) -> Option<Self> {
        let zoom_data_ptr_location = weapon_data.zoom_data_ptr_location;
        let ranged_data_ptr_location = weapon_data.ranged_data_ptr_location;
        let ranged_data_ptr = unsafe { *ranged_data_ptr_location };

        let base_ranged_data = {
            let mut base_ranged_data = None;

            let base_ranged_data = match microseh::try_seh(|| {
                if !ranged_data_ptr.is_null() {
                    base_ranged_data = Some(unsafe { *ranged_data_ptr });
                }
            }) {
                Ok(_) => base_ranged_data,
                Err(_) => None
            };
            if base_ranged_data.is_none() {
                error!("Failed to override weapon because it has no RangedData? I though this to be impossible though.");
            }

            base_ranged_data?
        };

        let mut base_zoom_data = {
            let mut base_zoom_data = None;

            match microseh::try_seh(|| {
                let zoom_data_ptr = unsafe { *zoom_data_ptr_location };
                if !zoom_data_ptr.is_null() {
                    base_zoom_data = Some(unsafe { *zoom_data_ptr });
                }
            }) {
                Ok(_) => base_zoom_data,
                Err(_) => None
            }
        }.unwrap_or_else(|| BGSZoomData::new(
            TESForm::new(std::ptr::null_mut(), 0, 0, 0, TESForm::FORM_TYPE_ZOOM),
            BGSZoomDataInner::new(1.0, 0, 0, [0.0; 3]),
            std::ptr::null_mut()
        ));

        let raw_base_zoom_multiplier = merged_rule.base_zoom_multiplier
            .unwrap_or(base_zoom_data.zoom_data.zoom_multiplier)
            .clamp(1.0, 100.0);
        let adjusted_base_zoom_multiplier = raw_base_zoom_multiplier
            // Ensure the base zoom level is at least some amount > 1,
            // because the game won't actually change the zoom level
            // if it is 1.0, and you are scoped.
            .max(1.01);

        base_zoom_data.zoom_data.zoom_multiplier = adjusted_base_zoom_multiplier;

        let config = ZoomConfig {
            base_zoom_multiplier: adjusted_base_zoom_multiplier,
            min_zoom_multiplier: (raw_base_zoom_multiplier * merged_rule.min_zoom_factor)
                // Don't allow zooming out to 1.0 because the game won't actually change the zoom level
                // if it is 1.0, and you are scoped.
                .max(1.01),
            max_zoom_multiplier: raw_base_zoom_multiplier * merged_rule.max_zoom_factor
                // Just for sanity’s sake a factor of 100 is absurd so over that is probably an error
                .min(100.0),
            static_model: merged_rule.static_model,
        };

        let zoom_data_override = PointerOverride::new(zoom_data_ptr_location, base_zoom_data);

        let base_sighted_transition_seconds = base_ranged_data.sighted_transition_seconds;
        // let ranged_data_override = PointerOverride::new(ranged_data_ptr_location, base_ranged_data);

        info!("New zoom config: {config:#?}");
        Some(Self {
            zoom_data_override,
            // ranged_data_override,
            ranged_data_ptr,
            base_sighted_transition_seconds,
            config,
        })
    }

    pub fn update_scope_state(&mut self, scope_state: ScopeState) {
        match scope_state {
            ScopeState::ScopedZooming { .. } => {
                let sighted_duration_seconds = 0.001;
                unsafe { (*self.ranged_data_ptr).sighted_transition_seconds = sighted_duration_seconds; }
            }
            _ => {
                unsafe { (*self.ranged_data_ptr).sighted_transition_seconds = self.base_sighted_transition_seconds; }
            }
        }
    }

    pub fn calc_base_model_fov_adjust(&self, camera_data: &CameraData) -> f32 {
        let base_fov_adjust = camera_data.calculate_fov_adjust_for_zoom(self.config.base_zoom_multiplier);
        let current_fov_adjust = camera_data.fov_adjust_current;
        current_fov_adjust - base_fov_adjust
    }

    pub fn calc_base_fov_adjust(&self, camera_data: &CameraData) -> f32 {
        camera_data.calculate_fov_adjust_for_zoom(self.config.base_zoom_multiplier)
    }

    pub fn get_zoom_level(&mut self) -> f32 {
        let zoom_data = self.zoom_data_override.get_ptr();
        unsafe { (*zoom_data).zoom_data.zoom_multiplier }
    }

    pub fn reset_zoom_level(&mut self) -> f32 {
        let zoom_data = self.zoom_data_override.get_ptr();
        unsafe { (*zoom_data).zoom_data.zoom_multiplier = self.config.base_zoom_multiplier };
        self.config.base_zoom_multiplier
    }

    pub fn adjust_zoom_level(&mut self, factor: f32, amount: f32) -> f32 {
        let zoom_data = self.zoom_data_override.get_ptr();
        let current_multiplier = unsafe { (*zoom_data).zoom_data.zoom_multiplier };
        let new_multiplier = (current_multiplier * factor.powf(amount))
            .clamp(self.config.min_zoom_multiplier, self.config.max_zoom_multiplier);
        unsafe { (*zoom_data).zoom_data.zoom_multiplier = new_multiplier };
        new_multiplier
    }

    pub fn has_static_model(&self) -> bool {
        self.config.static_model
    }
}
