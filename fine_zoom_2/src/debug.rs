use std::ffi::CStr;

use fz_2_common::messages::{ClientMessage, ControlMapData, ServerMessage};

use crate::run::RunContext;

impl RunContext {
    pub fn debug_sample(&self) {
        if self.debug_server.is_none() {
            return;
        }

        let timestamp = fz_2_common::messages::TimeStamp::now(&self.epoch);

        let mut set_zoom_multi = None;

        if let Some(debug_server) = &self.debug_server {
            while let Some(m) = debug_server.try_recv() {
                match m {
                    ClientMessage::SetCameraData(_) => {}
                    ClientMessage::SetZoomMultiplier(f) => {
                        set_zoom_multi = Some(f);
                    }
                }
            }
        }

        let player_camera = unsafe { *self.loaded_addresses.player_camera_ptr.0 };
        let player_character = unsafe { *self.loaded_addresses.player_character_ptr.0 };

        if player_camera.is_null() || player_character.is_null() {
            // info!("player_camera is null")
        } else {
            // let offset = unsafe {
            //     player_camera.byte_offset_from(self.base_address.0)
            // };
            // info!("cam: {:p}, offset: {:x}", player_camera, offset);

            if let Some(debug_server) = &self.debug_server {
                let camera_data = unsafe {
                    let state = (*player_camera).tes_camera.current_state;
                    let state = if state.is_null() {
                        16
                    } else {
                        (*state).id
                    };

                    let mut iron_sigh_enabled = false;
                    let mut iron_sigh_zoom_input = 0.0;

                    let iron_sight_state = (*player_camera).camera_states[4];
                    if !iron_sight_state.is_null() {
                        let iron_sight_camera = (*iron_sight_state).camera;
                        if !iron_sight_camera.is_null() {
                            iron_sigh_enabled = (*iron_sight_camera).enabled;
                            iron_sigh_zoom_input = (*iron_sight_camera).zoom_input;
                        }
                    }

                    let mut pitch = 0.0;
                    let mut rotation = [0.0; 3];
                    let p = (*player_character).actor.current_process;
                    if !p.is_null() {
                        let h = (*p).middle_high;
                        if !h.is_null() {
                            rotation = (*h).rotation;

                            let c = (*h).char_controller;
                            if !c.is_null() {
                                pitch = (*c).pitch_angle;
                            }
                        }
                    }

                    // let vtbl = *(player_character as *const _ as *const *const fn());
                    // let modify_movement_data = vtbl.offset(0x125) as *const unsafe extern "C" fn(player_character: *mut PlayerCharacter, a_delta: f32, move_delta: *mut [f32; 3], angle_delta: *mut [f32; 3]);
                    // let modify_movement_data = *modify_movement_data;
                    // let mut move_delta = [0.0; 3];
                    // let mut angle_delta =  [0.01, 0.0, 0.0];
                    // modify_movement_data(player_character, 1.0, addr_of_mut!(move_delta), addr_of_mut!(angle_delta));

                    let camera_root = (*player_camera).tes_camera.camera_root;
                    let mut world_rotate = [-0.829071402549744, -0.559142470359802, 0.000568602234125, 0.0, 0.552550911903381, -0.819452643394470, -0.152265965938568, 0.0, 0.085604310035706, -0.125925183296204, 0.988339364528656, 0.0];
                    let mut local_rotate = world_rotate;

                    let _ = microseh::try_seh(|| {
                        if !camera_root.is_null() {
                            world_rotate = (*camera_root).base.world.rotate;
                            local_rotate = (*camera_root).base.world.rotate;
                        }
                    });

                    let actor_state = (*player_character).actor.actor_state.bit_field;

                    // (*player_camera).fov_animator_adjust = 10.0;

                    fz_2_common::messages::CameraData {
                        model_base_fov: (*player_camera).model_base_fov,
                        first_person_fov_setting: *self.loaded_addresses.first_person_fov_ptr.0,
                        third_person_fov_setting: *self.loaded_addresses.third_person_fov_ptr.0,
                        current_base_fov: (*player_camera).current_base_fov,
                        fov_adjust_current: (*player_camera).fov_adjust_current,
                        fov_adjust_target: (*player_camera).fov_adjust_target,
                        fov_adjust_per_sec: (*player_camera).fov_adjust_per_sec,
                        fov_animator_adjust: (*player_camera).fov_animator_adjust,
                        actor_state,
                        bow_zoomed_in: (*player_camera).bow_zoomed_in,
                        adjust_fov: (*player_camera).adjust_fov,
                        zoom_input: (*player_camera).tes_camera.zoom_input,
                        rotation_input: (*player_camera).tes_camera.rotation_input,
                        pitch,
                        rotation,
                        world_rotate,
                        local_rotate,
                        iron_sigh_enabled,
                        iron_sigh_zoom_input,
                        state,
                    }
                };

                debug_server.lossy_send(ServerMessage::CameraDataUpdate((timestamp, camera_data)));
            }
        }

        let player_character = unsafe { *self.loaded_addresses.player_character_ptr.0 };
        if player_character.is_null() {
            // info!("player_character is null");
        } else {
            // let mut weapon_data = None;

            // Has it
            let biped = unsafe { (*player_character).first_person_biped_anim };
            if biped.is_null() {
                // info!("player_character->biped is null");
            } else {
                let instance_data = unsafe { (*biped).objects[f4se_sys::ffi::player_weapon::BipedAnim::WEAPON_GUN].parent.instance_data };
                let mod_extra = unsafe { (*biped).objects[f4se_sys::ffi::player_weapon::BipedAnim::WEAPON_GUN].mod_extra };
                let weapon_form = unsafe { (*biped).objects[f4se_sys::ffi::player_weapon::BipedAnim::WEAPON_GUN].parent.form };
                if instance_data.is_null() || weapon_form.is_null() {
                    // info!("player_character->biped->objects[..].instance_data is null");
                } else {
                    let weapon_data = instance_data.cast::<f4se_sys::ffi::player_weapon::TESObjectWEAPData>();
                    // let weapon = unsafe { weapon_data.byte_offset(-(offset_of!(TESObjectWEAP, weapon_data) as isize)).cast::<TESObjectWEAP>() };
                    let weapon = weapon_form.cast::<f4se_sys::ffi::player_weapon::TESObjectWEAP>();
                    let zoom_data = unsafe { (*weapon_data).zoom_data };
                    let ranged_data = unsafe { (*weapon_data).ranged_data };

                    let zoom_data = if zoom_data.is_null() || ranged_data.is_null() {
                        None
                    } else {
                        // if let Some(set_zoom_multi) = set_zoom_multi.take() {
                        //     let zoom_data_override = Box::new(std::cell::UnsafeCell::new(f4se_sys::ffi::player_weapon::BGSZoomData::new(
                        //         unsafe { (*zoom_data).form },
                        //         f4se_sys::ffi::player_weapon::BGSZoomDataInner::new(
                        //             set_zoom_multi,
                        //             unsafe { (*zoom_data).zoom_data.overlay },
                        //             unsafe { (*zoom_data).zoom_data.overlay },
                        //             unsafe { (*zoom_data).zoom_data.camera_offset },
                        //         ),
                        //         unsafe { (*zoom_data).image_space_modifier },
                        //     )));
                        //     let ptr = zoom_data_override.get();
                        //
                        //     let old_override = self.zoom_data_override.replace(zoom_data_override);
                        //
                        //     unsafe { (*weapon_data).zoom_data = ptr; }
                        //
                        //     drop(old_override);
                        // }

                        let form = unsafe { std::ptr::addr_of_mut!((*zoom_data).form) };
                        let form_file = unsafe { (self.loaded_addresses.tes_form_get_file_fn)(form, -1) };

                        Some(fz_2_common::messages::ZoomData {
                            ptr: zoom_data as usize,
                            form_id: unsafe { (*zoom_data).form.form_id },
                            form_flags: unsafe { (*zoom_data).form.form_flags },
                            in_game_form_flags: unsafe { (*zoom_data).form.in_game_form_flags },
                            form_type: unsafe { (*zoom_data).form.form_type },
                            source_files_ptr: unsafe { (*zoom_data).form.source_files as usize },
                            multiplier: unsafe { (*zoom_data).zoom_data.zoom_multiplier },
                            sighted_transition_seconds: unsafe { (*ranged_data).sighted_transition_seconds },
                            overlay: unsafe { (*zoom_data).zoom_data.overlay },
                            image_space_modifier_form_id: unsafe { (*zoom_data).zoom_data.image_space_modifier_form_id },
                            camera_offset: unsafe { (*zoom_data).zoom_data.camera_offset },
                            image_space_modifier: unsafe { (*zoom_data).image_space_modifier as usize },
                            mod_info: (!form_file.is_null()).then(|| {
                                let byte_copy = unsafe { (*form_file).filename };
                                let filename = CStr::from_bytes_until_nul(&byte_copy[..])
                                    .unwrap_or_else(|_| c"Invalid File Name");

                                fz_2_common::messages::ModInfo {
                                    filename: std::ffi::CString::from(filename),
                                    compile_index: unsafe { (*form_file).compile_index },
                                    small_file_compile_index: unsafe { (*form_file).small_file_compile_index },
                                }
                            }),
                        })
                    };

                    let mut attachments = Vec::new();
                    if !mod_extra.is_null() {
                        let indices = f4se_sys::ffi::player_weapon::BGSObjectInstanceExtra::get_index_data(mod_extra);
                        if !indices.is_null() {
                            let len = unsafe { (*indices).len() };
                            for i in 0..len {
                                let index = unsafe { (*indices).as_mut_ptr().offset(i as isize) };

                                attachments.push(unsafe { (*index).object_id });
                                // debug!("i: {i}");
                                // debug!("form_id: {:X}", unsafe { (*index).object_id });
                                // debug!("index: {}", unsafe { (*index).index });
                                // debug!("rank: {}", unsafe { (*index).rank });
                                // debug!("disabled: {}", unsafe { (*index).disabled });
                            }
                        }
                    }

                    let name = unsafe { (*weapon).full_name.full_name.data.data.0 };
                    let name = f4se_sys::ffi::player_weapon::BSStringPoolEntry::get_data(name);
                    let name = if name.is_null() {
                        c"No Name"
                    } else {
                        unsafe { CStr::from_ptr(name) }
                    };
                    let name = std::ffi::CString::from(name);

                    let form = unsafe { std::ptr::addr_of_mut!((*weapon).form) };
                    let form_file = unsafe { (self.loaded_addresses.tes_form_get_file_fn)(form, -1) };

                    let mut keywords = Vec::new();
                    {
                        let keywords_form = unsafe { (*weapon_data).keywords };
                        if !keywords_form.is_null() {
                            let keyword_count = unsafe { (*keywords_form).num_keywords };
                            for i in 0..keyword_count {
                                let k = unsafe { *(*keywords_form).keywords.offset(i as isize) };
                                if !k.is_null() {
                                    let editor_id = unsafe { (*k).editor_id.data.0 };
                                    let editor_id = f4se_sys::ffi::player_weapon::BSStringPoolEntry::get_data(editor_id);
                                    let editor_id = if editor_id.is_null() {
                                        c"No EditorID"
                                    } else {
                                        unsafe { CStr::from_ptr(editor_id) }
                                    };
                                    let editor_id = editor_id.to_string_lossy().into_owned();

                                    keywords.push((
                                        unsafe { (*k).form.form_id },
                                        editor_id
                                    ))
                                }
                            }
                        }
                    }

                    let weapon_data = fz_2_common::messages::WeaponData {
                        zoom_data,
                        name,
                        form_id: unsafe { (*weapon).form.form_id },
                        weapon_ptr: weapon as usize,
                        weapon_data_ptr: weapon_data as usize,
                        weapon_extra_data_ptr: mod_extra as usize,
                        attachments,
                        keywords,
                        mod_info: (!form_file.is_null()).then(|| {
                            let byte_copy = unsafe { (*form_file).filename };
                            let filename = CStr::from_bytes_until_nul(&byte_copy[..])
                                .unwrap_or_else(|_| c"Invalid File Name");

                            fz_2_common::messages::ModInfo {
                                filename: std::ffi::CString::from(filename),
                                compile_index: unsafe { (*form_file).compile_index },
                                small_file_compile_index: unsafe { (*form_file).small_file_compile_index },
                            }
                        }),
                    };

                    if let Some(debug_server) = &self.debug_server {
                        debug_server.lossy_send(ServerMessage::WeaponDataUpdate((timestamp, weapon_data)));
                    }
                }
            }

            /*let mut print_equipped = |items: *const BSTArray<EquippedItem>| {
            let size = unsafe { (*items).size };

            // info!("items size: {size}");
            if size > 0 {
                for i in 0..size {
                    // info!("Checking item [{i}]");
                    let equipped_item = unsafe { (*items).allocator.data.offset(i as isize) };
                    let instance_data = unsafe { (*equipped_item).instance_data };
                    if instance_data.is_null() {
                        // info!("null instance data")
                    } else {
                        let weapon_data = instance_data.cast::<TESObjectWEAPData>();
                        let zoom_data = unsafe { (*weapon_data).zoom_data };
                        info!("a: {:p}", zoom_data);
                        if zoom_data.is_null() {
                            // info!("zoom_data is null");
                        } else {
                            // if let Some(set_zoom_multi) = set_zoom_multi.take() {
                            //     // info!("writing fov_multiplier");
                            //     unsafe { (*zoom_data).fov_multiplier = set_zoom_multi; }
                            // }
                            //
                            // zoom_multiplier = Some(unsafe { (*zoom_data).fov_multiplier });

                            // info!("fov_multiplier: {}", unsafe { (*zoom_data).fov_multiplier });
                            // info!("is_mod_form_id: {}", unsafe { (*zoom_data).is_mod_form_id });
                            // info!("is_mod: {:p}", unsafe { (*zoom_data).is_mod });
                        }
                    }
                }
            }
        };

        // Doesn't have it
        let last_one_hand_items = unsafe { addr_of!((*player_character).last_one_hand_items) };
        // info!("Checking last_one_hand_items");
        // print_equipped(last_one_hand_items);

        // Has it, exists on the weapon mod itself, so two guns using the same scope will use the same value,
        // but it is not persisted between saves
        let current_process = unsafe { (*player_character).current_process };
        // info!("current_process: {:p}", current_process);
        if !current_process.is_null() {
            let middle_high= unsafe { (*current_process).middle_high };
            // info!("middle_high: {:p}", middle_high);
            if !middle_high.is_null() {
                let equipped_items = unsafe { addr_of!((*middle_high).equipped_items) };
                print_equipped(equipped_items);
            }
        }

        if let Some((debug_server, zoom_multiplier)) = self.debug_server.as_ref().zip(weapon_data) {
            debug_server.lossy_send(ServerMessage::ZoomMultiplierUpdate((timestamp, zoom_multiplier)));
        }*/
        }

        let control_map = unsafe { *self.loaded_addresses.control_map_ptr.0 };

        if !control_map.is_null() {
            if let Some(debug_server) = &self.debug_server {
                let context_priority_stack=  unsafe { (*control_map).context_priority_stack.as_slice() };
                if !context_priority_stack.is_null() {
                    let context_priority_stack = unsafe { (*context_priority_stack).to_vec() };

                    debug_server.lossy_send(ServerMessage::ControlMap((timestamp, ControlMapData {
                        context_priority_stack,
                    })));
                }
            }
        }

    }
}