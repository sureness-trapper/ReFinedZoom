use std::io::Read;
use std::path::Path;
use std::time::SystemTime;

use ahash::AHashMap;
use anyhow::anyhow;
use serde::{Deserialize, Deserializer, Serialize, Serializer};
use serde::de::{Error, Unexpected};
use tracing::error;

#[derive(Clone, Serialize, Deserialize, Debug)]
#[serde(rename_all = "PascalCase")]
pub struct ConfigRule {
    #[serde(alias = "RequiredFormIDs")]
    pub required_form_ids: NonEmptyVec<u32>,
    #[serde(alias = "ExcludedFormIDs")]
    pub excluded_form_ids: Option<Vec<u32>>,
    #[serde(default)]
    pub disabled: Option<bool>,
    #[serde(default, alias = "StaticGunModel")]
    pub static_model: Option<bool>,
    #[serde(default)]
    pub base_zoom_multiplier: Option<BaseMultiplierF32>,
    #[serde(default)]
    pub min_zoom_factor: Option<MinFactorF32>,
    #[serde(default)]
    pub max_zoom_factor: Option<MaxFactorF32>,
}

#[derive(Clone, Serialize, Deserialize, Debug)]
#[serde(rename_all = "PascalCase")]
pub struct ConfigFileData {
    #[serde(default)]
    pub inherit_from: Vec<String>,
    #[serde(default, rename = "Rule")]
    pub rule_set: Vec<ConfigRule>,
}

#[derive(Debug)]
pub struct ConfigSet {
    pub config_files: AHashMap<String, ConfigFileData>,
    latest_modified: Option<SystemTime>,
}

impl ConfigSet {
    pub const RELATIVE_CONFIGS_PATH: &'static str = "Data/F4SE/Plugins/FineZoom2";

    pub fn load_relative() -> anyhow::Result<Self> {
        Self::load_inner(Self::RELATIVE_CONFIGS_PATH)
    }

    pub fn load_external() -> anyhow::Result<Self> {
        let dir = std::env::var("Fallout4Path")
            .map_err(|_| anyhow!("Define the `Fallout4Path` environment variable to point to"))?;

        let path = Path::new(&dir).join(Self::RELATIVE_CONFIGS_PATH);
        Self::load_inner(path)
    }

    pub fn check_load_relative(previous: &Self) -> anyhow::Result<Option<Self>> {
        Self::check_load_inner(previous, Self::RELATIVE_CONFIGS_PATH)
    }

    fn check_load_inner<P: AsRef<Path>>(previous: &Self, dir_path: P) -> anyhow::Result<Option<Self>> {
        let Some(previous_latest_modified) = &previous.latest_modified else {
            return Self::load_inner(dir_path).map(|v| Some(v));
        };

        let dir_path = dir_path.as_ref();

        for f in dir_path.read_dir()? {
            let f = f?;
            let filepath = f.path();
            let Some(extension) = filepath.extension() else {
                continue;
            };
            if extension.to_str() != Some("toml") {
                continue;
            }

            let file = std::fs::OpenOptions::new()
                .read(true)
                .write(false)
                .create(false)
                .open(f.path());

            let Ok(f) = file else {
                error!("Failed to open config file: {filepath:?}");
                continue;
            };

            if let Some(modified_date) = f.metadata().ok().and_then(|m| m.modified().ok()) {
                if &modified_date > previous_latest_modified {
                    return Self::load_inner(dir_path).map(|v| Some(v));
                }
            }
        }

        Ok(None)
    }

    fn load_inner<P: AsRef<Path>>(dir_path: P) -> anyhow::Result<Self> {
        let dir_path = dir_path.as_ref();

        let mut latest_modified = None;

        let mut config_files = AHashMap::new();
        for f in dir_path.read_dir()? {
            let f = f?;
            let filepath = f.path();
            let Some(extension) = filepath.extension() else {
                continue;
            };
            if extension.to_str() != Some("toml") {
                continue;
            }
            let Some(file_stem) = filepath.file_stem() else {
                continue;
            };

            let Some(file_stem) = file_stem.to_str() else {
                error!("Unable to use config file with non valid utf8 name: {:?}, skipping", file_stem.to_string_lossy());
                continue;
            };

            let file = std::fs::OpenOptions::new()
                .read(true)
                .write(false)
                .create(false)
                .open(f.path());

            let Ok(mut f) = file else {
                error!("Failed to open config file: {filepath:?}");
                continue;
            };

            if let Some(modified_date) = f.metadata().ok().and_then(|m| m.modified().ok()) {
                if let Some(latest_modified) = &mut latest_modified {
                    if &modified_date > latest_modified {
                        *latest_modified = modified_date;
                    }
                } else {
                    latest_modified = Some(modified_date);
                }
            }

            let mut str = String::new();
            if f.read_to_string(&mut str).is_err() {
                error!("Failed to read config file: {filepath:?}");
            }

            let data = match toml::from_str::<ConfigFileData>(&str) {
                Ok(data) => data,
                Err(e) => {
                    error!("Failed to parse config file: {filepath:?}\n{e}");
                    continue;
                }
            };

            config_files.insert(file_stem.to_string(), data);
        }

        Ok(Self {
            config_files,
            latest_modified,
        })
    }

    pub fn write_relative(&self) -> anyhow::Result<()> {
        self.write_inner(Self::RELATIVE_CONFIGS_PATH)
    }

    pub fn write_external(&self) -> anyhow::Result<()> {
        let dir = std::env::var("Fallout4Path")
            .map_err(|_| anyhow!("Define the `Fallout4Path` environment variable to point to"))?;

        let path = Path::new(&dir).join(Self::RELATIVE_CONFIGS_PATH);
        self.write_inner(path)
    }

    fn write_inner<P: AsRef<Path>>(&self, dir_path: P) -> anyhow::Result<()> {
        let dir_path = dir_path.as_ref();

        for (filename, c) in &self.config_files {
            let mut file_name = Path::new(filename).to_path_buf();
            crate::add_extension(&mut file_name, "toml");
            let file_path = dir_path.join(file_name);

            std::fs::write(file_path, toml::to_string_pretty(c)?)?;
        }

        Ok(())
    }
}

#[derive(Clone, Debug)]
pub struct NonEmptyVec<T>(Vec<T>);

impl<T> NonEmptyVec<T> {
    pub fn new(inner: Vec<T>) -> Option<Self> {
        (inner.len() > 0).then(|| Self(inner))
    }

    pub fn get(self) -> Vec<T> {
        self.0
    }

    pub fn get_ref(&self) -> &Vec<T> {
        &self.0
    }
}

impl<'de, T> Deserialize<'de> for NonEmptyVec<T> where Vec<T>: Deserialize<'de> {
    fn deserialize<D>(deserializer: D) -> Result<Self, D::Error> where D: Deserializer<'de> {
        let v = <Vec<T> as Deserialize>::deserialize(deserializer)?;
        NonEmptyVec::new(v)
            .ok_or_else(|| Error::invalid_length(
                0,
                &"an array that contains at least one item")
            )
    }
}

impl<T> Serialize for NonEmptyVec<T> where Vec<T>: Serialize {
    fn serialize<S>(&self, serializer: S) -> Result<S::Ok, S::Error> where S: Serializer {
        self.0.serialize(serializer)
    }
}

#[derive(Copy, Clone, PartialOrd, PartialEq, Debug)]
pub struct MinFactorF32(f32);

impl MinFactorF32 {
    pub fn new(v: f32) -> Option<Self> {
        (0.0 <= v && v <= 1.0).then(|| Self(v))
    }

    pub fn get(self) -> f32 {
        self.0
    }
}

impl<'de> Deserialize<'de> for MinFactorF32 {
    fn deserialize<D>(deserializer: D) -> Result<Self, D::Error> where D: Deserializer<'de> {
        let v = <f32 as Deserialize>::deserialize(deserializer)?;
        MinFactorF32::new(v)
            .ok_or_else(|| Error::invalid_value(
                Unexpected::Float(v as f64),
                &"a number in the range [0, 1] that can be represented as an f32")
            )
    }
}

impl Serialize for MinFactorF32 {
    fn serialize<S>(&self, serializer: S) -> Result<S::Ok, S::Error> where S: Serializer {
        self.0.serialize(serializer)
    }
}

#[derive(Copy, Clone, PartialOrd, PartialEq, Debug)]
pub struct MaxFactorF32(f32);

impl MaxFactorF32 {
    pub fn new(v: f32) -> Option<Self> {
        (v >= 1.0).then(|| Self(v))
    }

    pub fn get(self) -> f32 {
        self.0
    }
}

impl<'de> Deserialize<'de> for MaxFactorF32 {
    fn deserialize<D>(deserializer: D) -> Result<Self, D::Error> where D: Deserializer<'de> {
        let v = <f32 as Deserialize>::deserialize(deserializer)?;
        MaxFactorF32::new(v)
            .ok_or_else(|| Error::invalid_value(
                Unexpected::Float(v as f64),
                &"a number `>= 1` that can be represented as an f32")
            )
    }
}

impl Serialize for MaxFactorF32 {
    fn serialize<S>(&self, serializer: S) -> Result<S::Ok, S::Error> where S: Serializer {
        self.0.serialize(serializer)
    }
}

pub type BaseMultiplierF32 = MaxFactorF32;