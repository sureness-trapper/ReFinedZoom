use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::Path;
use anyhow::{anyhow, Context};
use serde::{Deserialize, Serialize};
use tracing::error;

#[derive(Copy, Clone, Serialize, Deserialize)]
#[serde(default)]
#[serde(rename_all = "PascalCase")]
pub struct Settings {
    pub debug_server_port: Option<u16>,
    pub log_mod_lookup: bool,
    pub log_config_set: bool,
    pub log_user_settings: bool,
    pub log_rule_engine: bool,
    pub log_rule_engine_processing: bool,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            debug_server_port: None,
            log_mod_lookup: false,
            log_config_set: false,
            log_user_settings: false,
            log_rule_engine: false,
            log_rule_engine_processing: false,
        }
    }
}

impl Settings {
    const SETTINGS_PATH: &'static str = "Data/F4SE/Plugins/FineZoom2.toml";

    pub fn load_relative() -> anyhow::Result<Self> {
        Self::load_inner(Self::SETTINGS_PATH, false)
    }

    pub fn load_external() -> anyhow::Result<Self> {
        let dir = std::env::var("Fallout4Path")
            .map_err(|_| anyhow!("Define the `Fallout4Path` environment variable to point to"))?;

        let path = Path::new(&dir).join(Self::SETTINGS_PATH);
        Self::load_inner(path, false)
    }

    fn load_inner<P: AsRef<Path>>(path: P, write_back: bool) -> anyhow::Result<Self> {
        let path = path.as_ref();
        let mut file = std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .open(path)
            .with_context(|| format!("Failed to open the settings file at: {:?}", path))?;

        let mut str = String::new();
        file.read_to_string(&mut str)
            .with_context(|| "Failed to read the settings file")?;

        let settings = toml::from_str(&str)
            .with_context(|| "Failed to parse the settings file")?;

        fn write_back_inner(mut file: File, settings: &Settings) -> anyhow::Result<()> {
            let string = toml::to_string_pretty(&settings)?;
            file.seek(SeekFrom::Start(0))?;
            file.write_all(string.as_bytes())?;
            file.set_len(string.len() as u64)?;
            Ok(())
        }

        if write_back {
            if let Err(e) = write_back_inner(file, &settings) {
                error!("Error writing back new settings file: {}", e);
            }
        }

        Ok(settings)
    }
}