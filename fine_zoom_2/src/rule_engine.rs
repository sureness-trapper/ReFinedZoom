use ahash::{AHashMap, AHashSet};
use smallvec::SmallVec;
use tracing::{info, warn};
use fz_2_common::config::ConfigSet;
use fz_2_common::settings::Settings;
use crate::mod_files::{ModLookup, ModPrefix};

#[derive(Debug)]
pub struct RuleEngine {
    /// Sorted in load order
    loaded_configs: Vec<LoadedConfig>,
    mod_prefix_to_config: AHashMap<ModPrefix, usize>
}

#[derive(Debug)]
struct LoadedConfig {
    // For not inline the parent rules to the start of `rules`
    // inherit_from: Vec<usize>,
    rules: Vec<LoadedRule>
}

#[derive(Clone, Debug)]
struct LoadedRule {
    required_form_ids: SmallVec<[u32; 4]>,
    excluded_form_ids: SmallVec<[u32; 4]>,
    disabled: Option<bool>,
    static_model: Option<bool>,
    base_zoom_multiplier: Option<f32>,
    min_zoom_factor: Option<f32>,
    max_zoom_factor: Option<f32>,
}

impl LoadedRule {
    pub fn check(&self, input_form_set: &AHashSet<u32>) -> bool {
        self.required_form_ids.iter().all(|id| input_form_set.contains(id))
            && self.excluded_form_ids.iter().all(|id| !input_form_set.contains(id))
    }
}

pub struct MergedRule {
    pub base_zoom_multiplier: Option<f32>,
    pub min_zoom_factor: f32,
    pub max_zoom_factor: f32,
    pub static_model: bool,
}

impl MergedRule {
    fn base() -> MergedRule {
        MergedRule {
            base_zoom_multiplier: None,
            min_zoom_factor: 1.0,
            max_zoom_factor: 1.0,
            static_model: true,
        }
    }

    fn apply_rule(&mut self, next: &LoadedRule) {
        self.base_zoom_multiplier = next.base_zoom_multiplier.or(self.base_zoom_multiplier);
        self.min_zoom_factor = next.min_zoom_factor.unwrap_or(self.min_zoom_factor);
        self.max_zoom_factor = next.max_zoom_factor.unwrap_or(self.max_zoom_factor);
        self.static_model = next.static_model.unwrap_or(self.static_model);
    }

    fn has_effect(&self) -> bool {
        self.base_zoom_multiplier.is_some_and(|m| m > 1.0)
            || self.min_zoom_factor < 1.0
            || self.max_zoom_factor > 1.0
    }
}

#[derive(Debug)]
pub struct InputVector {
    pub form_ids: Vec<u32>
}

impl RuleEngine {
    pub fn new(mod_lookup: &ModLookup, config_set: &ConfigSet) -> Self {

        let mut loaded_configs = Vec::<LoadedConfig>::new();
        let mut loaded_config_index_lookup = AHashMap::<_, usize>::new();
        let mut mod_prefix_to_config = AHashMap::new();

        let mut missed_configs = config_set.config_files.keys().collect::<AHashSet<_>>();

        for mod_data in &mod_lookup.loaded_mods {
            let filename = &mod_data.filename;
            let Some(config) = config_set.config_files.get(filename) else {
                continue;
            };
            missed_configs.remove(filename);

            let inherit_from = config.inherit_from.iter()
                .filter_map(|parent| {
                    let i = loaded_config_index_lookup.get(parent).copied();
                    if i.is_none() {
                        warn!("The config file [{filename}.toml] inherits from [{parent}.toml] but \
                        either [{parent}.toml] does not not exist, or the mod `{parent}` is loaded after {filename}, \
                        so it will not inherit from it.");
                    }
                    i
                })
                .collect::<Vec<_>>();

            let mut rules = Vec::new();
            for parent in inherit_from {
                rules.extend_from_slice(&loaded_configs[parent].rules[..]);
            }

            for rule in &config.rule_set {
                let required_form_ids = rule.required_form_ids.get_ref()
                    .iter().copied()
                    .map(|i| mod_data.prefix.map(i))
                    .collect();

                let excluded_form_ids = rule.excluded_form_ids
                    .iter().flatten().copied()
                    .map(|i| mod_data.prefix.map(i))
                    .collect();

                rules.push(LoadedRule {
                    required_form_ids,
                    excluded_form_ids,
                    disabled: rule.disabled,
                    static_model: rule.static_model,
                    base_zoom_multiplier: rule.base_zoom_multiplier.map(|v| v.get()),
                    min_zoom_factor: rule.min_zoom_factor.map(|v| v.get()),
                    max_zoom_factor: rule.max_zoom_factor.map(|v| v.get()),
                })
            }

            mod_prefix_to_config.insert(mod_data.prefix, loaded_configs.len());
            loaded_config_index_lookup.insert(filename, loaded_configs.len());
            loaded_configs.push(LoadedConfig {
                // inherit_from,
                rules,
            });
        }

        for filename in missed_configs {
            warn!("The config file [{filename}.toml] is being ignored since there is no loaded mod of the corresponding name.\
            Remember that the config filename must include the extension of your mod, like: [Fallout4.esm.toml] and is case sensitive.");
        }

        Self {
            loaded_configs,
            mod_prefix_to_config,
        }
    }

    /// Runs the input vector through the rule engine, and if there is at least one
    /// rule for the input, and final merged rule is not disabled then return it, else
    /// return None.
    pub fn process_input_vector(&self, input_vector: &InputVector, settings: &Settings) -> Option<MergedRule> {
        if settings.log_rule_engine_processing {
            info!("RuleEngine: Processing input vector: {input_vector:?}");
        }

        let last_config = input_vector.form_ids.iter()
            .filter_map(|i| {
                let mod_prefix = ModPrefix::extract_prefix(*i)?;
                self.mod_prefix_to_config.get(&mod_prefix).copied()
            })
            .max_by_key(|v| *v)?;

        let config = &self.loaded_configs[last_config];

        let input_form_set = input_vector.form_ids.iter().copied().collect::<AHashSet<_>>();
        let mut merged_rule = MergedRule::base();
        let mut disabled = false;
        let mut passed = 0;

        for rule in &config.rules {
            if settings.log_rule_engine_processing {
                info!("RuleEngine: Checking rule: {rule:#?}");
            }
            if rule.check(&input_form_set) {
                if settings.log_rule_engine_processing {
                    info!("Rule passed");
                }
                passed += 1;
                merged_rule.apply_rule(rule);
                disabled = rule.disabled.unwrap_or(disabled);
            } else {
                if settings.log_rule_engine_processing {
                    info!("Rule failed");
                }
            }
        }

        (passed > 0 && !disabled && merged_rule.has_effect()).then(|| merged_rule)
    }
}