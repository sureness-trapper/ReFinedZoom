use std::num::NonZeroUsize;
use std::sync::mpsc::{channel, Receiver, Sender, sync_channel, SyncSender};
use std::sync::{Arc, Mutex};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

use anyhow::Context;
use lru::LruCache;
use tracing::{error, info};
use winapi::um::processthreadsapi::GetCurrentThreadId;

use f4se_sys::ffi::control_map::InputContextId;
use f4se_sys::plugin_api::CreateContext;
use fz_2_common::config::ConfigSet;
use fz_2_common::message_handler::MessageHandler;
use fz_2_common::messages::{ClientMessage, ServerMessage};
use fz_2_common::settings::Settings;
use fz_2_common::user_settings::UserSettings;

use crate::addresses::{CameraData, LoadedAddresses};
use crate::input::{InputManager, MainPlayerInputHandler, PerFrameData, PerFrameResponse};
use crate::mod_files::ModLookup;
use crate::rule_engine::RuleEngine;
use crate::weapon::WeaponCache;

type DebugServer = MessageHandler<ServerMessage, ClientMessage>;

#[derive(Copy, Clone, PartialEq, Debug)]
pub enum ScopeState {
    NotScoped,
    EnteringScope { target_fov_adjust: f32 },
    Scoped,
    ScopedZooming { from_zoom: f32, to_zoom: f32, current_zoom_fraction: f32, count: usize, last_to_zoom: Option<f32>, is_reset: bool },
    ExitingScope{ from_fov_adjust: f32 },
}

pub struct SpawnContext {
    pub spawn_thread_id: u32,
}

impl SpawnContext {
    pub fn get() -> Self {
        let spawn_thread_id = unsafe { GetCurrentThreadId() };

        Self {
            spawn_thread_id,
        }
    }
}

struct MaybeWeaponCache {
    weapon_cache: Option<WeaponCache>,
}

pub struct RunContext {
    pub epoch: Instant,
    pub debug_server: Option<DebugServer>,
    pub loaded_addresses: LoadedAddresses,
    is_saving: bool,
    settings: Settings,
    user_settings: UserSettings,
    config_set: ConfigSet,
    mod_lookup: ModLookup,
    rule_engine: RuleEngine,
    input_manager: InputManager,
    /// Maps a weapon instance pointer to its associated cache data
    weapon_cache: LruCache<NonZeroUsize, MaybeWeaponCache, ahash::RandomState>,
    /// The weapon instance pointer of the current weapon at the last tick
    last_weapon: Option<NonZeroUsize>,
    new_weapon_delay: Option<Instant>,
    scope_state: ScopeState,
    channels: RunContextChannels,
    user_settings_invalidated_at: Option<Instant>,
    ref_base_model_fov: f32,
    last_model_fov_value: f32,
}

pub struct RunContextHandle {
    _thread: JoinHandle<()>,
    pub data_handler_ready_sender: Sender<()>,
    pub pre_load_game_save_sender: Sender<()>,
    pub pre_load_game_save_ack_receiver: Receiver<()>,
    pub pre_make_game_save_sender: Sender<()>,
    pub pre_make_game_save_ack_receiver: Receiver<()>,
    pub post_make_game_save_sender: Sender<()>,
    pub settings_changed_sender: Sender<()>,
    pub per_frame_sender: SyncSender<PerFrameData>,
    pub per_frame_ack_receiver: Arc<Mutex<Receiver<PerFrameResponse>>>,
}

struct RunContextChannels {
    /// The user_settings should have changed
    settings_changed_receiver: Receiver<()>,
    pre_load_game_save_receiver: Receiver<()>,
    pre_load_game_save_ack_sender: SyncSender<()>,
    pre_make_game_save_receiver: Receiver<()>,
    pre_make_game_save_ack_sender: SyncSender<()>,
    post_make_game_save_receiver: Receiver<()>,
}

impl RunContext {
    pub fn spawn(context: &CreateContext) -> anyhow::Result<RunContextHandle> {
        let spawn_context = SpawnContext::get();

        let settings = Settings::load_relative()?;
        let user_settings = UserSettings::load_relative()
            .with_context(|| "Error loading settings.ini")?;

        if settings.log_user_settings {
            info!("User Settings: {user_settings:#?}");
        }

        let debug_server = settings.debug_server_port
            .map(|port| MessageHandler::spawn_server(port, false, || {}))
            .transpose()?;

        let config_set = ConfigSet::load_relative()
            .with_context(|| "Trying to read config directory")?;

        let loaded_addresses = LoadedAddresses::load(context.address_library)
            .with_context(|| "Trying to load needed memory addresses from AddressLibrary")?;

        let (settings_changed_sender, settings_changed_receiver) = channel();
        let (data_handler_ready_sender, data_handler_ready_receiver) = channel();
        let (pre_load_game_save_sender, pre_load_game_save_receiver) = channel();
        let (pre_load_game_save_ack_sender, pre_load_game_save_ack_receiver) = sync_channel(0);
        let (pre_make_game_save_sender, pre_make_game_save_receiver) = channel();
        let (pre_make_game_save_ack_sender, pre_make_game_save_ack_receiver) = sync_channel(0);
        let (post_make_game_save_sender, post_make_game_save_receiver) = channel();

        let channels = RunContextChannels {
            settings_changed_receiver,
            pre_load_game_save_receiver,
            pre_load_game_save_ack_sender,
            pre_make_game_save_receiver,
            pre_make_game_save_ack_sender,
            post_make_game_save_receiver
        };

        let (per_frame_sender, per_frame_receiver) = sync_channel::<PerFrameData>(0);
        let (per_frame_ack_sender, per_frame_ack_receiver) = sync_channel::<PerFrameResponse>(0);
        let per_frame_ack_receiver = Arc::new(Mutex::new(per_frame_ack_receiver));

        let thread = std::thread::spawn({
            let per_frame_sender= per_frame_sender.clone();
            let per_frame_ack_receiver = per_frame_ack_receiver.clone();
            move || {
                if let Err(e) = data_handler_ready_receiver.recv() {
                    error!("Error while waiting for data_handler_ready_receiver signal: {e:?}");
                    return;
                }

                let main_input_handler = MainPlayerInputHandler::register(&loaded_addresses);

                let mut run_context = RunContext::new(settings, user_settings, channels, config_set, loaded_addresses, debug_server, spawn_context);

                main_input_handler.set_per_frame(move |per_frame_data| {
                    let s = Instant::now();

                    let Ok(per_frame_ack_receiver) = per_frame_ack_receiver.lock() else {
                        return Err(());
                    };

                    if per_frame_sender.send(per_frame_data).is_err() {
                        return Err(());
                    }
                    let Ok(response) = per_frame_ack_receiver.recv() else {
                        return Err(());
                    };

                    let e = s.elapsed();
                    if e > Duration::from_millis(10) {
                        info!("e: {:?}", e);
                    }

                    Ok(response)
                });

                while let Ok(per_frame_data) = per_frame_receiver.recv() {
                    match run_context.run(per_frame_data) {
                        Ok(response) => {
                            if per_frame_ack_sender.send(response).is_err() {
                                error!("Failed to send per frame ack");
                                break;
                            }
                        }
                        Err(e) => {
                            error!("Error while running main loop: {e:?}");
                            break;
                        }
                    }
                }
            }
        });

        Ok(RunContextHandle {
            _thread: thread,
            data_handler_ready_sender,
            pre_load_game_save_sender,
            pre_load_game_save_ack_receiver,
            pre_make_game_save_sender,
            pre_make_game_save_ack_receiver,
            per_frame_sender,
            per_frame_ack_receiver,
            settings_changed_sender,
            post_make_game_save_sender,
        })
    }

    fn new(settings: Settings, user_settings: UserSettings, channels: RunContextChannels, config_set: ConfigSet, loaded_addresses: LoadedAddresses, debug_server: Option<DebugServer>, spawn_context: SpawnContext) -> Self {
        let mod_lookup = ModLookup::new(&loaded_addresses);

        if settings.log_mod_lookup {
            info!("Mod Lookup: {mod_lookup:#?}");
        }
        if settings.log_config_set {
            info!("Config Set: {config_set:#?}");
        }

        let rule_engine = RuleEngine::new(&mod_lookup, &config_set);
        if settings.log_rule_engine {
            info!("Rule Engine: {rule_engine:#?}");
        }

        Self {
            epoch: Instant::now(),
            loaded_addresses,
            debug_server,
            config_set,
            mod_lookup,
            rule_engine,
            input_manager: InputManager::new(&spawn_context),
            weapon_cache: LruCache::with_hasher(user_settings.weapon_cache_size, ahash::RandomState::new()),
            last_weapon: None,
            new_weapon_delay: None,
            scope_state: ScopeState::NotScoped,
            settings,
            user_settings,
            channels,
            user_settings_invalidated_at: None,
            ref_base_model_fov: 0.0,
            last_model_fov_value: 0.0,
            is_saving: false,
        }
    }

    pub fn run(&mut self, per_frame_data: PerFrameData) -> anyhow::Result<PerFrameResponse> {
        if self.channels.pre_load_game_save_receiver.try_recv().is_ok() {
            // Clear the cache before loading so that we can undo all out pointer replacements
            self.weapon_cache.clear();
            let _ = self.channels.pre_load_game_save_ack_sender.send(());
            return Ok(PerFrameResponse::default());
        }
        if self.channels.pre_make_game_save_receiver.try_recv().is_ok() {
            // Reset base_model_fov
            if let Some(mut camera_data) = self.loaded_addresses.get_camera_data() {
                camera_data.set_model_base_fov(self.ref_base_model_fov);
            }
            self.is_saving = true;
            let _ = self.channels.pre_make_game_save_ack_sender.send(());
            return Ok(PerFrameResponse::default());
        }
        if self.channels.post_make_game_save_receiver.try_recv().is_ok() {
            self.is_saving = false;
        }
        if self.is_saving {
            return Ok(PerFrameResponse::default());
        }

        let setting_changed = self.channels.settings_changed_receiver.try_iter().count() > 0;
        if setting_changed {
            self.user_settings_invalidated_at = Some(Instant::now());
        } else if let Some(user_settings_invalidated_at) = &self.user_settings_invalidated_at {
            let since = user_settings_invalidated_at.elapsed();
            if since > Duration::from_millis(100) {
                // Wait 100ms before we try and load the new config from disk to ensure that
                // MCM has enough time to change things
                match UserSettings::check_load_relative(&self.user_settings) {
                    Ok(Some(new)) => {
                        if new.weapon_cache_size != self.weapon_cache.cap() {
                            self.weapon_cache.resize(new.weapon_cache_size);
                        }
                        if self.settings.log_user_settings {
                            info!("Updated User Settings: {new:#?}");
                        }
                        self.user_settings = new;
                        self.user_settings_invalidated_at = None;
                    }
                    Ok(None) => {
                        if since > Duration::from_millis(1000) {
                            // if after 1s the file still hasn't changed then
                            // must have been a sync issue
                            self.user_settings_invalidated_at = None;
                        }
                    }
                    Err(e) => {
                        if since > Duration::from_millis(1000) {
                            // if after 1s the file still isn't valid,
                            // then report error and give up checking
                            self.user_settings_invalidated_at = None;
                            error!("Failed to reload `FineZoom2.ini` or `settings.ini`: {e:?}")
                        }
                    }
                }
            }
        }

        self.input_manager.update(&self.user_settings, self.scope_state, per_frame_data);

        let camera_data = self.loaded_addresses.get_camera_data();
        let control_map_data = self.loaded_addresses.get_control_map_data();
        let Some(mut camera_data) = camera_data else {
            // We really should be able to access the camera data now,
            // but in case we can't for some reason wait a bit to let the game sort itself out.
            return Ok(PerFrameResponse::default());
        };
        let Some(control_map_data) = control_map_data else {
            // Same as above
            return Ok(PerFrameResponse::default());
        };

        if camera_data.model_base_fov != self.last_model_fov_value {
            self.last_model_fov_value = camera_data.model_base_fov;
            self.ref_base_model_fov = camera_data.model_base_fov;
        }

        let weapon_data = self.loaded_addresses.get_weapon_data();
        let weapon_instance_ptr = weapon_data.as_ref().map(|d| d.instance_ptr);

        if weapon_instance_ptr != self.last_weapon {
            if let Some(last_weapon) = self.last_weapon {
                if let Some(last_weapon_cache) = self.weapon_cache.get_mut(&last_weapon) {
                    if let Some(last_weapon_cache) = &mut last_weapon_cache.weapon_cache {
                        last_weapon_cache.update_scope_state(ScopeState::NotScoped);
                    }
                }
            }
            match UserSettings::check_load_relative(&self.user_settings) {
                Ok(Some(new)) => {
                    if new.weapon_cache_size != self.weapon_cache.cap() {
                        self.weapon_cache.resize(new.weapon_cache_size);
                    }
                    if self.settings.log_user_settings {
                        info!("Updated User Settings: {new:#?}");
                    }
                    self.user_settings = new;
                }
                Ok(None) => {}
                Err(e) => {
                    error!("Failed to reload `FineZoom2.ini` or `settings.ini`: {e:?}")
                }
            }

            if self.user_settings.hot_reload_config {
                match ConfigSet::check_load_relative(&self.config_set) {
                    Ok(Some(config_set)) => {
                        if self.settings.log_config_set {
                            info!("Updated Config Set: {config_set:#?}");
                        }

                        let rule_engine = RuleEngine::new(&self.mod_lookup, &config_set);
                        if self.settings.log_rule_engine {
                            info!("Updated Rule Engine: {rule_engine:#?}");
                        }

                        self.config_set = config_set;
                        self.rule_engine = rule_engine;
                        self.weapon_cache.clear();
                    }
                    Ok(None) => {}
                    Err(e) => {
                        error!("Error when trying to check for new config: {e:?}");
                    }
                }
            }
            self.last_weapon = weapon_instance_ptr;
        }

        if let Some(weapon_data) = weapon_data {
            let weapon_cache = self.weapon_cache.get_mut(&weapon_data.instance_ptr);

            let weapon_cache = match weapon_cache {
                None => {
                    let now = Instant::now();
                    if let Some(new_weapon_delay) = &self.new_weapon_delay {
                        if &now >= new_weapon_delay {
                            self.new_weapon_delay = None;
                            Some(self.weapon_cache.get_or_insert_mut(weapon_data.instance_ptr, || {
                                let merged_rule = self.rule_engine.process_input_vector(&weapon_data.input_vector, &self.settings);
                                let weapon_cache = merged_rule.map(|merged_rule| WeaponCache::new(merged_rule, &weapon_data)).flatten();
                                MaybeWeaponCache { weapon_cache }
                            }))
                        } else {
                            None
                        }
                    } else {
                        // When first registering a weapon if the that happens when the game is first constructing the
                        // weapon then swapping out the zoom data can cause it crash, so just wait for a bit to let
                        // it do its thing. A once off 250ms shouldn't be noticeable, the equip animation might entirely
                        // cover it up, but should be more than long enough for the game to finish its work.
                        self.new_weapon_delay = Some(now + Duration::from_millis(250));

                        None
                    }
                }
                weapon_cache => weapon_cache,
            };

            let top_context = control_map_data.context_priority_stack.last().copied().flatten();
            let valid_context = matches!(top_context, Some(InputContextId::MainGameplay | InputContextId::Scope));

            if valid_context {
                // Update the scope state based on the current camera
                Self::update_scope_state(&mut self.scope_state, &camera_data);

                if let Some(weapon_cache) = weapon_cache.map(|w| w.weapon_cache.as_mut()).flatten() {
                    // We have a weapon that should have variable zoom, and we have camera,
                    // so time for main logic
                    Self::process_input(&self.user_settings, &mut self.input_manager, &mut self.scope_state, weapon_cache, &camera_data);
                    weapon_cache.update_scope_state(self.scope_state);

                    if weapon_cache.has_static_model() {
                        let dt = self.input_manager.last_frame_interval();

                        let (z, fov_adjust_next) = match self.scope_state {
                            ScopeState::NotScoped => {
                                (0.0, camera_data.fov_adjust_current)
                            }
                            ScopeState::Scoped => {
                                (1.0, camera_data.fov_adjust_current)
                            }
                            ScopeState::ScopedZooming {last_to_zoom, .. } => {
                                let t = if let Some(last_to_zoom) = last_to_zoom {
                                    camera_data.calculate_fov_adjust_for_zoom(last_to_zoom)
                                } else {
                                    camera_data.fov_adjust_current
                                };

                                (1.0, t)
                            }
                            ScopeState::EnteringScope { target_fov_adjust } => {
                                if target_fov_adjust == 0.0 {
                                    (1.0, camera_data.fov_adjust_current)
                                } else {
                                    (
                                        camera_data.fov_adjust_current / target_fov_adjust,
                                        (camera_data.fov_adjust_current + dt * camera_data.fov_adjust_per_sec).clamp(target_fov_adjust, 0.0)
                                    )
                                }
                            }
                            ScopeState::ExitingScope { from_fov_adjust } => {
                                if from_fov_adjust == 0.0 {
                                    (0.0, camera_data.fov_adjust_current)
                                } else {
                                    (
                                        camera_data.fov_adjust_current / from_fov_adjust,
                                        (camera_data.fov_adjust_current + dt * camera_data.fov_adjust_per_sec).clamp(from_fov_adjust, 0.0)
                                    )
                                }
                            }
                        };
                        let z = z.clamp(0.0, 1.0);

                        let base_model_adjust = fov_adjust_next - weapon_cache.calc_base_fov_adjust(&camera_data);
                        let adjusted_base_model_fov = self.ref_base_model_fov - base_model_adjust;
                        let new_base_model_fov = self.ref_base_model_fov * (1.0 - z) + adjusted_base_model_fov * z;

                        self.last_model_fov_value = new_base_model_fov;
                        camera_data.set_model_base_fov(new_base_model_fov);
                    } else {
                        camera_data.set_model_base_fov(self.ref_base_model_fov);
                    }
                } else {
                    camera_data.set_model_base_fov(self.ref_base_model_fov);
                }
            } else {
                // We know the player shouldn't be able to zoom right now
                self.scope_state = ScopeState::NotScoped;
                camera_data.set_model_base_fov(self.ref_base_model_fov);
            }
        } else {
            // We have no weapon, so just reset the scope state.
            self.scope_state = ScopeState::NotScoped;
            camera_data.set_model_base_fov(self.ref_base_model_fov);
        }

        self.debug_sample();

        Ok(self.input_manager.take_response())
    }

    fn update_scope_state(scope_state: &mut ScopeState, camera_data: &CameraData) {
        if camera_data.fov_adjust_target != 0.0 && !matches!(scope_state, ScopeState::Scoped | ScopeState::ScopedZooming { .. }) {
            // The game is trying to zoom in with a scope, and we are not currently scoped
            if within_error(camera_data.fov_adjust_target, camera_data.fov_adjust_current) {
                // The current zoom is within error of the target, so consider us fully scoped
                *scope_state = ScopeState::Scoped;
            } else {
                // Otherwise part way through scoping
                *scope_state = ScopeState::EnteringScope { target_fov_adjust: camera_data.fov_adjust_target };
            }
        } else if camera_data.fov_adjust_target == 0.0 && *scope_state != ScopeState::NotScoped {
            // The game is trying to reset zoom, and we are not currently full unscoped
            if camera_data.fov_adjust_current == 0.0 {
                // The current zoom has reached 0, so consider us fully unscoped
                *scope_state = ScopeState::NotScoped;
            } else {
                // Otherwise part way through scoping out
                let from_fov_adjust= if let ScopeState::ExitingScope { from_fov_adjust } = scope_state {
                    *from_fov_adjust
                } else {
                    camera_data.fov_adjust_current
                };
                *scope_state = ScopeState::ExitingScope { from_fov_adjust };
            }
        } else if let ScopeState::ScopedZooming { from_zoom, to_zoom, current_zoom_fraction, count, last_to_zoom, .. } = scope_state {
            *count += 1;
            *last_to_zoom = Some(*to_zoom);
            let current_zoom = camera_data.zoom_level;
            *current_zoom_fraction = (current_zoom - *from_zoom) / (*to_zoom - *from_zoom);
            if *from_zoom < *to_zoom {
                if current_zoom > *to_zoom * (1.0 - 1.0e-3) {
                    *scope_state = ScopeState::Scoped;
                }
            } else {
                if current_zoom < *to_zoom * (1.0 + 1.0e-3) {
                    *scope_state = ScopeState::Scoped;
                }
            }
        }
    }

    fn process_input(user_settings: &UserSettings, input_manager: &mut InputManager, scope_state: &mut ScopeState, weapon_cache: &mut WeaponCache, camera_data: &CameraData) {
        if input_manager.reset_requested() {
            if *scope_state != ScopeState::NotScoped || user_settings.reset_zoom_while_not_scope {
                let from_zoom = camera_data.zoom_level;
                let to_zoom = weapon_cache.reset_zoom_level();

                let last_to_zoom = if let ScopeState::ScopedZooming { last_to_zoom, .. } = scope_state {
                    *last_to_zoom
                } else {
                    None
                };

                if matches!(scope_state, ScopeState::Scoped | ScopeState::ScopedZooming { .. }) {
                    if from_zoom != to_zoom {
                        *scope_state = ScopeState::ScopedZooming {
                            from_zoom,
                            to_zoom,
                            current_zoom_fraction: 0.0,
                            count: 0,
                            last_to_zoom,
                            is_reset: true,
                        };
                    }
                }
            }
        } else if *scope_state == ScopeState::Scoped {
            let zoom_delta = input_manager.zoom_delta();
            input_manager.capture_frame_input();

            if zoom_delta != 0.0 {
                let from_zoom = camera_data.zoom_level;
                let to_zoom = weapon_cache.adjust_zoom_level(user_settings.zoom_factor, zoom_delta);

                if from_zoom != to_zoom {
                    *scope_state = ScopeState::ScopedZooming {
                        from_zoom,
                        to_zoom,
                        current_zoom_fraction: 0.0,
                        count: 0,
                        last_to_zoom: None,
                        is_reset: false,
                    };
                }
            }
        } else if let ScopeState::ScopedZooming { from_zoom, count, to_zoom: last_to_zoom, .. } = *scope_state {
            let zoom_delta = input_manager.zoom_delta();
            input_manager.capture_frame_input();

            if zoom_delta != 0.0 {
                let current_zoom = camera_data.zoom_level;
                let to_zoom = weapon_cache.adjust_zoom_level(user_settings.zoom_factor, zoom_delta);
                let current_zoom_fraction = (current_zoom - from_zoom) / (to_zoom - from_zoom);

                if from_zoom != to_zoom {
                    *scope_state = ScopeState::ScopedZooming {
                        from_zoom,
                        to_zoom,
                        current_zoom_fraction,
                        count,
                        last_to_zoom: Some(last_to_zoom),
                        is_reset: false,
                    };
                }
            }
        }
    }
}

fn within_error(target: f32, value: f32) -> bool {
    const ERROR: f32 = 1.0e-3;
    value == target || ((value - target).abs() < ERROR * target.abs())
}

