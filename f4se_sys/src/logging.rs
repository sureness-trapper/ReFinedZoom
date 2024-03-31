use std::path::PathBuf;
use std::sync::Mutex;
use tracing::{error, info, Level};
use tracing_subscriber::FmtSubscriber;
use crate::plugin_api::PluginInfo;

pub fn setup_logging(plugin_info: &PluginInfo) -> bool {
    let Some(logfile_path) = get_logfile_path(plugin_info) else {
        return false;
    };
    let Ok(log_file) = std::fs::File::create(logfile_path) else {
        return false;
    };

    // a builder for `FmtSubscriber`.
    let subscriber = FmtSubscriber::builder()
        // all spans/events with a level higher than TRACE (e.g, debug, info, warn, etc.)
        // will be written to stdout.
        .with_max_level(Level::DEBUG)
        .with_writer(Mutex::new(log_file))
        .with_ansi(false)
        .with_file(true)
        .with_line_number(true)
        .with_thread_ids(true)
        .with_level(true)
        // completes the builder.
        .finish();

    std::panic::set_hook(Box::new(|p| {
        error!("PANIC: {p}");
    }));

    if tracing::subscriber::set_global_default(subscriber).is_err() {
        return false;
    }

    info!("Began logging for plugin: {:?}, version: {}", plugin_info.name, plugin_info.version);

    true
}

fn get_logfile_path(plugin_info: &PluginInfo) -> Option<PathBuf> {
    let user_dirs = directories::UserDirs::new()?;
    let documents = user_dirs.document_dir()?;

    let mut logfile_path = documents.to_path_buf();
    logfile_path.push("My Games/Fallout4/F4SE");
    logfile_path.push(plugin_info.name);
    logfile_path.set_extension("log");

    Some(logfile_path)
}